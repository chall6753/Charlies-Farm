#include <array>
#include <cassert>
#include <cstring>
#include <iostream>
#include "pump_preflight.h"

struct Transaction {
    uint8_t address;
    const char *query;
    const char *response;
};

template<size_t Count>
struct FakeBus {
    const std::array<Transaction, Count> &expected;
    unsigned completed = 0;
    uint32_t now = 0, sentAt = 0;
    bool awaiting = false;

    bool send(uint8_t address, const char *query) {
        assert(!awaiting && completed < Count);
        const auto &item = expected[completed];
        assert(address == item.address && strcmp(item.query, query) == 0);
        awaiting = true;
        sentAt = now;
        return true;
    }
    bool reply(uint8_t address, char (&text)[32]) {
        assert(awaiting && now - sentAt >= hydro::PumpPreflight::responseMs);
        awaiting = false;
        const auto &item = expected[completed++];
        assert(address == item.address);
        if (!item.response) return false;
        assert(strlen(item.response) < sizeof text);
        strcpy(text, item.response);
        return true;
    }
};

template<size_t Count>
auto sample(const std::array<Transaction, Count> &responses) {
    FakeBus<Count> bus{responses};
    hydro::PumpPreflight check;
    assert(!check.busy() && check.start() && !check.start());
    for (bus.now = 0; bus.now < 4000 && check.busy(); ++bus.now)
        check.service(bus, bus.now);
    assert(!check.busy() && !bus.awaiting && bus.completed == Count);
    return std::array{check.result(0), check.result(1), check.result(2)};
}

int main() {
    using hydro::PumpCheck;
    constexpr auto allIdle = std::array{
        Transaction{4, "i", "?i,PMP,1.04"}, Transaction{4, "Dstart,?", "?Dstart,0.00"}, Transaction{4, "D,?", "?D,0.00,0"},
        Transaction{3, "i", "?i,PMP,1.04"}, Transaction{3, "Dstart,?", "?Dstart,0.00"}, Transaction{3, "D,?", "?D,0.00,0"},
        Transaction{1, "i", "?i,PMP,1.04"}, Transaction{1, "Dstart,?", "?Dstart,0.00"}, Transaction{1, "D,?", "?D,0.00,0"},
    };
    assert((sample(allIdle) == std::array{PumpCheck::Ready, PumpCheck::Ready, PumpCheck::Ready}));
    constexpr auto failures = std::array{
        Transaction{4, "i", nullptr},
        Transaction{3, "i", "?i,PMP,1.04"}, Transaction{3, "Dstart,?", "?Dstart,1.00"},
        Transaction{1, "i", "?i,PMP,1.04"}, Transaction{1, "Dstart,?", "?Dstart,0.00"}, Transaction{1, "D,?", "?D,0.00,1"},
    };
    assert((sample(failures) == std::array{PumpCheck::Identity, PumpCheck::Startup, PumpCheck::Idle}));
    assert(!hydro::pumpIdentity("?i,EC,2.15"));
    assert(!hydro::pumpStartupDisabled("?Dstart,0.00,garbage"));
    assert(hydro::pumpStatus("?D,bad,0") == hydro::PumpStatus::Unknown);
    constexpr auto voltageSamples = std::array{
        Transaction{4, "i", "?i,PMP,1.04"}, Transaction{4, "Dstart,?", "?Dstart,0.00"},
        Transaction{4, "D,?", "?D,0.00,0"}, Transaction{4, "PV,?", "?PV,0.00"},
        Transaction{3, "i", "?i,PMP,1.04"}, Transaction{3, "Dstart,?", "?Dstart,0.00"},
        Transaction{3, "D,?", "?D,0.00,0"}, Transaction{3, "PV,?", "?PV,13.86"},
        Transaction{1, "i", "?i,PMP,1.04"}, Transaction{1, "Dstart,?", "?Dstart,0.00"},
        Transaction{1, "D,?", "?D,0.00,0"}, Transaction{1, "PV,?", nullptr},
    };
    FakeBus<voltageSamples.size()> bus{voltageSamples};
    hydro::PumpPreflight check;
    assert(check.start(true));
    for (bus.now = 0; bus.now < 5500 && check.busy(); ++bus.now)
        check.service(bus, bus.now);
    assert(!check.busy() && bus.completed == voltageSamples.size());
    assert(check.voltage(0) == 0.0 && check.voltage(1) == 13.86 && std::isnan(check.voltage(2)));
    assert(check.result(2) == PumpCheck::Ready);
    assert(std::isnan(hydro::pumpMotorVoltage("?PV,13.86,0")));
    std::cout << "Pump preflight PASS: confirmed address order, only read queries, idle, startup, and missing replies.\n";
}
