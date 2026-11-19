/**
 * @file sensor_validation.h
 * @brief Portable sensor sample validation and EZO response decoding.
 *
 * Pure functions: no bus, serial, clock reads or cached last-good value. Callers
 * provide a monotonic timestamp from the same boot and replace failed samples.
 * Ranges are sanity bounds, not calibration or approved growing conditions.
 */
#pragma once
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <cerrno>

namespace hydro {
enum class ReadStatus { Missing, ReadError, Malformed, Ready };
enum class Quality { Valid, Missing, ReadError, Malformed, NonFinite, OutOfRange, Stale, InvalidPolicy };
/// Latest attempt, not last successful sample; Missing defaults to NaN.
struct Reading {
    float value;
    ReadStatus status;
    uint32_t sampledAtMs;
    Reading() : value(NAN), status(ReadStatus::Missing), sampledAtMs(0) {}
    Reading(float v, ReadStatus s, uint32_t at) : value(v), status(s), sampledAtMs(at) {}
};
/// Inclusive bounds in the sensor's units (pH, C, or configured EC units).
struct Range { float minimum; float maximum; };
inline bool validRange(Range range) {
    return std::isfinite(range.minimum) && std::isfinite(range.maximum) && range.minimum < range.maximum;
}
/**
 * @brief Classify one sample without modifying it.
 * @param now Monotonic milliseconds from the same boot as sampledAtMs.
 * @param maxAgeMs Inclusive age limit, nonzero and less than 2^31 ms.
 * @return First failing check: policy, read status, number, range, then age.
 * Samples must not be retained for an entire clock-wrap period.
 */
inline Quality validate(const Reading &r, Range range, uint32_t now, uint32_t maxAgeMs) {
    if (!validRange(range) || maxAgeMs == 0 || maxAgeMs >= 0x80000000UL) return Quality::InvalidPolicy;
    if (r.status == ReadStatus::Missing) return Quality::Missing;
    if (r.status == ReadStatus::ReadError) return Quality::ReadError;
    if (r.status == ReadStatus::Malformed) return Quality::Malformed;
    if (r.status != ReadStatus::Ready) return Quality::ReadError;
    if (!std::isfinite(r.value)) return Quality::NonFinite;
    if (r.value < range.minimum || r.value > range.maximum) return Quality::OutOfRange;
    // Same monotonic clock/boot; unsigned subtraction handles one millis rollover.
    // Future timestamps also fail this age bound. No samples are persisted across resets.
    if (static_cast<uint32_t>(now - r.sampledAtMs) > maxAgeMs) return Quality::Stale;
    return Quality::Valid;
}
inline const char *qualityName(Quality q) {
    switch (q) {
        case Quality::Valid: return "valid";
        case Quality::Missing: return "missing";
        case Quality::ReadError: return "read-error";
        case Quality::Malformed: return "malformed";
        case Quality::NonFinite: return "non-finite";
        case Quality::OutOfRange: return "out-of-range";
        case Quality::Stale: return "stale";
        default: return "invalid-policy";
    }
}
// Pure response decoder: status byte + null-terminated SINGLE numeric field.
// No atof prefix acceptance, no reused last reading, no zero on a failed request.
/**
 * @param bytes Raw frame including its status byte; nullptr is a read failure.
 * @param count Received byte count, at most 32. A terminator must be present.
 * @param at Timestamp assigned to this acquisition attempt, not wall-clock time.
 * @return A new sample; any failure carries NaN rather than an earlier value.
 */
inline Reading decodeEzoResponse(const uint8_t *bytes, size_t count, uint32_t at) {
    if (!bytes || count == 0 || bytes[0] != 1) return Reading(NAN, ReadStatus::ReadError, at);
    if (count > 32) return Reading(NAN, ReadStatus::Malformed, at);
    char text[32] = {};
    size_t length = 0;
    bool terminated = false;
    for (size_t i = 1; i < count; ++i) {
        if (bytes[i] == 0) { terminated = true; break; }
        text[length++] = static_cast<char>(bytes[i]);
    }
    if (!terminated || length == 0) return Reading(NAN, ReadStatus::Malformed, at);
    // Permit only decimal/scientific numeric syntax; reject whitespace, hex, units and CSV.
    for (size_t i = 0; i < length; ++i) {
        const char c = text[i];
        if (!((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' || c == 'e' || c == 'E'))
            return Reading(NAN, ReadStatus::Malformed, at);
    }
    errno = 0;
    char *end = nullptr;
    const float value = std::strtof(text, &end);
    if (end == text || *end != '\0' || errno == ERANGE || !std::isfinite(value))
        return Reading(NAN, ReadStatus::Malformed, at);
    return Reading(value, ReadStatus::Ready, at);
}
} // namespace hydro
