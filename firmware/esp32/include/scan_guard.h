/** @file scan_guard.h
 * @brief Pure timing policy for the sensor-only I2C inventory.
 * No Arduino or hardware access; elapsed time is supplied by the caller.
 */
#pragma once
#include <cstdint>

namespace diagnostic {
class ScanGuard {
 public:
  // A slow bus may return NACK rather than timeout. Either bound prevents an
  // address sweep from hiding the fault for minutes. Never treat NACK as ACK.
  bool observe(uint8_t error, uint32_t elapsedMs) {
    if (error == 5) ++consecutiveTimeouts_;
    else consecutiveTimeouts_ = 0;
    return consecutiveTimeouts_ >= 2 || elapsedMs >= 4000;
  }
 private:
  uint8_t consecutiveTimeouts_ = 0;
};
} // namespace diagnostic
