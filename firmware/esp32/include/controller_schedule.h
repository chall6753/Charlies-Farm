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
#include <cstddef>
#include <cstring>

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

struct NetworkActions { bool connect; bool fetch; bool invalidate; };
/// Scheduling policy only: a failed/offline network must never own sensor time.
class NetworkSchedule {
public:
    NetworkActions poll(uint32_t now, bool connected, bool hasCredentials) {
        if (connected && !wasConnected_) fetch_.restart();
        const NetworkActions result{
            !connected && hasCredentials && reconnect_.due(now),
            connected && fetch_.due(now),
            !connected && wasConnected_};
        wasConnected_ = connected;
        return result;
    }
private:
    Periodic reconnect_{30000}, fetch_{30000};
    bool wasConnected_ = false;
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

struct RemoteState {
    bool valid = false;
    bool pump = false;
    bool fan = false;
    // Conservative freshness origin: the adapter supplies request-start time.
    uint32_t receivedAtMs = 0;
    bool fresh(uint32_t now) const {
        return valid && static_cast<uint32_t>(now - receivedAtMs) < 60000;
    }
};
/**
 * Decode the old endpoint's four id/status fields without relying on row order.
 * Reject duplicates, missing rows and error-page text. Preserve ID 3 as the
 * controller's legacy fan command (the old third-row interpretation). The web
 * UI's differing role assignment remains unresolved. IDs are NOT outlet numbers.
 */
inline RemoteState decodeRemoteState(const char *text, uint32_t at) {
    RemoteState result;
    if (!text || std::strlen(text) != 48) return result;
    uint8_t seen = 0;
    for (size_t i = 0; i < 48; i += 12) {
        if (std::strncmp(text+i,"id:",3) || std::strncmp(text+i+4,"status:",7)) return RemoteState{};
        const char id = text[i+3], state = text[i+11];
        if (id < '1' || id > '4' || (state != '0' && state != '1')) return RemoteState{};
        const uint8_t bit = static_cast<uint8_t>(1U << (id-'1'));
        if (seen & bit) return RemoteState{};
        seen |= bit;
        if (id == '1') result.pump = state == '1';
        if (id == '3') result.fan = state == '1';
    }
    result.valid = seen == 15;
    result.receivedAtMs = at;
    return result;
}
struct RelayLevels { bool pumpHigh; bool fanHigh; bool scheduleHigh; };
/// Legacy electrical levels only; LOW is not a verified all-outlets-OFF state.
/// A missing/untrusted clock inhibits scheduled HIGH without stopping sampling.
inline RelayLevels relayLevels(const RemoteState &remote, uint32_t now, bool clockValid, uint8_t hour) {
    return {remote.fresh(now) && remote.pump, remote.fresh(now) && remote.fan,
            clockValid && hour >= 7 && hour < 22};
}
/// Reject stale queued samples before starting HTTP; arrival time is not guaranteed.
inline bool telemetryFresh(uint32_t now, uint32_t oldestSampleAtMs) {
    return static_cast<uint32_t>(now - oldestSampleAtMs) <= 10000;
}
} // namespace hydro
