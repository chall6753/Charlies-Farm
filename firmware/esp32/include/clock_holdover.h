#pragma once
#include <stdint.h>

namespace hydro {
struct ClockSync {
    uint32_t localEpoch;
    uint32_t receivedAt;
};

inline bool validClockEpoch(uint32_t epoch) {
    return epoch >= 946684800U && epoch < 4102444800U;
}

inline uint32_t parseClockEpoch(const char *digits) {
    uint64_t epoch = 0;
    for (int i = 0; i < 10; ++i) {
        if (digits[i] < '0' || digits[i] > '9') return 0;
        epoch = epoch * 10 + (digits[i] - '0');
    }
    if (epoch > UINT32_MAX || !validClockEpoch(static_cast<uint32_t>(epoch))) return 0;
    return static_cast<uint32_t>(epoch);
}

/// Keep time through a temporary Wi-Fi or RTC fault using monotonic uptime.
class ClockHoldover {
public:
    static constexpr uint32_t maxAgeMs = 4U * 60 * 60 * 1000;

    bool accept(ClockSync sync, uint32_t now) {
        if (!validClockEpoch(sync.localEpoch) || now - sync.receivedAt >= 3000) return false;
        anchor_ = sync;
        return true;
    }

    uint32_t read(uint32_t now) {
        const uint32_t age = now - anchor_.receivedAt;
        if (age >= maxAgeMs) anchor_.localEpoch = 0;
        if (!anchor_.localEpoch) return 0;
        const uint32_t epoch = anchor_.localEpoch + age / 1000;
        return validClockEpoch(epoch) ? epoch : 0;
    }

private:
    ClockSync anchor_{};
};
} // namespace hydro
