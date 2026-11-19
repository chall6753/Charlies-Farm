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
inline bool requestCompensatedEc(float temperature) {
    if (!std::isfinite(temperature) || temperature < -200 || temperature > 850) return false;
    char text[24];
    const int count = std::snprintf(text, sizeof(text), "rt,%.3f", static_cast<double>(temperature));
    if (count <= 0 || static_cast<size_t>(count) >= sizeof(text)) return false;
    Wire.beginTransmission(ecAddress);
    Wire.write(reinterpret_cast<const uint8_t *>(text), static_cast<size_t>(count));
    return Wire.endTransmission() == 0;
}
/**
 * @brief Read one bounded frame after the caller's conversion wait.
 * @param requested True only if this cycle's request succeeded; false never reads the bus.
 * @param at Acquisition timestamp from millis(), supplied before the transaction.
 * @return Fresh decoded sample or explicit failure; no automatic retries or reuse.
 */
inline hydro::Reading receiveReading(uint8_t address, bool requested, uint32_t at) {
    if (!sensorAddress(address) || !requested) return hydro::Reading(NAN, hydro::ReadStatus::ReadError, at);
    uint8_t bytes[32];
    Wire.requestFrom(address, static_cast<uint8_t>(sizeof(bytes)));
    size_t count = 0;
    while (Wire.available() && count < sizeof(bytes)) bytes[count++] = static_cast<uint8_t>(Wire.read());
    return hydro::decodeEzoResponse(bytes, count, at);
}
} // namespace water_io
