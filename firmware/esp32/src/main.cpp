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
#if FARM_WIFI_OUTLET_TEST
#include "wifi_outlet_http.h"
#if __has_include("wifi_outlet_config.h")
#include "wifi_outlet_config.h"
#else
#include "wifi_outlet_config.example.h"
#endif
#endif

namespace {
static_assert(!hydro::dosingEnabled, "Dosing must remain disabled");
constexpr uint8_t retiredRelayPins[] = {12, 14, 26, 27};
using hydro::TelemetryJob;
// Capacity one: producers overwrite old pending work, never wait or grow a backlog.
QueueHandle_t telemetryQueue = nullptr;
#if FARM_WIFI_OUTLET_TEST
QueueHandle_t outletGrants = nullptr, outletReports = nullptr;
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
hydro::AcquisitionSchedule acquisition;
hydro::Periodic clockTimer(1000), rtcRetry(30000), airRetry(30000);
hydro::WaterReadings samples;
const hydro::DosingPolicy policy;
RTC_DS3231 rtc;
Adafruit_HTU21DF air;
bool busReady = false, rtcReady = false, airReady = false;
bool phRequested = false, temperatureRequested = false, ecRequested = false;
hydro::Reading airTemperature, humidity;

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
#if FARM_WIFI_OUTLET_TEST
    hydro::Periodic outletPoll(250);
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
#if FARM_WIFI_OUTLET_TEST
        if (connected && outletReports && outletPoll.due(millis())) {
            hydro::WifiOutletStatus report{};
            hydro::WifiOutletGrant grant{};
            if (xQueuePeek(outletReports, &report, 0) == pdTRUE &&
                hydro::pollWifiOutlet(FARM_OUTLET_URL, FARM_OUTLET_KEY, report, grant)) {
                xQueueOverwrite(outletGrants, &grant);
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

/// Observe clock health only. Appliance assignments/schedules are not yet approved,
/// so neither the old light/heater schedule nor PHP roles may request a UART run.
void serviceClock(uint32_t now) {
    if (!clockTimer.due(now)) return;
    bool clockValid = false;
    uint8_t hour = 0;
    if (busReady && !rtcReady && rtcRetry.due(now)) rtcReady = rtc.begin();
    if (rtcReady) {
        Wire.beginTransmission(0x68);
        if (Wire.endTransmission() != 0) rtcReady = false;
        else {
            const DateTime time = rtc.now();
            clockValid = time.isValid() && !rtc.lostPower();
            hour = time.hour();
        }
    }
    // Log only health transitions; no output policy is inferred from clock time.
    static bool previousValid = false;
    if (clockValid != previousValid) Serial.printf("RTC valid=%u hour=%u; outlet scheduling disabled\n", clockValid, hour);
    previousValid = clockValid;
}

void resetSnapshot() {
    samples = hydro::WaterReadings{};
    airTemperature = humidity = hydro::Reading{};
    phRequested = temperatureRequested = ecRequested = false;
}

/// Only local sensor operations occur here; conversion waits are scheduled actions.
void serviceSensors(uint32_t now) {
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
        ecRequested = hydro::validate(samples.temperature, policy.temperatureRange, millis(), policy.maxAgeMs) == hydro::Quality::Valid &&
            water_io::requestCompensatedEc(samples.temperature.value);
    } else if (action == hydro::SensorAction::ReadEc) {
        samples.ec = water_io::receiveReading(water_io::ecAddress, ecRequested, millis());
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
        TelemetryJob job{};
        if (telemetryQueue && hydro::encodeTelemetry(job, samples, airTemperature, humidity, millis()))
            xQueueOverwrite(telemetryQueue, &job);
        const auto preview = hydro::evaluateDosing(samples, millis(), policy);
        Serial.printf("DOSING DISABLED / PREVIEW: pH=%s (%s), nutrients=%s (%s); samples=%s/%s/%s\n",
            hydro::phName(preview.ph), hydro::reasonName(preview.phReason),
            preview.nutrients ? "A+B suggested" : "none", hydro::reasonName(preview.nutrientReason),
            hydro::qualityName(preview.phQuality), hydro::qualityName(preview.ecQuality), hydro::qualityName(preview.temperatureQuality));
        if (preview.ph == hydro::PhSuggestion::Lower)
            Serial.printf("pH Down recommendation: pump 3 (0x%02X)\n", static_cast<unsigned>(preview.phPumpAddress));
    } else {
        resetSnapshot(); // a stalled/incomplete acquisition must not publish an old cycle
        Serial.println("Sensor cycle timed out; discarded; next cycle will retry");
    }
    acquisition.complete(action, millis());
}

} // namespace

void setup() {
    Serial.begin(115200);
    Serial.println("SCHEDULED SENSOR CONTROL: dosing disabled; no pump commands");
    // Retire raw-level mirroring. This firmware requires the new Uno protocol;
    // floating legacy wires are not a safe control interface to the old Uno sketch.
    for (uint8_t pin : retiredRelayPins) pinMode(pin, INPUT);
    outlet_io::begin();
    busReady = Wire.begin(21, 22, 100000);
    Wire.setTimeOut(50);
#if FARM_WIFI_OUTLET_TEST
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
    if (!outletReports) Serial.println("Wi-Fi outlet tests inactive: settings or buffers unavailable");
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
    outlet_io::service();
    delay(1); // cooperative RTOS yield, not a sensor/network wait
}
