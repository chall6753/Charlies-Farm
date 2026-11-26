#include "dosing_simulation.h"
#include <cassert>
#include <iostream>
#include <string>
using namespace hydro;

WaterReadings samples(uint32_t t) {
    return {{5, ReadStatus::Ready,t},{900, ReadStatus::Ready,t},{21, ReadStatus::Ready,t}};
}
void restartAndBudget(const DosingPolicy &policy) {
    DoseJournal journal;
    const auto request = [&](DosingSimulation &sim, uint32_t now) {
        return sim.requestNutrients(samples(now), policy, now, nutrientPairMask, 2);
    };
    {
        DosingSimulation sim(journal);
        assert(!request(sim, 0).ml[nutrientA]); // Unconfigured limits block starts.
        journal.limitsMl = {2, 1, 0}; // Example allowances only.
        assert(request(sim, 10).ml[nutrientB]);
        assert(journal.history.size() == 1 && journal.history[0].confirmedMask == 0);
        sim.report(dosePumpBit(nutrientA), false, 20); // B's delivery is unknown at reboot.
    }
    DosingSimulation recovered(journal);
    assert(recovered.phase() == DosePhase::Review);
    assert(std::string(recovered.status()).find("review required") != std::string::npos);
    assert(journal.history[0].confirmedMask == dosePumpBit(nutrientA));
    assert(journal.reservedMl(nutrientA) == 1 && journal.reservedMl(nutrientB) == 1);
    assert(!request(recovered, 100).ml[nutrientA]);
    recovered.acknowledgeReview(200);
    assert(!request(recovered, 300200).ml[nutrientA]); // B exhausted; no partial A reservation.
    assert(journal.history.size() == 1);
    DosingSimulation afterReviewedDose(journal, 0);
    assert(afterReviewedDose.phase() == DosePhase::Mixing);
    // Give both nutrient pumps spare example allowance so only timing and
    // sample freshness can block this post-reboot request.
    journal.limitsMl[nutrientB] = 2;
    assert(!request(afterReviewedDose, 299999).ml[nutrientA]);
    assert(!afterReviewedDose.requestNutrients(samples(299999), policy, 300000,
                                               nutrientPairMask, 2).ml[nutrientA]);
    assert(journal.history.size() == 1 && journal.reservedMl(unassignedPH) == 0);
    assert(request(afterReviewedDose, 300000).ml[nutrientA]);
}

int main() {
    static_assert(!dosingEnabled, "Simulation only");
    DosingPolicy policy;
    policy.ecUnitsConfirmed = true;
    for (uint32_t start : {0u, UINT32_MAX-1000u}) {
        DoseJournal journal;
        journal.limitsMl = {2, 2, 0};
        DosingSimulation sim(journal);
        auto nutrients = [&](unsigned ready, unsigned budget) {
            return sim.requestNutrients(samples(start), policy, start, ready, budget);
        };
        nutrients(dosePumpBit(nutrientA), 2);
        nutrients(dosePumpBit(nutrientB), 2);
        nutrients(nutrientPairMask, 1);
        assert(sim.phase() == DosePhase::Idle);
        auto pair = nutrients(nutrientPairMask, 2);
        assert(pair.ml[nutrientA] == 1 && pair.ml[nutrientB] == 1 && !pair.ml[unassignedPH]);
        sim.report(dosePumpBit(nutrientA), false, start+10);
        assert(sim.phase()==DosePhase::Dispensing);
        sim.report(dosePumpBit(nutrientB), false, start+90);
        const auto end = start+90+DosingSimulation::mixMs;
        auto nextPair = [&](uint32_t sample, uint32_t now) {
            return sim.requestNutrients(samples(sample), policy, now, nutrientPairMask, 2);
        };
        assert(!nextPair(end-1, end-1).ml[nutrientA]);
        assert(!nextPair(end-1, end).ml[nutrientA]);
        assert(nextPair(end, end).ml[nutrientA] == 1);
    }
    restartAndBudget(policy);
    DoseJournal journal;
    journal.limitsMl = {1, 1, 0};
    DosingSimulation fault(journal);
    fault.requestNutrients(samples(0), policy, 0, nutrientPairMask, 2);
    fault.report(dosePumpBit(nutrientA), false, 1);
    fault.report(0,true,2);
    fault.report(dosePumpBit(nutrientB), false, 3);
    assert(fault.phase()==DosePhase::Review);
    assert(!fault.requestNutrients(samples(400000), policy, 400000, nutrientPairMask, 2).ml[nutrientA]);
    std::cout << "Paired 1 mL nutrient starts, shared mixing deadline, fresh samples and partial failure, restart recovery and cumulative limits PASS\n";
}
