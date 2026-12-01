#pragma once
#include "climate_rules.h"
#include "outlet_client.h"

namespace hydro {
struct AutomationSamples {
    Reading water, air, humidity;
    uint32_t clockAt = 0;
    uint16_t minuteOfDay = 0;
    bool clockValid = false;
};

/// Single owner of automatically refreshed relay demand. An operator must arm
/// after boot or a link fault. Fresh sensor samples are still required to act.
class AutomationRun {
public:
    static constexpr uint32_t refreshMs = 700;
    static constexpr uint32_t clockMaxAgeMs = 3000;

    bool armed() const { return armed_; }
    uint8_t requested() const { return sentMask_; }
    bool arm(uint32_t now, uint32_t session, farm::OutletClient &client) {
        if (armed_ || !client.connect(session, now)) return false;
        armed_ = true;
        submitted_ = false;
        return true;
    }
    void stop(farm::OutletClient &client) {
        armed_ = submitted_ = false;
        sentMask_ = 0;
        demand_ = {};
        client.stop();
    }
    void service(const AutomationSamples &samples, uint32_t now, farm::OutletClient &client) {
        if (!armed_) return;
        if (client.state() == farm::LinkState::Fault || client.state() == farm::LinkState::Disconnected) {
            stop(client);
            return;
        }
        demand_ = evaluateClimate(samples.water, samples.air, samples.humidity, now, demand_);
        // The clock service supplies fresh Mountain wall time from the RTC
        // or a bounded holdover after an authenticated Wi-Fi update.
        const bool light = samples.clockValid && now - samples.clockAt < clockMaxAgeMs &&
            samples.minuteOfDay >= 6 * 60 && samples.minuteOfDay < 21 * 60;
        const uint8_t desired = (demand_.heater ? farm::outletMask(1) : 0) |
            (light ? farm::outletMask(3) : 0) | (demand_.fan() ? farm::outletMask(4) : 0);
        if (!submitted_ || desired != sentMask_ || now - sentAt_ >= refreshMs) {
            if (!client.setAutomation(desired, now)) return;
            sentAt_ = now;
            sentMask_ = desired;
            submitted_ = true;
        }
    }

private:
    ClimateDemand demand_;
    uint32_t sentAt_ = 0;
    uint8_t sentMask_ = 0;
    bool armed_ = false, submitted_ = false;
};
} // namespace hydro
