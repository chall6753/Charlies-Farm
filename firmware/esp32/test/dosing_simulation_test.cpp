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
        return sim.request(Correction::Nutrients, samples(now), policy, now, 12, 2);
    };
    {
        DosingSimulation sim(journal);
        assert(!request(sim, 0).ml[2]); // Unconfigured limits block starts.
        journal.limitsMl = {1, 1, 2, 1}; // Example allowances only.
        assert(request(sim, 10).ml[3]);
        assert(journal.history.size() == 1 && journal.history[0].confirmedMask == 0);
        sim.report(4, false, 20); // A finished; B's delivery is unknown at reboot.
    }
    DosingSimulation recovered(journal);
    assert(recovered.phase() == DosePhase::Review);
    assert(std::string(recovered.status()).find("review required") != std::string::npos);
    assert(journal.history[0].confirmedMask == 4);
    assert(journal.reservedMl(2) == 1 && journal.reservedMl(3) == 1);
    assert(!request(recovered, 100).ml[2]);
    recovered.acknowledgeReview(200);
    assert(!request(recovered, 300200).ml[2]); // B exhausted; no partial A reservation.
    assert(journal.history.size() == 1);
    {
        DosingSimulation mixing(journal, 0);
        assert(mixing.phase() == DosePhase::Mixing);
        const auto ph = [&](uint32_t stamp, uint32_t now) {
            return mixing.request(Correction::RaisePH, samples(stamp), policy, now, 1, 1);
        };
        assert(!ph(299999, 299999).ml[0]);
        assert(!ph(299999, 300000).ml[0]);
        assert(ph(300000, 300000).ml[0]);
        mixing.report(1, false, 300010);
    }
    DosingSimulation afterCompletedDose(journal, 0);
    assert(afterCompletedDose.phase() == DosePhase::Mixing);
    // Give both nutrient pumps spare example allowance so only timing and
    // sample freshness can block this post-reboot request.
    journal.limitsMl[3] = 2;
    assert(!request(afterCompletedDose, 299999).ml[2]);
    assert(!afterCompletedDose.request(Correction::Nutrients, samples(299999),
                                       policy, 300000, 12, 2).ml[2]);
    assert(journal.history.size() == 2 && journal.reservedMl(0) == 1);
    assert(request(afterCompletedDose, 300000).ml[2]);
}

int main() {
    static_assert(!dosingEnabled, "Simulation only");
    DosingPolicy policy;
    policy.ecUnitsConfirmed = true;
    for (uint32_t start : {0u, UINT32_MAX-1000u}) {
        DoseJournal journal;
        journal.limitsMl = {1,1,1,1};
        DosingSimulation sim(journal);
        auto nutrients = [&](unsigned ready, unsigned budget) {
            return sim.request(Correction::Nutrients,samples(start),policy,start,ready,budget);
        };
        nutrients(4,2); nutrients(8,2); nutrients(12,1);
        assert(sim.phase() == DosePhase::Idle);
        auto pair = nutrients(12,2);
        assert(!pair.ml[0] && !pair.ml[1] && pair.ml[2]==1 && pair.ml[3]==1);
        sim.report(4,false,start+10);
        assert(sim.phase()==DosePhase::Dispensing);
        sim.report(8,false,start+90);
        const auto end = start+90+DosingSimulation::mixMs;
        auto ph = [&](uint32_t sample, uint32_t now) {
            return sim.request(Correction::RaisePH,samples(sample),policy,now,15,1);
        };
        assert(!ph(end-1,end-1).ml[0]);
        assert(!ph(end-1,end).ml[0]);
        auto single = ph(end,end);
        assert(single.ml[0]==1 && !single.ml[1] && !single.ml[2] && !single.ml[3]);
    }
    restartAndBudget(policy);
    DoseJournal journal;
    journal.limitsMl = {1,1,1,1};
    DosingSimulation fault(journal);
    fault.request(Correction::Nutrients,samples(0),policy,0,12,2);
    fault.report(4,false,1);
    fault.report(0,true,2);
    fault.report(8,false,3);
    assert(fault.phase()==DosePhase::Review);
    assert(!fault.request(Correction::Nutrients,samples(400000),policy,400000,12,2).ml[2]);
    std::cout << "Paired 1 mL nutrient starts, shared mixing deadline, fresh samples and partial failure, restart recovery and cumulative limits PASS\n";
}
