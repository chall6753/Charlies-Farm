#pragma once
#include "dosing_decisions.h"

namespace hydro {
// Host prototype. A returned plan describes simulated starts in the same tick.
// Array order is pH up, pH down, nutrient A, nutrient B. No I/O is performed.
enum class Correction { RaisePH, LowerPH, Nutrients };
struct DosePlan { unsigned ml[4] = {}; };
enum class DosePhase { Idle, Dispensing, Mixing, Review };
class DosingSimulation {
public:
    static constexpr uint32_t mixMs = 300000;
    DosePhase phase() const { return phase_; }

    // The caller chooses which recommendation to exercise; there is no implicit
    // priority between pH and nutrients or default cumulative allowance.
    DosePlan request(Correction correction, const WaterReadings &water, const DosingPolicy &policy,
                     uint32_t now, unsigned readyMask, unsigned remainingBudgetMl) {
        if (phase_ == DosePhase::Review || phase_ == DosePhase::Dispensing) return {};
        const auto preview = evaluateDosing(water, now, policy);
        const bool nutrients = correction == Correction::Nutrients;
        const bool recommended = nutrients ? preview.nutrients :
            (correction == Correction::RaisePH ? preview.ph == PhSuggestion::Raise : preview.ph == PhSuggestion::Lower);
        if (!recommended) return {};
        if (phase_ == DosePhase::Mixing) {
            const auto elapsed = now - finishedAt_;
            if (elapsed < mixMs) return {};
            // Validated samples must have been taken at or after mixing ended.
            const auto afterMix = [now, elapsed](const Reading &r) {
                return now - r.sampledAtMs <= elapsed - mixMs;
            };
            if (nutrients ? (!afterMix(water.ec) || !afterMix(water.temperature)) : !afterMix(water.ph)) return {};
        }
        const unsigned mask = nutrients ? 12u : correction == Correction::RaisePH ? 1u : 2u;
        if ((readyMask & mask) != mask || remainingBudgetMl < (nutrients ? 2u : 1u)) return {};
        pending_ = mask;
        phase_ = DosePhase::Dispensing;
        DosePlan plan;
        for (unsigned i = 0; i < 4; ++i) plan.ml[i] = (mask >> i) & 1u;
        return plan;
    }
    // Each bit confirms completed delivery and idle. Duplicate reports cannot
    // restart the timer. An uncertain result halts the entire simulated event.
    void report(unsigned finishedMask, bool uncertain, uint32_t now) {
        if (phase_ != DosePhase::Dispensing) return;
        if (uncertain) { phase_ = DosePhase::Review; return; }
        pending_ &= ~finishedMask;
        if (!pending_) { finishedAt_ = now; phase_ = DosePhase::Mixing; }
    }
private:
    DosePhase phase_ = DosePhase::Idle;
    unsigned pending_ = 0;
    uint32_t finishedAt_ = 0;
};
}
