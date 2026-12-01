/**
 * @file water_sensor_io.h
 * @brief Water-sensor I2C adapter; the only hardware layer of the preview path.
 *
 * Callers issue a request, wait for conversion, then receive once. Only existing
 * pH/EC/RTD addresses are allowed. Errors produce invalid samples, never a cached
 * reading. This adapter does not verify device identity; diagnostics do that.
 * No pump address or general-purpose command interface is exposed.
 */
#pragma once
#include <Wire.h>
#include <cstdio>
#include "sensor_validation.h"

// Hardware adapter for the three existing water-sensor addresses only.
// No pump object, pump address or generic command passthrough is exposed.
namespace water_io {
constexpr uint8_t phAddress = 50;
constexpr uint8_t ecAddress = 60;
constexpr uint8_t temperatureAddress = 102;
inline bool sensorAddress(uint8_t address) {
    return address == phAddress || address == ecAddress || address == temperatureAddress;
}
/// Send only r to an allowed sensor. False means skip receiving this attempt.
inline bool requestReading(uint8_t address) {
    if (!sensorAddress(address)) return false;
    Wire.beginTransmission(address);
    Wire.write(static_cast<uint8_t>('r'));
    return Wire.endTransmission() == 0;
}
/// Send rt,<Celsius> to EC. Temperature validity/freshness is the caller's responsibility.
inline bool requestCompensatedEc(float temperature, uint8_t *wireError = nullptr) {
    if (!std::isfinite(temperature) || temperature < -200 || temperature > 850) return false;
    char text[24];
    const int count = std::snprintf(text, sizeof(text), "rt,%.3f", static_cast<double>(temperature));
    if (count <= 0 || static_cast<size_t>(count) >= sizeof(text)) return false;
    Wire.beginTransmission(ecAddress);
    Wire.write(reinterpret_cast<const uint8_t *>(text), static_cast<size_t>(count));
    const uint8_t error = Wire.endTransmission();
    if (wireError) *wireError = error;
    return error == 0;
}
/**
 * @brief Read one bounded frame after the caller's conversion wait.
 * @param requested True only if this cycle's request succeeded; false never reads the bus.
 * @param at Acquisition timestamp from millis(), supplied before the transaction.
 * @return Fresh decoded sample or explicit failure; no automatic retries or reuse.
 */
inline hydro::Reading receiveReading(uint8_t address, bool requested, uint32_t at, int *replyCode = nullptr) {
    if (replyCode) *replyCode = -1;
    if (!sensorAddress(address) || !requested) return hydro::Reading(NAN, hydro::ReadStatus::ReadError, at);
    uint8_t bytes[32];
    Wire.requestFrom(address, static_cast<uint8_t>(sizeof(bytes)));
    size_t count = 0;
    while (Wire.available() && count < sizeof(bytes)) bytes[count++] = static_cast<uint8_t>(Wire.read());
    if (replyCode && count) *replyCode = bytes[0];
    return hydro::decodeEzoResponse(bytes, count, at);
}
// Sleep is addressed only to the EC circuit. The normal rt command in the
// next five-second acquisition wakes it. No sleep response should be read.
class EcRecovery {
    unsigned failures = 0;
    unsigned warmup = 0;
    unsigned missedReplies = 0;
    bool powerCycled = false;
    uint32_t lastPowerCycle = 0;
    bool powerCyclePendingRecovery = false;
    bool attempted = false;
    uint32_t lastAttempt = 0;
public:
    bool missingAfterReset(uint32_t now) const {
        return powerCyclePendingRecovery && now - lastPowerCycle >= 60000U;
    }
    // Wire 2 means address NACK. An acknowledged write with zero reply bytes
    // is also a lost reply. A returned EZO error or busy byte is a response.
    bool needsPowerCycle(bool temperatureValid, uint8_t writeError, int reply,
                         bool idle, uint32_t now) {
        if (!temperatureValid || !(writeError == 2 || (writeError == 0 && reply < 0))) {
            missedReplies = 0;
            return false;
        }
        if (missedReplies < 3) ++missedReplies;
        return missedReplies == 3 && idle && !powerCyclePendingRecovery &&
               (!powerCycled || now - lastPowerCycle >= 60000U);
    }
    void afterPowerCycle(uint32_t now) {
        missedReplies = 0;
        powerCycled = true;
        lastPowerCycle = now;
        powerCyclePendingRecovery = true;
        failures = 0;
        warmup = 4;
        attempted = true;
        lastAttempt = now;
    }
    // Returns true only when a sleep command was attempted this cycle.
    bool observe(hydro::Reading &reading, bool temperatureValid, uint32_t now, uint8_t &sleepError) {
        if (!temperatureValid) {
            failures = 0;
            if (warmup) warmup = 4;
            return false;
        }
        if (reading.status == hydro::ReadStatus::Ready && reading.value >= 0 && reading.value <= 1e9f) {
            failures = 0;
            if (warmup) {
                --warmup;
                reading = hydro::Reading{};
            } else {
                powerCyclePendingRecovery = false;
            }
            return false;
        }
        if (warmup) warmup = 4;
        if (failures < 3) ++failures;
        if (failures < 3 || (attempted && now - lastAttempt < 60000U)) return false;
        lastAttempt = now;
        attempted = true;
        Wire.beginTransmission(ecAddress);
        Wire.write(reinterpret_cast<const uint8_t *>("Sleep"), 5);
        sleepError = Wire.endTransmission();
        if (sleepError == 0) warmup = 4;
        return true;
    }
};
} // namespace water_io
