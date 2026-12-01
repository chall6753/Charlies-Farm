/** @file climate_rules_test.cpp
 * @brief Exercise climate demand with simulated samples and time.
 */
#include <cassert>
#include "climate_rules.h"

int main() {
    using namespace hydro;
    constexpr uint32_t now = 20000;
    const auto fresh = [](float value) { return Reading(value, ReadStatus::Ready, now); };
    const Reading missing;
    const Reading staleHot(30, ReadStatus::Ready, now - 10001);
    const Reading staleCold(15, ReadStatus::Ready, now - 10001);
    const Reading staleHumid(90, ReadStatus::Ready, now - 10001);

    auto demand = evaluateClimate(fresh(18), fresh(28), fresh(50), now, {});
    assert(demand.heater && demand.fan());
    demand = evaluateClimate(fresh(19), fresh(28), fresh(50), now, demand);
    assert(demand.heater);
    assert(!evaluateClimate(fresh(20), fresh(28), fresh(50), now, demand).heater);
    assert(!evaluateClimate(missing, fresh(28), fresh(50), now, demand).heater);
    demand = evaluateClimate(staleCold, fresh(28), fresh(50), now, demand);
    assert(!demand.heater);
    assert(!evaluateClimate(fresh(19), fresh(28), fresh(50), now, demand).heater);

    demand = evaluateClimate(fresh(22), fresh(26), fresh(75), now, {});
    assert(!demand.heater && demand.fanForTemperature && demand.fanForHumidity);
    demand = evaluateClimate(fresh(22), fresh(25), fresh(70), now, demand);
    assert(demand.fanForTemperature && demand.fanForHumidity);
    assert(!evaluateClimate(fresh(22), fresh(24), fresh(65), now, demand).fan());
    const auto humidOnly = evaluateClimate(fresh(22), staleHot, fresh(75), now, demand);
    assert(!humidOnly.fanForTemperature && humidOnly.fanForHumidity && humidOnly.fan());
    const auto hotOnly = evaluateClimate(fresh(22), fresh(26), staleHumid, now, demand);
    assert(hotOnly.fanForTemperature && !hotOnly.fanForHumidity && hotOnly.fan());
    assert(!evaluateClimate(fresh(22), missing, staleHumid, now, demand).fan());
    assert(!evaluateClimate(fresh(22), fresh(25), fresh(70), now, {}).fan());
    const Reading failed(30, ReadStatus::ReadError, now);
    assert(!evaluateClimate(fresh(22), failed, fresh(101), now, demand).fan());
    assert(!evaluateClimate(fresh(22), fresh(15), missing, now, {}).heater);
    assert(evaluateClimate(fresh(17), missing, missing, now, {}).heater);
    const Reading ageLimit(18, ReadStatus::Ready, now - 10000);
    assert(evaluateClimate(ageLimit, missing, missing, now, {}).heater);
    ClimatePolicy invalid;
    invalid.heatOff = invalid.heatOn;
    const auto rejected = evaluateClimate(fresh(22), fresh(15), fresh(95), now, demand, invalid);
    assert(!rejected.heater && !rejected.fan());
}
