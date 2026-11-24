#pragma once
#include "dosing_decisions.h"
#include <array>
#include <vector>

namespace hydro {
// Host prototype. A returned plan describes simulated starts in the same tick.
// Array order is pH up, pH down, nutrient A, nutrient B. No I/O is performed.
enum class Correction { RaisePH, LowerPH, Nutrients };
struct DosePlan { unsigned ml[4] = {}; };
enum class DosePhase { Idle, Dispensing, Mixing, Review };
// Host-only journal. Tests keep this object across simulated controller boots.
// Each event reserves the entire plan before either pump receives a start.
// Confirmations record commanded completion, not measured delivered volume.
struct DoseEvent {
    DosePlan reserved;
    unsigned confirmedMask = 0;
    bool reviewRequired = false;
    bool reviewed = false;
};
struct DoseJournal {
    std::vector<DoseEvent> history;
    std::array<unsigned, 4> limitsMl{}; // Zero means no allowance. Real values are unset.
    unsigned reservedMl(unsigned pump) const {
        unsigned total = 0;
        for (const auto &event : history) total += event.reserved.ml[pump];
        return total;
    }
};
class DosingSimulation {
public:
    static constexpr uint32_t mixMs = 300000;
    // No trusted wall clock across a restart: wait a full mixing interval
    // from this boot. Callers discard old readings and acquire on the new clock.
    explicit DosingSimulation(DoseJournal &journal, uint32_t bootMs = 0)
        : journal_(journal), finishedAt_(bootMs) {
        if (journal_.history.empty()) return;
        auto &last = journal_.history.back();
        for (unsigned i = 0; i < 4; ++i)
            if (last.reserved.ml[i] && !(last.confirmedMask & (1u << i)) && !last.reviewed)
                last.reviewRequired = true;
        phase_ = last.reviewRequired && !last.reviewed ? DosePhase::Review : DosePhase::Mixing;
    }
    const char *status() const {
        switch (phase_) {
        case DosePhase::Review: return "Delivery uncertain - review required";
        case DosePhase::Mixing: return "Waiting for mixing and fresh readings";
        case DosePhase::Dispensing: return "Simulated delivery in progress";
        default: return "Idle";
        }
    }
    // Explicit operator review releases the lockout. It neither refunds an
    // uncertain volume nor confirms it, and always starts a new mixing wait.
    void acknowledgeReview(uint32_t now) {
        if (phase_ != DosePhase::Review) return;
        journal_.history.back().reviewed = true;
        pending_ = 0;
        finishedAt_ = now;
        phase_ = DosePhase::Mixing;
    }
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
        DosePlan plan;
        for (unsigned i = 0; i < 4; ++i) {
            plan.ml[i] = (mask >> i) & 1u;
            if (plan.ml[i] && journal_.reservedMl(i) >= journal_.limitsMl[i]) return {};
        }
        journal_.history.push_back(DoseEvent{plan});
        pending_ = mask;
        phase_ = DosePhase::Dispensing;
        return plan;
    }
    // Each bit confirms completed delivery and idle. Duplicate reports cannot
    // restart the timer. An uncertain result halts the entire simulated event.
    void report(unsigned finishedMask, bool uncertain, uint32_t now) {
        if (phase_ != DosePhase::Dispensing) return;
        auto &last = journal_.history.back();
        last.confirmedMask |= finishedMask & pending_;
        if (uncertain) {
            last.reviewRequired = true;
            phase_ = DosePhase::Review;
            return;
        }
        pending_ &= ~finishedMask;
        if (!pending_) { finishedAt_ = now; phase_ = DosePhase::Mixing; }
    }
private:
    DoseJournal &journal_;
    DosePhase phase_ = DosePhase::Idle;
    unsigned pending_ = 0;
    uint32_t finishedAt_ = 0;
};
}
