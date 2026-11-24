#include "dosing_simulation.h"
#include <cassert>
#include <iostream>
using namespace hydro;

WaterReadings samples(uint32_t t) {
    return {{5, ReadStatus::Ready,t},{900, ReadStatus::Ready,t},{21, ReadStatus::Ready,t}};
}
int main() {
    static_assert(!dosingEnabled, "Simulation only");
    DosingPolicy policy;
    policy.ecUnitsConfirmed = true;
    for (uint32_t start : {0u, UINT32_MAX-1000u}) {
        DosingSimulation sim;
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
    DosingSimulation fault;
    fault.request(Correction::Nutrients,samples(0),policy,0,12,2);
    fault.report(4,false,1);
    fault.report(0,true,2);
    fault.report(8,false,3);
    assert(fault.phase()==DosePhase::Review);
    assert(!fault.request(Correction::Nutrients,samples(400000),policy,400000,12,2).ml[2]);
    std::cout << "Paired 1 mL nutrient starts, shared mixing deadline, fresh samples and partial failure PASS\n";
}
