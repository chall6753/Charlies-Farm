/**
 * @file dosing_decisions.h
 * @brief Pure, stateless dosing previews from a validated water snapshot.
 *
 * Suggestions are observations, not executable commands. No volumes or pump
 * executor exist. Dosing stays disabled even when simulated thresholds are crossed.
 * Read sensor_validation.h first; hardware adaptation lives in water_sensor_io.h.
 */
#pragma once
#include "sensor_validation.h"

namespace hydro {
// There is no actuator interface or enable switch in this analysis module.
constexpr bool dosingEnabled = false;
constexpr uint8_t phDownPumpAddress = 0x01;
constexpr uint32_t doseIntervalMs = 300000;
enum class PhSuggestion { None, Lower };
enum class DecisionReason { InRange, ThresholdCrossed, LowPhAttention, InvalidSensor, UnitsUnconfirmed, InvalidPolicy };
/// One acquisition cycle; reset this snapshot before requesting new samples.
struct WaterReadings { Reading ph; Reading ec; Reading temperature; };
/// Comparison configuration for analysis only; EC threshold and reading units must match.
struct DosingPolicy {
    // Broad sensor sanity bounds, NOT crop targets or validated operating limits.
    Range phRange = {0, 14};
    Range ecRange = {0, 1000000000};
    Range temperatureRange = {-200, 850};
    uint32_t maxAgeMs = 10000;
    // Legacy thresholds retained for comparison only; volume/calibration not modeled.
    float phLow = 5.5f;
    float phHigh = 6.3f;
    float ecLow = 1200;
    bool ecUnitsConfirmed = false;
};

inline DosingPolicy nftLettucePolicy() {
    DosingPolicy policy;
    policy.phHigh = 6.2f;
    policy.ecLow = 1300; // Atlas EZO conductivity output in µS/cm.
    policy.ecUnitsConfirmed = true;
    return policy;
}
/// Per-branch reasons explain why a suggestion is absent; validity is not calibration.
struct DosingPreview {
    Quality phQuality = Quality::Missing;
    Quality ecQuality = Quality::Missing;
    Quality temperatureQuality = Quality::Missing;
    PhSuggestion ph = PhSuggestion::None;
    uint8_t phPumpAddress = 0; // Only set for a pH Down recommendation.
    bool nutrients = false;
    DecisionReason phReason = DecisionReason::InvalidSensor;
    DecisionReason nutrientReason = DecisionReason::InvalidSensor;
};
/// Reject contradictory/non-finite settings rather than silently correcting thresholds.
inline bool validPolicy(const DosingPolicy &p) {
    return validRange(p.phRange) && validRange(p.ecRange) && validRange(p.temperatureRange) &&
        p.maxAgeMs > 0 && p.maxAgeMs < 0x80000000UL &&
        std::isfinite(p.phLow) && std::isfinite(p.phHigh) && std::isfinite(p.ecLow) &&
        p.phLow >= p.phRange.minimum && p.phHigh <= p.phRange.maximum && p.phLow < p.phHigh &&
        p.ecLow >= p.ecRange.minimum && p.ecLow <= p.ecRange.maximum;
}
/**
 * @brief Recompute advisory decisions from scratch; never preserve a previous suggestion.
 * @param r Latest pH, EC and water-temperature attempts.
 * @param now Caller-provided monotonic time in milliseconds.
 * @param p Sanity bounds, age bound and unverified legacy comparison thresholds.
 * @return Independent pH and nutrient previews, with validity and inhibition reasons.
 * pH thresholds are inclusive; EC uses strict less-than. Nutrients require fresh
 * EC and temperature plus confirmed units. No side effects or chemical delivery.
 */
inline DosingPreview evaluateDosing(const WaterReadings &r, uint32_t now, const DosingPolicy &p) {
    DosingPreview result;
    result.phQuality = validate(r.ph, p.phRange, now, p.maxAgeMs);
    result.ecQuality = validate(r.ec, p.ecRange, now, p.maxAgeMs);
    result.temperatureQuality = validate(r.temperature, p.temperatureRange, now, p.maxAgeMs);
    if (!validPolicy(p)) {
        result.phReason = result.nutrientReason = DecisionReason::InvalidPolicy;
        return result;
    }
    // Independent branches: failed EC never becomes a nutrient recommendation;
    // failed pH never reuses a prior acid/base decision.
    if (result.phQuality == Quality::Valid) {
        if (r.ph.value <= p.phLow) {
            result.phReason = DecisionReason::LowPhAttention;
        } else if (r.ph.value >= p.phHigh) {
            result.ph = PhSuggestion::Lower;
            result.phPumpAddress = phDownPumpAddress;
            result.phReason = DecisionReason::ThresholdCrossed;
        } else {
            result.phReason = DecisionReason::InRange;
        }
    }
    // Temperature is required because the controller requests temperature-compensated EC.
    if (result.ecQuality == Quality::Valid && result.temperatureQuality == Quality::Valid) {
        if (!p.ecUnitsConfirmed) result.nutrientReason = DecisionReason::UnitsUnconfirmed;
        else {
            result.nutrients = r.ec.value < p.ecLow;
            result.nutrientReason = result.nutrients ? DecisionReason::ThresholdCrossed : DecisionReason::InRange;
        }
    }
    return result; // Suggestions only: never a volume or executable pump command.
}
inline const char *reasonName(DecisionReason reason) {
    switch (reason) {
        case DecisionReason::InRange: return "in-range";
        case DecisionReason::ThresholdCrossed: return "threshold-crossed";
    case DecisionReason::LowPhAttention: return "low-pH-attention";
        case DecisionReason::InvalidSensor: return "invalid-sensor";
        case DecisionReason::UnitsUnconfirmed: return "EC-units-unconfirmed";
        default: return "invalid-policy";
    }
}
inline const char *phName(PhSuggestion suggestion) {
    return suggestion == PhSuggestion::Lower ? "lower-pH" : "none";
}
} // namespace hydro
