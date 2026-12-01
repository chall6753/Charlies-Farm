#pragma once
#include "dosing_simulation.h"
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace hydro {
enum class PumpStatus { Idle, Running, Unknown };

inline PumpStatus pumpStatus(const char *text) {
    if (strncmp(text, "?D,", 3)) return PumpStatus::Unknown;
    const char *state = strchr(text + 3, ',');
    if (!state || state == text + 3) return PumpStatus::Unknown;
    char *end = nullptr;
    const double volume = std::strtod(text + 3, &end);
    if (end != state || !std::isfinite(volume)) return PumpStatus::Unknown;
    if (!strcmp(state, ",0")) return PumpStatus::Idle;
    if (!strcmp(state, ",1")) return PumpStatus::Running;
    return PumpStatus::Unknown;
}

inline bool pumpIdentity(const char *text) {
    return !strncasecmp(text, "?i,PMP,", 7) && text[7];
}

inline bool pumpStartupDisabled(const char *text) {
    if (strncasecmp(text, "?Dstart,", 8)) return false;
    char *end = nullptr;
    const double volume = std::strtod(text + 8, &end);
    return end != text + 8 && *end == '\0' && volume == 0;
}

inline double pumpMotorVoltage(const char *text) {
    if (strncasecmp(text, "?PV,", 4)) return NAN;
    char *end = nullptr;
    const double voltage = std::strtod(text + 4, &end);
    return end != text + 4 && *end == '\0' && std::isfinite(voltage) && voltage >= 0 ? voltage : NAN;
}

enum class PumpCheck { Pending, Ready, Identity, Startup, Idle };

/// Read-only, nonblocking commissioning. The USB check can also read the
/// motor supply without adding any queries to the automatic dose preflight.
class PumpPreflight {
public:
    // Allow for the maximum I2C write time as well as pump processing.
    static constexpr uint32_t responseMs = 400;
    bool busy() const { return index_ < dosePumpAddresses.size(); }
    bool start(bool readMotorVoltage = false) {
        if (busy()) return false;
        result_ = {};
        voltage_.fill(NAN);
        readMotorVoltage_ = readMotorVoltage;
        index_ = step_ = 0;
        awaiting_ = false;
        return true;
    }
    PumpCheck result(unsigned index) const { return result_[index]; }
    double voltage(unsigned index) const { return voltage_[index]; }
    template<class Port>
    void service(Port &port, uint32_t now) {
        if (!busy()) return;
        const uint8_t address = dosePumpAddresses[index_];
        const char *const queries[] = {"i", "Dstart,?", "D,?", "PV,?"};
        const PumpCheck failures[] = {PumpCheck::Identity, PumpCheck::Startup, PumpCheck::Idle, PumpCheck::Ready};
        if (!awaiting_) {
            if (!port.send(address, queries[step_])) finish(failures[step_]);
            else { awaiting_ = true; sentAt_ = now; }
            return;
        }
        if (now - sentAt_ < responseMs) return;
        awaiting_ = false;
        char text[32]{};
        const bool received = port.reply(address, text);
        if (step_ == 3) {
            if (received) voltage_[index_] = pumpMotorVoltage(text);
            finish(PumpCheck::Ready);
            return;
        }
        const bool valid = received &&
            (step_ == 0 ? pumpIdentity(text) :
             step_ == 1 ? pumpStartupDisabled(text) : pumpStatus(text) == PumpStatus::Idle);
        if (!valid) finish(failures[step_]);
        else if (++step_ == 3 && !readMotorVoltage_) finish(PumpCheck::Ready);
    }
private:
    void finish(PumpCheck result) {
        result_[index_++] = result;
        step_ = 0;
    }
    std::array<PumpCheck, dosePumpAddresses.size()> result_{};
    std::array<double, dosePumpAddresses.size()> voltage_{};
    bool readMotorVoltage_ = false;
    unsigned index_ = dosePumpAddresses.size(), step_ = 0;
    uint32_t sentAt_ = 0;
    bool awaiting_ = false;
};
} // namespace hydro
