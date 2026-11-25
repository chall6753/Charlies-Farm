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

enum class EcQuery { ProbeConstant, Outputs };
enum class EcReplyStatus { Available, Missing, Unexpected };

struct EcReply {
  EcReplyStatus status;
  const char* text; // Borrows the caller's reply buffer for immediate reporting.
};

// A null response denotes a failed transaction. Keep unexpected payloads visible
// for troubleshooting, and preserve the circuit's original units and formatting.
inline EcReply classifyEcReply(EcQuery query, const char* response) {
  if (!response) return {EcReplyStatus::Missing, nullptr};
  const char* prefix = query == EcQuery::ProbeConstant ? "?K," : "?O,";
  if (std::strncmp(response, prefix, 3) == 0 && response[3] != '\0')
    return {EcReplyStatus::Available, response + 3};
  return {EcReplyStatus::Unexpected, response};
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
