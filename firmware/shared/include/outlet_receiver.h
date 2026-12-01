/**
 * @file outlet_receiver.h
 * @brief Uno command/timeout policy with explicit time and no hardware access.
 * Hardware adapter applies mask() to the shared per-outlet polarity map.
 * Duplicates acknowledge current intent but never renew deadlines or restart a run.
 */
#pragma once
#include "outlet_protocol.h"
namespace farm {
class OutletReceiver {
public:
    explicit OutletReceiver(bool allowAutomation = false) : allowAutomation_(allowAutomation) {}
    uint8_t mask() const { return mask_; }
    /// On reset, malformed traffic or link loss, forget session and command all OFF.
    void fail() { session_ = 0; mask_ = 0; duration_ = 0; climate_ = automation_ = false; }
    void tick(uint32_t now) {
        if (session_ && static_cast<uint32_t>(now - contactAt_) >= linkTimeoutMs) fail();
        if (automation_ && static_cast<uint32_t>(now - runAt_) >= duration_) fail();
        else if (mask_ && static_cast<uint32_t>(now - runAt_) >= duration_) mask_ = 0;
    }
    Frame receive(const Frame &frame, uint32_t now) {
        tick(now); // expired sessions cannot be resurrected by a late heartbeat
        if (frame.kind == 'X' && !frame.mask && !frame.durationMs) {
            fail(); return reply(frame, now, 'A'); // STOP works even out of session/order
        }
        if (!frame.session) return reject(frame, now);
        if (frame.session == session_ && frame.sequence == last_.sequence) {
            if (!sameFrame(frame, last_)) return reject(frame, now);
            return reply(frame, now, 'A'); // exact retry: do not refresh contactAt_ or runAt_
        }
        if (frame.kind == 'H' && frame.sequence == 1 && !frame.mask && !frame.durationMs) {
            if (frame.session == session_) return reject(frame, now);
            fail(); session_ = frame.session;
        } else {
            if (frame.session != session_ || last_.sequence == UINT32_MAX || frame.sequence != last_.sequence + 1)
                return reject(frame, now);
            if (frame.kind == 'R') {
                if (automation_ || climate_ || mask_ || !singleOutlet(frame.mask) || !frame.durationMs || frame.durationMs > maxRunMs)
                    return reject(frame, now);
                mask_ = frame.mask; duration_ = frame.durationMs; runAt_ = now;
            } else if (frame.kind == 'C') {
                if (automation_ || !frame.mask || (frame.mask & ~climateOutlets)) return reject(frame, now);
                if (climate_) {
                    // Reductions preserve the original deadline and never re-add a cleared load.
                    if (frame.durationMs || frame.mask == mask_ || (frame.mask & mask_) != frame.mask)
                        return reject(frame, now);
                    mask_ = frame.mask;
                } else {
                    if (mask_ || frame.durationMs != maxRunMs) return reject(frame, now);
                    climate_ = true; mask_ = frame.mask; duration_ = frame.durationMs; runAt_ = now;
                }
            } else if (frame.kind == 'T') {
                if (!allowAutomation_ || climate_ || (!automation_ && duration_) ||
                    (frame.mask & ~automaticOutlets) || frame.durationMs != automationLeaseMs)
                    return reject(frame, now);
                automation_ = true;
                mask_ = frame.mask;
                duration_ = frame.durationMs;
                runAt_ = now;
            } else if (frame.kind != 'K' || frame.mask || frame.durationMs) return reject(frame, now);
        }
        last_ = frame; contactAt_ = now;
        return reply(frame, now, 'A');
    }
private:
    uint32_t session_ = 0, contactAt_ = 0, runAt_ = 0;
    uint16_t duration_ = 0;
    uint8_t mask_ = 0;
    bool climate_ = false, automation_ = false;
    const bool allowAutomation_;
    Frame last_;
    Frame reply(const Frame &request, uint32_t now, char kind) const {
        Frame response;
        response.kind = kind; response.session = request.session; response.sequence = request.sequence;
        response.mask = mask_;
        response.durationMs = mask_ ? static_cast<uint16_t>(duration_ - static_cast<uint32_t>(now - runAt_)) : 0;
        return response;
    }
    Frame reject(const Frame &frame, uint32_t now) { fail(); return reply(frame, now, 'E'); }
};
} // namespace farm
