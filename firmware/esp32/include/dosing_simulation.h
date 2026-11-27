#pragma once
#include "dosing_decisions.h"
#include <array>
#include <vector>

namespace hydro {
// Pump 3 is pH Down. This executor only reserves and dispatches nutrient pairs.
constexpr unsigned nutrientA = 0, nutrientB = 1, phDownPump = 2;
constexpr std::array<uint8_t, 3> dosePumpAddresses{0x04, 0x03, phDownPumpAddress};
constexpr unsigned dosePumpBit(unsigned pump) { return 1u << pump; }
constexpr unsigned nutrientPairMask = dosePumpBit(nutrientA) | dosePumpBit(nutrientB);
struct DosePlan { std::array<unsigned, dosePumpAddresses.size()> ml{}; };
enum class DosePhase { Idle, Dispensing, Mixing, Review, StorageFault };
// Runtime journal, restored from a snapshot before constructing the executor.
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
    std::array<unsigned, dosePumpAddresses.size()> limitsMl{}; // Zero blocks dosing.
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
        for (unsigned i = 0; i < last.reserved.ml.size(); ++i)
            if (last.reserved.ml[i] && !(last.confirmedMask & dosePumpBit(i)) && !last.reviewed)
                last.reviewRequired = true;
        phase_ = last.reviewRequired && !last.reviewed ? DosePhase::Review : DosePhase::Mixing;
    }
    const char *status() const {
        switch (phase_) {
        case DosePhase::StorageFault: return "Dose journal unavailable";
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
    unsigned pendingMask() const { return pending_; }

    // The simulation accepts nutrient pairs only. A pH preview stays advisory.
    DosePlan requestNutrients(const WaterReadings &water, const DosingPolicy &policy,
                              uint32_t now, unsigned readyMask, unsigned remainingBudgetMl) {
        if (phase_ == DosePhase::Review || phase_ == DosePhase::Dispensing) return {};
        if (!evaluateDosing(water, now, policy).nutrients) return {};
        if (phase_ == DosePhase::Mixing) {
            const auto elapsed = now - finishedAt_;
            if (elapsed < mixMs) return {};
            // Validated samples must have been taken at or after mixing ended.
            const auto afterMix = [now, elapsed](const Reading &r) {
                return now - r.sampledAtMs <= elapsed - mixMs;
            };
            if (!afterMix(water.ec) || !afterMix(water.temperature)) return {};
        }
        if ((readyMask & nutrientPairMask) != nutrientPairMask || remainingBudgetMl < 2) return {};
        DosePlan plan;
        for (unsigned pump : {nutrientA, nutrientB}) {
            if (journal_.reservedMl(pump) >= journal_.limitsMl[pump]) return {};
            plan.ml[pump] = 1;
        }
        DoseEvent entry{};
        entry.reserved = plan;
        journal_.history.push_back(entry);
        pending_ = nutrientPairMask;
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
            pending_ = 0;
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
