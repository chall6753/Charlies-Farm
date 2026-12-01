#include <cassert>
#include <cstdio>
#include "clock_holdover.h"

int main() {
    using namespace hydro;
    constexpr uint32_t epoch = 1795996800U;
    assert(parseClockEpoch("1795996800") == epoch);
    assert(parseClockEpoch("0946684800") == 946684800U);
    assert(parseClockEpoch("0000000000") == 0);
    assert(parseClockEpoch("1795A96800") == 0);
    assert(parseClockEpoch("4294967296") == 0);
    assert(parseClockEpoch("4102444800") == 0);

    ClockHoldover clock;
    assert(clock.read(50) == 0);
    assert(!clock.accept({epoch, 100}, 3100));
    constexpr uint32_t beforeWrap = UINT32_MAX - 499;
    assert(clock.accept({epoch, beforeWrap}, beforeWrap));
    assert(clock.read(500) == epoch + 1);
    assert(clock.read(beforeWrap + ClockHoldover::maxAgeMs - 1) != 0);
    assert(clock.read(beforeWrap + ClockHoldover::maxAgeMs) == 0);
    assert(clock.read(beforeWrap + 100) == 0);
    assert(clock.accept({epoch + 3600, 10000}, 10000));
    assert(clock.read(11000) == epoch + 3601);
    puts("Clock holdover PASS: UTC encoding bounds, stale sync, uptime rollover, expiry and resync.");
}
