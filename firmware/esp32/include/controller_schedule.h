/**
 * @file controller_schedule.h
 * @brief Portable timing and freshness rules; no hardware, sleeps or threads.
 *
 * Caller supplies monotonic milliseconds from one boot. Intervals must be below
 * 2^31 ms; frequent polling is required. Missed periods coalesce, never catch up
 * in a burst. Actual I/O is performed by the adapter after an action is returned.
 */
#pragma once
#include <cstdint>

namespace hydro {
class Periodic {
public:
    explicit Periodic(uint32_t interval) : interval_(interval) {}
    /// First poll is due; later polls require a full interval since last service.
    bool due(uint32_t now) {
        if (first_ || static_cast<uint32_t>(now - last_) >= interval_) {
            first_ = false; last_ = now; return true;
        }
        return false;
    }
    void restart() { first_ = true; }
private:
    uint32_t interval_;
    uint32_t last_ = 0;
    bool first_ = true;
};

enum class SensorAction { None, Begin, ReadPhTemperature, ReadEc, Abort };
class AcquisitionSchedule {
public:
    static constexpr uint32_t samplePeriodMs = 5000;
    static constexpr uint32_t conversionMs = 1000;
    static constexpr uint32_t cycleTimeoutMs = 8000;
    /** Return at most one action per poll. Complete each non-None action exactly
     * once after I/O finishes, before polling again. No concurrent callers. */
    SensorAction poll(uint32_t now) {
        if (stage_ != SensorAction::None && static_cast<uint32_t>(now - began_) >= cycleTimeoutMs)
            return SensorAction::Abort;
        if (stage_ == SensorAction::None) return period_.due(now) ? SensorAction::Begin : SensorAction::None;
        return static_cast<uint32_t>(now - stageAt_) >= conversionMs ? stage_ : SensorAction::None;
    }
    /// now must be captured AFTER I/O, so conversion waits are never shortened by bus latency.
    void complete(SensorAction action, uint32_t now) {
        if (action == SensorAction::Begin) { began_ = now; stage_ = SensorAction::ReadPhTemperature; }
        else if (action == SensorAction::ReadPhTemperature) stage_ = SensorAction::ReadEc;
        else if (action == SensorAction::ReadEc || action == SensorAction::Abort) stage_ = SensorAction::None;
        stageAt_ = now;
    }
private:
    Periodic period_{samplePeriodMs};
    SensorAction stage_ = SensorAction::None;
    uint32_t began_ = 0;
    uint32_t stageAt_ = 0;
};

/// Reject stale queued samples before starting HTTP; arrival time is not guaranteed.
inline bool telemetryFresh(uint32_t now, uint32_t oldestSampleAtMs) {
    return static_cast<uint32_t>(now - oldestSampleAtMs) <= 10000;
}
} // namespace hydro
