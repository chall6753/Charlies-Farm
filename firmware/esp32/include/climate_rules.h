/** @file climate_rules.h
 * @brief Host-testable climate decisions for simulated readings.
 * Returns demand only. No GPIO, outlet commands, or dosing.
 */
#pragma once
#include "sensor_validation.h"

namespace hydro {
struct ClimatePolicy {
    // Example thresholds for simulation. Temperatures are in C, humidity in % RH.
    float heatOn = 18, heatOff = 20;
    float fanTempOff = 24, fanTempOn = 26;
    float fanHumidityOff = 65, fanHumidityOn = 75;
    uint32_t maxAgeMs = 10000;
};

struct ClimateDemand {
    bool heater = false;
    bool fanForTemperature = false;
    bool fanForHumidity = false;
    bool fan() const { return fanForTemperature || fanForHumidity; }
};

// Pass the previous demand from this session to apply hysteresis. An invalid
// sample clears its own demand so recovery inside a deadband cannot restart it.
inline ClimateDemand evaluateClimate(const Reading &waterTemperature, const Reading &airTemperature,
                                     const Reading &humidity,
                                     uint32_t now, ClimateDemand previous,
                                     const ClimatePolicy &policy = ClimatePolicy{}) {
    constexpr Range temperatureRange{-40, 125};
    constexpr Range humidityRange{0, 100};
    if (!(temperatureRange.minimum <= policy.heatOn && policy.heatOn < policy.heatOff &&
          policy.heatOff <= temperatureRange.maximum &&
          temperatureRange.minimum <= policy.fanTempOff && policy.fanTempOff < policy.fanTempOn &&
          policy.fanTempOn <= temperatureRange.maximum &&
          humidityRange.minimum <= policy.fanHumidityOff &&
          policy.fanHumidityOff < policy.fanHumidityOn &&
          policy.fanHumidityOn <= humidityRange.maximum))
        return {};

    ClimateDemand next;
    if (validate(waterTemperature, temperatureRange, now, policy.maxAgeMs) == Quality::Valid) {
        next.heater = previous.heater ? waterTemperature.value < policy.heatOff
                                      : waterTemperature.value <= policy.heatOn;
    }
    if (validate(airTemperature, temperatureRange, now, policy.maxAgeMs) == Quality::Valid) {
        next.fanForTemperature = previous.fanForTemperature ? airTemperature.value > policy.fanTempOff
                                                            : airTemperature.value >= policy.fanTempOn;
    }
    if (validate(humidity, humidityRange, now, policy.maxAgeMs) == Quality::Valid) {
        next.fanForHumidity = previous.fanForHumidity ? humidity.value > policy.fanHumidityOff
                                                      : humidity.value >= policy.fanHumidityOn;
    }
    return next;
}
} // namespace hydro
