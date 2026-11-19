/**
 * @file main.cpp
 * @brief Cooperative sensor controller with isolated network work; dosing disabled.
 *
 * loop() owns I2C, RTC, samples and the optional outlet UART client. networkTask() alone owns
 * Wi-Fi/HTTP. A fixed-size queue copies data across that boundary; neither task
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
#include <initializer_list>
#include "controller_schedule.h"
#include "dosing_decisions.h"
#include "water_sensor_io.h"
#include "outlet_link_io.h"

namespace {
static_assert(!hydro::dosingEnabled, "Dosing must remain disabled");
// Empty credentials intentionally leave network work inactive; local sampling continues.
const char *ssid = "";
const char *password = "";
const char *telemetryUrl = "https://charlies-farm-database.herokuapp.com/src/post-esp-data.php";
constexpr uint8_t retiredRelayPins[] = {12, 14, 27, 26};
constexpr uint32_t telemetryPeriodMs = 300000;
struct TelemetryJob {
    char body[384];
    uint32_t oldestSampleAtMs;
};
// Capacity one: producers overwrite old pending work, never wait or grow a backlog.
QueueHandle_t telemetryQueue = nullptr;
hydro::AcquisitionSchedule acquisition;
hydro::Periodic telemetryTimer(telemetryPeriodMs), clockTimer(1000), rtcRetry(30000), airRetry(30000);
hydro::WaterReadings samples;
const hydro::DosingPolicy policy;
RTC_DS3231 rtc;
Adafruit_HTU21DF air;
bool busReady = false, rtcReady = false, airReady = false;
bool phRequested = false, temperatureRequested = false, ecRequested = false;
bool haveSnapshot = false;
hydro::Reading airTemperature, humidity;

/// One synchronous request, used ONLY by the network task. Limits are best-effort:
/// DNS/TLS can exceed HTTPClient timeouts, but cannot block the sensor task.
int post(const char *url, const char *body) {
    HTTPClient http;
    http.setConnectTimeout(1000);
    http.setTimeout(1500);
    http.setReuse(false);
    if (!http.begin(url)) return -1;
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");
    const int code = http.POST(String(body));
    http.end();
    return code;
}

/// Telemetry-only worker. Legacy PHP intent cannot authorize outlet commands.
void networkTask(void *) {
    // Blank credentials must not reconnect using credentials retained by the SDK.
    if (!ssid[0]) {
        vTaskDelete(nullptr);
        return;
    }
    hydro::Periodic reconnect(30000);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false); // retries are scheduled, not an unbounded startup wait
    for (;;) {
        const bool connected = WiFi.status() == WL_CONNECTED;
        if (!connected && reconnect.due(millis())) WiFi.begin(ssid, password);
        TelemetryJob job;
        if (xQueueReceive(telemetryQueue, &job, 0) == pdTRUE &&
            WiFi.status() == WL_CONNECTED && hydro::telemetryFresh(millis(), job.oldestSampleAtMs)) {
            // No retry of a payload whose delivery is uncertain. Next scheduled
            // snapshot replaces it, avoiding duplicate rows and stale catch-up.
            const int code = post(telemetryUrl, job.body);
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
    haveSnapshot = false;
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
        haveSnapshot = true;
        const auto preview = hydro::evaluateDosing(samples, millis(), policy);
        Serial.printf("DOSING DISABLED / PREVIEW: pH=%s (%s), nutrients=%s (%s); samples=%s/%s/%s\n",
            hydro::phName(preview.ph), hydro::reasonName(preview.phReason),
            preview.nutrients ? "A+B suggested" : "none", hydro::reasonName(preview.nutrientReason),
            hydro::qualityName(preview.phQuality), hydro::qualityName(preview.ecQuality), hydro::qualityName(preview.temperatureQuality));
    } else {
        resetSnapshot(); // a stalled/incomplete acquisition must not publish an old cycle
        Serial.println("Sensor cycle timed out; discarded; next cycle will retry");
    }
    acquisition.complete(action, millis());
}

/// Independent five-minute publication schedule; validation is repeated at enqueue time.
void serviceTelemetry(uint32_t now) {
    if (!haveSnapshot || !telemetryTimer.due(now)) return;
    const auto preview = hydro::evaluateDosing(samples, now, policy);
    if (!telemetryQueue || preview.phQuality != hydro::Quality::Valid || preview.ecQuality != hydro::Quality::Valid ||
        preview.temperatureQuality != hydro::Quality::Valid ||
        hydro::validate(airTemperature, {-40,125}, now, policy.maxAgeMs) != hydro::Quality::Valid ||
        hydro::validate(humidity, {0,100}, now, policy.maxAgeMs) != hydro::Quality::Valid) return;
    // Choose oldest by age, not numeric timestamp order (which breaks at rollover).
    uint32_t oldest = samples.ph.sampledAtMs;
    for (uint32_t at : {samples.temperature.sampledAtMs, samples.ec.sampledAtMs, airTemperature.sampledAtMs, humidity.sampledAtMs})
        if (static_cast<uint32_t>(now-at) > static_cast<uint32_t>(now-oldest)) oldest = at;
    TelemetryJob job{};
    job.oldestSampleAtMs = oldest;
    const int count = snprintf(job.body, sizeof(job.body),
        "temp_air=%.3f&humidity=%.3f&temp_water=%.3f&pH=%.3f&ec=%.3f&ph_up_pump=0&ph_down_pump=0&pmp_a=0&pmp_b=0",
        airTemperature.value, humidity.value, samples.temperature.value, samples.ph.value, samples.ec.value);
    if (count > 0 && static_cast<size_t>(count) < sizeof(job.body)) xQueueOverwrite(telemetryQueue, &job);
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
    telemetryQueue = xQueueCreate(1, sizeof(TelemetryJob));
    if (!telemetryQueue || xTaskCreate(networkTask, "farm-network", 8192, nullptr, 1, nullptr) != pdPASS) {
        if (telemetryQueue) vQueueDelete(telemetryQueue);
        telemetryQueue = nullptr;
        Serial.println("Network worker unavailable; local sampling continues");
    }
}

void loop() {
    outlet_io::service();
    serviceSensors(millis());
    serviceClock(millis());
    serviceTelemetry(millis());
    outlet_io::service();
    delay(1); // cooperative RTOS yield, not a sensor/network wait
}
