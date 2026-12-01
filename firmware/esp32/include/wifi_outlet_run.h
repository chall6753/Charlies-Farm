#pragma once
#include "outlet_client.h"

namespace hydro {
struct WifiOutletStatus {
    uint64_t id = 0;
    char state = 'i';
    char pumpRun[40]{};
    char ecHealth = 0;
    char ruleWire[45]{};
    const char *doseStop = nullptr; // immutable firmware string literal // idle, waiting, acknowledged, done, or fault
};

struct WifiOutletGrant {
    uint64_t id;
    char action; // '1', '3', '4' start; 'k' keeps an existing lease; '0' cancels
    uint32_t requestedAt;
};

/// The control loop owns this state and the Uno client. Network traffic can
/// renew the short permission window, but cannot extend the three-second pulse.
class WifiOutletRun {
public:
    static constexpr uint32_t leaseMs = 1500;
    static constexpr uint16_t pulseMs = 3000;

    WifiOutletStatus status() const { return status_; }
    void offer(const WifiOutletGrant &grant, uint32_t now, uint32_t session, farm::OutletClient &client) {
        service(now, client);
        if (static_cast<uint32_t>(now - grant.requestedAt) >= leaseMs) return;
        if (active()) {
            if (grant.action == 'k' && grant.id == status_.id) leaseAt_ = grant.requestedAt;
            else cancel(client);
            return;
        }
        // A keep-alive can never start an outlet, including after a reboot.
        if (!grant.id || grant.id == status_.id ||
            (grant.action != '1' && grant.action != '3' && grant.action != '4')) return;
        status_.id = grant.id;
        status_.state = client.connect(session, now) ? 'w' : 'f';
        outlet_ = static_cast<uint8_t>(grant.action - '0');
        leaseAt_ = grant.requestedAt;
        runSent_ = false;
    }

    void service(uint32_t now, farm::OutletClient &client) {
        if (!active()) return;
        if (client.state() == farm::LinkState::Fault ||
            static_cast<uint32_t>(now - leaseAt_) >= leaseMs) {
            cancel(client);
            return;
        }
        if (client.state() == farm::LinkState::Disconnected) {
            status_.state = status_.state == 'a' ? 'd' : 'f';
            return;
        }
        if (!runSent_ && client.state() == farm::LinkState::Ready && !client.waiting()) {
            runSent_ = client.run(outlet_, pulseMs, now);
        }
        if (runSent_ && client.state() == farm::LinkState::Running && client.hasAcknowledgement() &&
            client.acknowledgedMask() == farm::outletMask(outlet_)) status_.state = 'a';
    }

    void cancel(farm::OutletClient &client) {
        if (!active()) return;
        client.stop();
        status_.state = 'f';
    }

private:
    bool active() const { return status_.state == 'w' || status_.state == 'a'; }
    WifiOutletStatus status_;
    uint32_t leaseAt_ = 0;
    uint8_t outlet_ = 0;
    bool runSent_ = false;
};
} // namespace hydro
