/**
 * @file diagnostic_parse.h
 * @brief Pure parsing helpers for the sensor-only diagnostic image.
 *
 * Identity matching prevents reading a device whose type does not match.
 * Numeric parsing accepts a single complete finite field and caller-supplied bounds.
 * These helpers do not communicate with devices or establish calibration.
 */
#pragma once
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace diagnostic {
// Require the complete EZO identity token, not a prefix such as "pH-PMP".
inline bool matchesIdentity(const char* response, const char* expected) {
  if (std::strncmp(response, "?I,", 3) != 0) return false;
  const size_t length = std::strlen(expected);
  return std::strncmp(response + 3, expected, length) == 0 &&
         response[3 + length] == ',';
}

inline bool parseReading(const char* response, float minimum, float maximum,
                         float& value) {
  char* end = nullptr;
  const float parsed = std::strtof(response, &end);
  // No stale fallback, partial number, multi-field EC output or NaN accepted.
  if (end == response || *end != '\0' || !std::isfinite(parsed) ||
      parsed < minimum || parsed > maximum) return false;
  value = parsed;
  return true;
}
} // namespace diagnostic
