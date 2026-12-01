/**
 * @file outlet_client.h
 * @brief ESP32 stop-and-wait command policy, independent of UART and wall clock.
 * Explicit connect + fresh run request required after faults/reset/STOP. Never
 * replays an uncertain ON. ACKs describe commanded state, not physical feedback.
 */
#pragma once
#include "outlet_protocol.h"
namespace farm {
enum class LinkState { Disconnected, Handshaking, Ready, Running, Fault };
class OutletClient {
public:
    LinkState state() const { return state_; }
    uint8_t acknowledgedMask() const { return acknowledged_; }
    bool hasAcknowledgement() const { return ackKnown_; }
    bool waiting() const { return waiting_; }
    /// Caller supplies a fresh nonzero session token per explicit connection attempt.
    bool connect(uint32_t session, uint32_t now) {
        if (!session || session == session_) return false;
        climate_ = automation_ = false;
        session_ = session; sequence_ = 0; intended_ = acknowledged_ = 0; ackKnown_ = false;
        state_ = LinkState::Handshaking;
        send('H', 0, 0, now); return true;
    }
    bool run(uint8_t outlet, uint16_t durationMs, uint32_t now) {
        const uint8_t mask = outletMask(outlet);
        if (state_ != LinkState::Ready || waiting_ || !mask || !durationMs || durationMs > maxRunMs) return false;
        intended_ = mask; runAt_ = now; duration_ = durationMs;
        state_ = LinkState::Running;
        send('R', mask, durationMs, now); return true;
    }
    /// Start a bounded climate test from fresh demand, or remove demand from it.
    /// Recovered demand needs a new explicit test. A reduction may be retried
    /// by the caller after an outstanding ACK; STOP remains available meanwhile.
    bool setClimate(uint8_t mask, uint32_t now) {
        if (state_ == LinkState::Running && static_cast<uint32_t>(now - runAt_) >= duration_) {
            stop(); return false;
        }
        if (waiting_ && static_cast<uint32_t>(now - sentAt_) >= ackTimeoutMs) {
            fault(); return false;
        }
        if (automation_ || mask & ~climateOutlets) return false;
        if (!mask && climate_) { stop(); return true; }
        if (!mask || waiting_) return false;
        if (state_ == LinkState::Ready) {
            climate_ = true;
            runAt_ = now;
            duration_ = maxRunMs;
            state_ = LinkState::Running;
            intended_ = mask;
            send('C', mask, maxRunMs, now);
            return true;
        }
        if (!climate_ || mask == intended_ || (mask & intended_) != mask) return false;
        intended_ = mask;
        send('C', mask, 0, now);
        return true;
    }
    /// Refresh automatic demand with an independent bounded lease on the Uno.
    /// Heartbeats confirm the link without extending the automatic demand.
    bool setAutomation(uint8_t mask, uint32_t now) {
        tick(now);
        if (waiting_ || (mask & ~automaticOutlets) ||
            (state_ != LinkState::Ready && (state_ != LinkState::Running || !automation_))) return false;
        automation_ = true;
        intended_ = mask;
        state_ = LinkState::Running;
        runAt_ = now;
        duration_ = automationLeaseMs;
        send('T', mask, duration_, now);
        return true;
    }
    /// Priority STOP overwrites unsent work, disconnects and cancels pending ON intent.
    void stop() { cancel(LinkState::Disconnected); }
    void fault() { cancel(LinkState::Fault); }
    void tick(uint32_t now) {
        if (state_ == LinkState::Running && static_cast<uint32_t>(now - runAt_) >= duration_) { stop(); return; }
        if (waiting_ && static_cast<uint32_t>(now - sentAt_) >= ackTimeoutMs) { fault(); return; }
        if (!waiting_ && (state_ == LinkState::Ready || state_ == LinkState::Running) &&
            static_cast<uint32_t>(now - ackAt_) >= heartbeatMs) send('K', 0, 0, now);
    }
    /// Late/wrong-session ACKs cannot authorize a run or extend a timeout.
    void receive(const Frame &frame, uint32_t now) {
        tick(now);
        if (!waiting_ || frame.session != session_ || frame.sequence != pending_.sequence) return;
        if (frame.kind != 'A' || frame.mask != intended_ ||
            (!intended_ && frame.durationMs) || (intended_ && (!frame.durationMs || frame.durationMs > duration_))) {
            fault(); return;
        }
        waiting_ = false; acknowledged_ = frame.mask; ackAt_ = now; ackKnown_ = true;
        if (state_ == LinkState::Handshaking) state_ = LinkState::Ready;
    }
    /// At most one queued frame; adapter copies it only when UART has room for all 37 bytes.
    bool takeTx(Frame &frame) {
        if (!tx_) return false;
        frame = pending_; tx_ = false; return true;
    }
private:
    LinkState state_ = LinkState::Disconnected;
    uint32_t session_ = 0, sequence_ = 0, sentAt_ = 0, ackAt_ = 0, runAt_ = 0;
    uint16_t duration_ = 0;
    uint8_t intended_ = 0, acknowledged_ = 0;
    bool waiting_ = false, tx_ = false, ackKnown_ = false, climate_ = false, automation_ = false;
    Frame pending_;
    void send(char kind, uint8_t mask, uint16_t duration, uint32_t now) {
        if (sequence_ == UINT32_MAX) { fault(); return; }
        pending_.kind = kind; pending_.session = session_; pending_.sequence = ++sequence_;
        pending_.mask = mask; pending_.durationMs = duration;
        waiting_ = tx_ = true; sentAt_ = now;
    }
    void cancel(LinkState next) {
        state_ = next; waiting_ = false; intended_ = acknowledged_ = 0; ackKnown_ = climate_ = automation_ = false;
        pending_ = Frame{}; pending_.session = session_; // X / sequence 0 / no payload
        tx_ = true;
    }
};
} // namespace farm
