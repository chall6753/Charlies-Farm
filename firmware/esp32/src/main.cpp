/**
 * @file main.cpp
 * @brief Cooperative sensor controller with isolated network work; dosing disabled.
 *
 * loop() owns I2C, RTC, samples and the optional outlet UART client. networkTask() alone owns
 * Wi-Fi/HTTP. Fixed-size queues copy data across that boundary; neither task
 * shares mutable samples or String objects. See documentation/CONTROL-LOOP.txt.
 * Short bounded I2C/driver calls remain synchronous; this is not hard real time.
 */
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_HTU21DF.h>
#include <RTClib.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include "telemetry_report.h"
#if __has_include("telemetry_config.h")
#include "telemetry_config.h"
#else
#include "telemetry_config.example.h"
#endif
#include "controller_schedule.h"
#include "dosing_decisions.h"
#include "water_sensor_io.h"
#include "outlet_link_io.h"
#if FARM_DOSING
#include "live_dosing.h"
#include <Preferences.h>
#if __has_include("dosing_config.h")
#include "dosing_config.h"
#else
#define FARM_DOSING_FLOW_OK_GPIO -1
#define FARM_DOSING_LEVEL_OK_GPIO -1
#endif
#endif
#if FARM_AUTOMATION
#include "pump_preflight_io.h"
#endif
#if FARM_WIFI_OUTLET_TEST || FARM_AUTOMATION
#include "wifi_outlet_http.h"
#if __has_include("wifi_outlet_config.h")
#include "wifi_outlet_config.h"
#else
#include "wifi_outlet_config.example.h"
#endif
#endif

namespace {
constexpr uint8_t retiredRelayPins[] = {12, 14, 26, 27};
using hydro::TelemetryJob;
// Capacity one: producers overwrite old pending work, never wait or grow a backlog.
QueueHandle_t telemetryQueue = nullptr;
#if FARM_AUTOMATION
hydro::PumpPreflight pumpPreflight;
QueueHandle_t clockSync = nullptr;
hydro::ClockHoldover networkClock;
#endif
#if FARM_DOSING
hydro::LiveDosing doser;
QueueHandle_t ruleUpdates=nullptr;
Preferences rulePrefs;
char appliedRules[45]{};
uint32_t dosingLocalEpoch = 0;

bool dosingReady();
char ecHealthReport();
#endif
#if FARM_WIFI_OUTLET_TEST || FARM_AUTOMATION
QueueHandle_t outletGrants = nullptr, outletReports = nullptr;
#endif
#if FARM_WIFI_OUTLET_TEST
hydro::WifiOutletRun wifiOutletRun;

void serviceWifiOutlets() {
    if (!outletReports) return;
    hydro::WifiOutletGrant grant{};
    const bool received = xQueueReceive(outletGrants, &grant, 0) == pdTRUE;
    if (outlet_io::manualStop) {
        outlet_io::manualStop = false;
        wifiOutletRun.cancel(outlet_io::client);
    } else if (received) {
        wifiOutletRun.offer(grant, millis(), esp_random(), outlet_io::client);
    }
    wifiOutletRun.service(millis(), outlet_io::client);
    const auto report = wifiOutletRun.status();
    xQueueOverwrite(outletReports, &report);
}
#endif
#if FARM_AUTOMATION
uint64_t lastCommand = 0;
void serviceWifiAutomation() {
    if (!outletReports) return;

    hydro::WifiOutletGrant grant{};
    if (xQueueReceive(outletGrants, &grant, 0) == pdTRUE &&
        millis() - grant.requestedAt < hydro::WifiOutletRun::leaseMs && grant.id != lastCommand) {
        if (grant.action == '6') {
            outlet_io::testOutlet = 0;
            outlet_io::automation.stop(outlet_io::client);
#if FARM_DOSING
            if (doser.armed()) doser.disarm(millis(), "dashboard-pause");
#endif
            lastCommand = grant.id;
        } else if (grant.action == '5' && !outlet_io::testOutlet && outlet_io::automaticSamples.clockValid &&
                   outlet_io::automation.arm(millis(), esp_random(), outlet_io::client)) {
            lastCommand = grant.id;
#if FARM_DOSING
        } else if (grant.action == '7' && doser.arm(dosingReady(), millis())) {
            lastCommand = grant.id;
#endif
        }
    }
}
void publishWifiAutomation() {
    if (!outletReports) return;
    char state = outlet_io::automaticSamples.clockValid ? 's' : 'c';
#if FARM_DOSING
    if (state == 's' && doser.reviewRequired()) state = 'r';
#endif
    if (outlet_io::automation.armed() || outlet_io::testOutlet) {
        state = 'p';
        const auto &client = outlet_io::client;
        if (outlet_io::automation.armed() && client.state() == farm::LinkState::Running &&
            client.hasAcknowledgement()) {
            char base = 'A';
#if FARM_DOSING
            if (doser.armed()) base = '0';
            else if (doser.reviewRequired()) base = '!';
            else if (dosingReady()) base = 'P';
#endif
            const unsigned mask = client.acknowledgedMask();
            state = static_cast<char>(base + mask);
#if FARM_DOSING
            // Indexed by outlet mask. Outlet 2 is excluded from automation.
            if (doser.waitingForEc()) state = "gh  jk  lm  no"[mask];
#endif
        }
    }
    hydro::WifiOutletStatus report;
    report.id = lastCommand;
    report.state = state;
#if FARM_DOSING
    doser.historyReport(report.pumpRun, millis());
    report.doseStop = doser.stopReason();
    report.ecHealth = ecHealthReport();
    memcpy(report.ruleWire,appliedRules,sizeof appliedRules);
#endif
    xQueueOverwrite(outletReports, &report);
}
#endif
hydro::AcquisitionSchedule acquisition;
hydro::Periodic clockTimer(1000), rtcRetry(30000), airRetry(30000), doseReview(hydro::doseIntervalMs);
hydro::WaterReadings samples;
hydro::DosingPolicy policy = hydro::nftLettucePolicy();
RTC_DS3231 rtc;
Adafruit_HTU21DF air;
bool busReady = false, rtcReady = false, airReady = false;
water_io::EcRecovery ecRecovery;
bool ecTemperatureValid = false;
uint8_t ecWriteError = 0;
bool phRequested = false, temperatureRequested = false, ecRequested = false;
hydro::Reading airTemperature, humidity;

#if FARM_DOSING
constexpr int ecOffPin = 25;
bool ecPulseActive = false;
uint32_t ecPulseStarted = 0;
constexpr int flowPin = FARM_DOSING_FLOW_OK_GPIO;
constexpr int levelPin = FARM_DOSING_LEVEL_OK_GPIO;
constexpr bool availableInput(int pin) { return pin == 23 || pin == 25 || pin == 32 || pin == 33; }
constexpr bool interlocksConfigured = availableInput(flowPin) && availableInput(levelPin) && flowPin != levelPin;
static_assert(flowPin != ecOffPin && levelPin != ecOffPin, "GPIO25 controls the EC carrier");
static_assert((flowPin == -1 && levelPin == -1) || interlocksConfigured, "Configure two distinct free dosing input pins");
hydro::WaterReadings latestDoseReadings;

char ecHealthReport() {
    const uint32_t now = millis();
    if (ecPulseActive) return 0;
    if (ecRecovery.missingAfterReset(now)) return 'f';
    return hydro::validate(latestDoseReadings.ec, policy.ecRange, now, policy.maxAgeMs) == hydro::Quality::Valid ? 'v' : 0;
}

void applyRules(const hydro::FarmRules &rules) {
    outlet_io::automation.rules=rules;
    policy.ecLow=rules.ecLow;
    policy.phLow=rules.phLow/100.f;
    policy.phHigh=rules.phHigh/100.f;
    rules.encode(appliedRules);
}
void serviceRules() {
    char wire[45]{};
    hydro::FarmRules rules;
    if(ruleUpdates && doser.canChangeRules() && xQueueReceive(ruleUpdates,wire,0)==pdTRUE &&
       strcmp(wire,appliedRules) && rules.decode(wire) && rulePrefs.putString("v1",wire)==44)
        applyRules(rules);
}
const char *dosingConditionFault() {
    if (!busReady) return "sensor-bus";
    if (outlet_io::client.state() != farm::LinkState::Running || !outlet_io::client.hasAcknowledgement())
        return "uno-link";
    if (!outlet_io::automation.armed()) return "automation-paused";
    if (interlocksConfigured && digitalRead(flowPin) != LOW) return "flow-switch";
    if (interlocksConfigured && digitalRead(levelPin) != LOW) return "level-switch";
    return nullptr;
}

bool dosingReady() {
    if (pumpPreflight.busy() || !doser.canArm(!dosingConditionFault())) return false;
    const auto preview = hydro::evaluateDosing(latestDoseReadings, millis(), policy);
    return preview.phQuality == hydro::Quality::Valid && preview.ecQuality == hydro::Quality::Valid &&
           preview.temperatureQuality == hydro::Quality::Valid &&
           preview.phReason != hydro::DecisionReason::LowPhAttention;
}
#else
static_assert(!hydro::dosingEnabled, "Dosing must remain disabled");
#endif

/// One synchronous request, used ONLY by the network task. Limits are best-effort:
/// DNS/TLS can exceed HTTPClient timeouts, but cannot block the sensor task.
int post(const char *url, const char *body) {
    HTTPClient http;
    http.setConnectTimeout(1000);
    http.setTimeout(1500);
    http.setReuse(false);
    if (!http.begin(url)) return -1;
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Authorization", String("Bearer ") + FARM_TELEMETRY_TOKEN);
    const int code = http.POST(String(body));
    http.end();
    return code;
}

/// The worker owns HTTP. Only the opt-in test build accepts signed outlet grants.
void networkTask(void *) {
    // Blank credentials must not reconnect using credentials retained by the SDK.
    if (!FARM_WIFI_SSID[0] || !FARM_TELEMETRY_URL[0] || !FARM_TELEMETRY_TOKEN[0]) {
        Serial.println("Telemetry disabled: missing Wi-Fi or receiver settings");
        vTaskDelete(nullptr);
        return;
    }
    hydro::Periodic reconnect(30000);
#if FARM_WIFI_OUTLET_TEST || FARM_AUTOMATION
    hydro::Periodic outletPoll(250);
#endif
#if FARM_AUTOMATION
    hydro::Periodic clockPoll(15000);
#endif
    // Log connection milestones and the stack's disconnect reason without exposing credentials.
    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
        if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
            Serial.println("Telemetry Wi-Fi associated; waiting for an IP address");
        } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
            Serial.println("Telemetry Wi-Fi has an IP address");
        } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            Serial.printf("Telemetry Wi-Fi disconnected (reason=%u)\n",
                          static_cast<unsigned>(info.wifi_sta_disconnected.reason));
        }
    });
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false); // retries are scheduled, not an unbounded startup wait
    for (;;) {
        const bool connected = WiFi.status() == WL_CONNECTED;
        if (!connected && reconnect.due(millis())) {
            Serial.println("Telemetry Wi-Fi connecting");
            WiFi.begin(FARM_WIFI_SSID, FARM_WIFI_PASSWORD);
        }
#if FARM_WIFI_OUTLET_TEST || FARM_AUTOMATION
        if (connected && outletReports && outletPoll.due(millis())) {
            hydro::WifiOutletStatus report{};
            hydro::WifiOutletGrant grant{};
            hydro::ClockSync *clockTarget = nullptr;
#if FARM_AUTOMATION
            hydro::ClockSync clock{};
            if (clockSync && clockPoll.due(millis())) clockTarget = &clock;
#endif
            char *ruleTarget=nullptr;
#if FARM_DOSING
            char incomingRules[45]{};
            if(ruleUpdates) ruleTarget=incomingRules;
#endif
            if (xQueuePeek(outletReports, &report, 0) == pdTRUE &&
                hydro::pollWifiOutlet(FARM_OUTLET_URL, FARM_OUTLET_KEY, report, grant, clockTarget, ruleTarget)) {
                xQueueOverwrite(outletGrants, &grant);
#if FARM_AUTOMATION
#if FARM_DOSING
                if(incomingRules[0]) xQueueOverwrite(ruleUpdates,incomingRules);
#endif
                if (clock.localEpoch) xQueueOverwrite(clockSync, &clock);
#endif
            }
        }
#endif
        TelemetryJob job;
        if (xQueueReceive(telemetryQueue, &job, 0) == pdTRUE &&
            WiFi.status() == WL_CONNECTED && hydro::telemetryFresh(millis(), job.oldestSampleAtMs)) {
            // No retry of a payload whose delivery is uncertain. Next scheduled
            // snapshot replaces it, avoiding duplicate rows and stale catch-up.
            const int code = post(FARM_TELEMETRY_URL, job.body);
            Serial.printf("Telemetry HTTP status=%d (delivery not independently verified)\n", code);
        }
        vTaskDelay(pdMS_TO_TICKS(20)); // yield only this worker, never the control loop
    }
}

/// Sample local RTC health. Only the opted-in automation build uses its time.
void serviceClock(uint32_t now) {
    if (!clockTimer.due(now)) return;
    bool rtcValid = false;
    uint8_t hour = 0;
#if FARM_AUTOMATION
    uint32_t rtcEpoch = 0;
#endif
    if (busReady && !rtcReady && rtcRetry.due(now)) rtcReady = rtc.begin();
    if (rtcReady) {
        Wire.beginTransmission(0x68);
        if (Wire.endTransmission() != 0) rtcReady = false;
        else {
            const DateTime time = rtc.now();
            rtcValid = time.year() >= 2000 && time.year() <= 2099 &&
                       time.hour() < 24 && time.isValid() && !rtc.lostPower();
            if (rtcValid) hour = time.hour();
#if FARM_AUTOMATION
            if (rtcValid) rtcEpoch = time.unixtime();
#endif
        }
    }
#if FARM_AUTOMATION
    hydro::ClockSync sync{};
    const uint32_t observedAt = millis();
    const bool synced = clockSync && xQueueReceive(clockSync, &sync, 0) == pdTRUE &&
                        networkClock.accept(sync, observedAt);
    const uint32_t wifiEpoch = networkClock.read(observedAt);
    if (synced && rtcReady && wifiEpoch &&
        (!rtcValid || rtcEpoch > wifiEpoch + 2 || wifiEpoch > rtcEpoch + 2)) {
        rtc.adjust(DateTime(wifiEpoch));
        const DateTime actual = rtc.now();
        rtcValid = actual.isValid() && !rtc.lostPower() && actual.unixtime() >= wifiEpoch &&
                   actual.unixtime() <= wifiEpoch + 1;
        if (rtcValid) hour = actual.hour();
        Serial.printf("RTC Wi-Fi correction %s\n", rtcValid ? "verified" : "not verified");
    }
    const uint32_t scheduleEpoch = wifiEpoch ? wifiEpoch : rtcEpoch;
#if FARM_DOSING
    dosingLocalEpoch = scheduleEpoch;
#endif
    outlet_io::automaticSamples.clockValid = scheduleEpoch != 0;
    outlet_io::automaticSamples.clockAt = observedAt;
    if (scheduleEpoch) outlet_io::automaticSamples.minuteOfDay = (scheduleEpoch % 86400U) / 60U;
    const char source = wifiEpoch ? 'w' : rtcEpoch ? 'r' : '-';
    static char previousSource = '-';
    if (source != previousSource) Serial.printf("Schedule clock source=%s\n",
        wifiEpoch ? "authenticated Wi-Fi" : rtcEpoch ? "RTC" : "unavailable");
    previousSource = source;
#endif
    // Log health transitions to avoid crowding the USB console.
    static bool previousValid = false;
    if (rtcValid != previousValid) Serial.printf("RTC valid=%u hour=%u\n", rtcValid, hour);
    previousValid = rtcValid;
}

void resetSnapshot() {
    samples = hydro::WaterReadings{};
    airTemperature = humidity = hydro::Reading{};
    phRequested = temperatureRequested = ecRequested = false;
}

#if FARM_DOSING
void startEcPowerPulse() {
    ecRequested = false;
    latestDoseReadings.ec = {};
    ecPulseStarted = millis();
    ecPulseActive = true;
    pinMode(ecOffPin, OUTPUT_OPEN_DRAIN);
    digitalWrite(ecOffPin, LOW);
    Serial.println("EC pulse started: GPIO25 LOW for 8 seconds");
}
#endif

/// Only local sensor operations occur here; conversion waits are scheduled actions.
void serviceSensors(uint32_t now) {
#if FARM_DOSING
    if (ecPulseActive && now - ecPulseStarted >= 8000U) {
        Wire.beginTransmission(water_io::ecAddress);
        const uint8_t offReply = Wire.endTransmission();
        pinMode(ecOffPin, INPUT); // Release OFF to the shifter pull-up.
        ecPulseActive = false;
        ecRecovery.afterPowerCycle(now);
        Serial.printf("EC pulse released; address probe while OFF: Wire=%u\n", unsigned(offReply));
    }
#endif
    const auto action = acquisition.poll(now);
    if (action == hydro::SensorAction::None) return;
    if (action == hydro::SensorAction::Begin) {
        resetSnapshot();
        if (busReady) {
            temperatureRequested = water_io::requestReading(water_io::temperatureAddress);
            phRequested = water_io::requestReading(water_io::phAddress);
        }
    } else if (action == hydro::SensorAction::ReadPhTemperature) {
        samples.temperature = water_io::receiveReading(water_io::temperatureAddress, temperatureRequested, millis());
        samples.ph = water_io::receiveReading(water_io::phAddress, phRequested, millis());
        temperatureRequested = phRequested = false;
        ecTemperatureValid = hydro::validate(samples.temperature, policy.temperatureRange, millis(), policy.maxAgeMs) == hydro::Quality::Valid;
        ecRequested =
#if FARM_DOSING
            !ecPulseActive &&
#endif
            ecTemperatureValid && water_io::requestCompensatedEc(samples.temperature.value, &ecWriteError);
    } else if (action == hydro::SensorAction::ReadEc) {
        int ecReply = -1;
        samples.ec = water_io::receiveReading(water_io::ecAddress, ecRequested, millis(), &ecReply);
#if FARM_DOSING
        const bool recoveryIdle = doser.idle() && !doser.reviewRequired() && !pumpPreflight.busy();
        if (!ecPulseActive && ecRecovery.needsPowerCycle(ecTemperatureValid, ecWriteError,
                                                         ecReply, recoveryIdle, now)) {
            Serial.printf("Automatic EC power cycle: Wire=%u reply=%d\n", unsigned(ecWriteError), ecReply);
            startEcPowerPulse();
        }
#endif
        uint8_t sleepError = 0;
        if (
#if FARM_DOSING
            !ecPulseActive &&
#endif
            ecRecovery.observe(samples.ec, ecTemperatureValid, millis(), sleepError)) {
            Serial.printf("EC recovery 0x3C: read command Wire=%u, reply=%d (-1=no byte), Sleep Wire=%u\n",
                          unsigned(ecWriteError), ecReply, unsigned(sleepError));
        }
        ecRequested = false;
        if (busReady && !airReady && airRetry.due(millis())) airReady = air.begin(&Wire);
        if (airReady) {
            // Timestamp after each driver's synchronous 50 ms conversion/read.
            const float temperatureValue = air.readTemperature();
            airTemperature = hydro::Reading(temperatureValue, hydro::ReadStatus::Ready, millis());
            const float humidityValue = air.readHumidity();
            humidity = hydro::Reading(humidityValue, hydro::ReadStatus::Ready, millis());
            if (hydro::validate(airTemperature, {-40,125}, millis(), policy.maxAgeMs) != hydro::Quality::Valid ||
                hydro::validate(humidity, {0,100}, millis(), policy.maxAgeMs) != hydro::Quality::Valid) airReady = false;
        }
        // Copy the completed cycle into a one-slot queue; HTTP runs on its own task.
#if FARM_AUTOMATION
        // Retain a completed cycle during the next acquisition. A failed
        // attempt replaces its previous value with an invalid reading.
        outlet_io::automaticSamples.water = samples.temperature;
        outlet_io::automaticSamples.air = airTemperature;
        outlet_io::automaticSamples.humidity = humidity;
#endif
#if FARM_DOSING
        latestDoseReadings = samples;
#endif
        TelemetryJob job{};
        if (telemetryQueue && hydro::encodeTelemetry(job, samples, airTemperature, humidity, millis()))
            xQueueOverwrite(telemetryQueue, &job);
        const uint32_t sampledAt = millis();
        if (doseReview.due(sampledAt)) {
            const auto preview = hydro::evaluateDosing(samples, sampledAt, policy);
            Serial.printf("%s / PREVIEW: pH=%s (%s), nutrients=%s (%s); samples=%s/%s/%s\n",
#if FARM_DOSING
                doser.armed() ? "DOSING ARMED" : "DOSING DISARMED",
#else
                "DOSING DISABLED",
#endif
                hydro::phName(preview.ph), hydro::reasonName(preview.phReason),
                preview.nutrients ? "A+B suggested" : "none", hydro::reasonName(preview.nutrientReason),
                hydro::qualityName(preview.phQuality), hydro::qualityName(preview.ecQuality), hydro::qualityName(preview.temperatureQuality));
            if (preview.ph == hydro::PhSuggestion::Lower)
                Serial.printf("pH Down recommendation: pump 3 (0x%02X)\n", static_cast<unsigned>(preview.phPumpAddress));
        }
    } else {
        resetSnapshot(); // a stalled/incomplete acquisition must not publish an old cycle
#if FARM_DOSING
        latestDoseReadings = {};
#endif
#if FARM_AUTOMATION
        outlet_io::automaticSamples.water = {};
        outlet_io::automaticSamples.air = {};
        outlet_io::automaticSamples.humidity = {};
#endif
        Serial.println("Sensor cycle timed out; discarded; next cycle will retry");
    }
    acquisition.complete(action, millis());
}

} // namespace

#if FARM_DOSING
void outlet_io::testEcPower() {
    if (!busReady || automation.armed() || doser.armed() || doser.busy() ||
        pumpPreflight.busy() || testOutlet || ecPulseActive) {
        Serial.println("EC pulse unavailable; pause automation and wait for idle");
        return;
    }
    startEcPowerPulse();
}
void outlet_io::doseCommand(const char *command) {
    const uint32_t now = millis();
    if (!strcmp(command, "STATUS")) {
        doser.status(!dosingConditionFault());
    } else if (!strcmp(command, "PAUSED")) {
        if (doser.armed()) doser.disarm(now, "manual-stop");
    } else if (!strcmp(command, "STOP")) {
        doser.disarm(now);
    } else if (pumpPreflight.busy()) {
        Serial.println("Wait for the pump check to finish");
    } else if (!strcmp(command, "ARM")) {
        doser.arm(dosingReady(), now);
    } else if (!strcmp(command, "INIT") && !automation.armed()) {
        doser.initialize(now);
    } else if (!strcmp(command, "REVIEW") && !automation.armed()) {
        doser.review(busReady);
    } else {
        Serial.println("Use DOSE STATUS, DOSE ARM, or DOSE STOP. While paused: DOSE INIT or DOSE REVIEW.");
    }
}
#endif

#if FARM_AUTOMATION
void outlet_io::setClock(const char *digits) {
    if (strlen(digits) != 14 || strspn(digits, "0123456789") != 14) {
        Serial.println("Use CLOCK YYYYMMDDhhmmss in local 24-hour time");
        return;
    }
    const auto pair = [](const char *p) { return 10 * (p[0] - '0') + (p[1] - '0'); };
    const int year = 100 * pair(digits) + pair(digits + 2);
    const DateTime requested(year, pair(digits + 4), pair(digits + 6),
                             pair(digits + 8), pair(digits + 10), pair(digits + 12));
    if (year < 2000 || year > 2099 || !requested.isValid()) {
        Serial.println("Clock set rejected; invalid date or time");
        return;
    }
    automaticSamples.clockValid = false;
    if (!busReady || !rtc.begin()) {
        rtcReady = false;
        Serial.println("Clock set failed; DS3231 unavailable");
        return;
    }
    rtcReady = true;
    rtc.adjust(requested);
    const DateTime actual = rtc.now();
    if (!actual.isValid() || rtc.lostPower() ||
        actual.unixtime() < requested.unixtime() || actual.unixtime() - requested.unixtime() > 1) {
        Serial.println("Clock set failed; readback did not match");
        return;
    }
    Serial.printf("Clock verified local=%s\n", actual.timestamp().c_str());
}
#endif

void setup() {
    Serial.begin(115200);
#if FARM_DOSING
    Serial.println("SCHEDULED SENSOR CONTROL: dosing disarmed");
#else
    Serial.println("SCHEDULED SENSOR CONTROL: dosing disabled; no pump commands");
#endif
    // Retire raw-level mirroring. This firmware requires the new Uno protocol;
    // floating legacy wires are not a safe control interface to the old Uno sketch.
    for (uint8_t pin : retiredRelayPins) pinMode(pin, INPUT);
    outlet_io::begin();
    busReady = Wire.begin(21, 22, 100000);
    Wire.setTimeOut(50);
#if FARM_DOSING
    pinMode(ecOffPin, INPUT);
    if (interlocksConfigured) {
        pinMode(flowPin, INPUT_PULLUP);
        pinMode(levelPin, INPUT_PULLUP);
    } else {
        Serial.println("No flow or level inputs; verify circulation and submerged probes before DOSE ARM");
    }
    if(rulePrefs.begin("farm-rules",false)) {
        hydro::FarmRules stored;
        String wire=rulePrefs.getString("v1","");
        if(wire.isEmpty() || stored.decode(wire.c_str())) {
            applyRules(stored);
            ruleUpdates=xQueueCreate(1,sizeof appliedRules);
        }
    }
    if (busReady) doser.begin(millis());
#endif
#if FARM_WIFI_OUTLET_TEST || FARM_AUTOMATION
    if (FARM_OUTLET_URL[0] && strlen(FARM_OUTLET_KEY) >= 32 &&
        strcmp(FARM_OUTLET_KEY, FARM_TELEMETRY_TOKEN) != 0) {
        outletGrants = xQueueCreate(1, sizeof(hydro::WifiOutletGrant));
        outletReports = xQueueCreate(1, sizeof(hydro::WifiOutletStatus));
        if (!outletGrants || !outletReports) {
            if (outletGrants) vQueueDelete(outletGrants);
            if (outletReports) vQueueDelete(outletReports);
            outletGrants = outletReports = nullptr;
        }
    }
    if (!outletReports) Serial.println("Wi-Fi outlet control inactive: settings or buffers unavailable");
#if FARM_AUTOMATION
    if (outletReports) clockSync = xQueueCreate(1, sizeof(hydro::ClockSync));
    if (!clockSync) Serial.println("Wi-Fi clock sync unavailable; using RTC only");
#endif
#endif
    telemetryQueue = xQueueCreate(1, sizeof(TelemetryJob));
    if (!telemetryQueue || xTaskCreate(networkTask, "farm-network", 8192, nullptr, 1, nullptr) != pdPASS) {
        if (telemetryQueue) vQueueDelete(telemetryQueue);
        telemetryQueue = nullptr;
        Serial.println("Network worker unavailable; local sampling continues");
    }
}

void loop() {
    outlet_io::service();
#if FARM_WIFI_OUTLET_TEST
    serviceWifiOutlets();
#endif
    serviceSensors(millis());
    serviceClock(millis());
#if FARM_AUTOMATION
    outlet_io::automation.service(outlet_io::automaticSamples, millis(), outlet_io::client);
    serviceWifiAutomation();
#if FARM_DOSING
    serviceRules();
    const char *fault = dosingConditionFault();
    doser.service(latestDoseReadings, policy, !fault, millis(), fault, dosingLocalEpoch);
    if (doser.busy()) {
        if (outlet_io::pumpCheckRequested) Serial.println("Pump check unavailable while dosing is armed or busy");
        outlet_io::pumpCheckRequested = false;
    }
#endif
    publishWifiAutomation();
    hydro::servicePumpPreflight(outlet_io::pumpCheckRequested, busReady, pumpPreflight);
    outlet_io::pumpCheckRequested = false;
#endif
    outlet_io::service();
    delay(1); // cooperative RTOS yield, not a sensor/network wait
}
