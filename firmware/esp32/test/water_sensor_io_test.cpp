/**
 * @file water_sensor_io_test.cpp
 * @brief Host-only regression checks for water sensor io.
 *
 * Run on the development computer; no board or serial port is opened.
 * Assertions encode expected behavior using simulated readings, time or GPIO.
 * They do not validate physical wiring, sensor calibration or actual relay state.
 */
#include "water_sensor_io.h"
#include <cassert>
#include <iostream>
#include <string>
FakeWire Wire;
int main() {
    using namespace water_io;
    for (uint8_t a : {phAddress, ecAddress, temperatureAddress}) {
        assert(requestReading(a));
        assert(Wire.sent.back().address == a && Wire.sent.back().bytes == std::vector<uint8_t>{'r'});
    }
    assert(requestCompensatedEc(22.5f));
    assert(Wire.sent.back().address == 60);
    assert(std::string(Wire.sent.back().bytes.begin(),Wire.sent.back().bytes.end()) == "rt,22.500");
    const auto before = Wire.sent.size();
    // No address other than the three sensors can receive command payloads.
    for (unsigned a = 0; a < 256; ++a) {
        if (sensorAddress(static_cast<uint8_t>(a))) continue;
        assert(!requestReading(static_cast<uint8_t>(a)));
        assert(receiveReading(static_cast<uint8_t>(a),true,0).status == hydro::ReadStatus::ReadError);
    }
    assert(Wire.sent.size() == before && Wire.requested.empty());
    assert(!requestCompensatedEc(NAN) && !requestCompensatedEc(INFINITY));
    assert(!requestCompensatedEc(-201) && !requestCompensatedEc(851));
    assert(Wire.sent.size() == before);
    Wire.reply = {1,'5','.','4',0};
    auto r = receiveReading(phAddress,true,100);
    assert(r.status == hydro::ReadStatus::Ready && r.value == 5.4f && r.sampledAtMs == 100);
    Wire.reply = {254,0};
    r = receiveReading(phAddress,true,200);
    assert(r.status == hydro::ReadStatus::ReadError && std::isnan(r.value));
    Wire.reply = {1,'0'}; // missing terminator must not become successful zero
    assert(receiveReading(phAddress,true,300).status == hydro::ReadStatus::Malformed);
    Wire.reply = {};
    assert(receiveReading(phAddress,true,400).status == hydro::ReadStatus::ReadError);
    const auto requests = Wire.requested.size();
    Wire.error = 2;
    const bool requested = requestReading(phAddress);
    assert(!requested);
    Wire.reply = {1,'5','.','4',0}; // stale bytes must not be consumed after failed request
    assert(receiveReading(phAddress,requested,500).status == hydro::ReadStatus::ReadError);
    assert(Wire.requested.size() == requests);
    EcRecovery recovery;
    uint8_t err = 0;
    auto bad = hydro::Reading{};
    Wire.error = 0;
    assert(!recovery.observe(bad,true,0,err));
    assert(!recovery.observe(bad,true,5000,err));
    assert(!recovery.observe(bad,false,10000,err));
    assert(!recovery.observe(bad,true,15000,err));
    assert(!recovery.observe(bad,true,20000,err));
    assert(recovery.observe(bad,true,25000,err) && err == 0);
    assert(Wire.sent.back().address == ecAddress);
    assert(std::string(Wire.sent.back().bytes.begin(),Wire.sent.back().bytes.end()) == "Sleep");
    assert(!recovery.observe(bad,true,30000,err));
    for (unsigned i = 0; i < 5; ++i) {
        auto good = hydro::Reading(1300,hydro::ReadStatus::Ready,35000+i*5000);
        assert(!recovery.observe(good,true,good.sampledAtMs,err));
        assert((good.status == hydro::ReadStatus::Ready) == (i == 4));
    }
    EcRecovery power;
    for (unsigned i=0; i<8; ++i) {
        assert(!power.needsPowerCycle(true,0,1,true,1000*i)); // responding, even if flat
        assert(!power.needsPowerCycle(false,2,-1,true,1000*i)); // no temperature
        assert(!power.needsPowerCycle(true,0,254,true,1000*i)); // conversion pending
    }
    assert(!power.needsPowerCycle(true,2,-1,true,10000));
    assert(!power.needsPowerCycle(true,2,-1,true,15000));
    assert(!power.needsPowerCycle(true,2,-1,false,20000)); // pump busy
    assert(power.needsPowerCycle(true,2,-1,true,25000));
    power.afterPowerCycle(33000);
    assert(!power.missingAfterReset(92999));
    assert(power.missingAfterReset(93000));
    for (unsigned i=0; i<18; ++i)
        assert(!power.needsPowerCycle(true,2,-1,true,38000+5000*i)); // persistent outage
    for (unsigned i=0; i<5; ++i) {
        const uint32_t at = 130000+5000*i;
        assert(!power.needsPowerCycle(true,0,1,true,at));
        hydro::Reading value(1300,hydro::ReadStatus::Ready,at);
        power.observe(value,true,at,err);
        assert((value.status == hydro::ReadStatus::Ready) == (i==4));
    }
    assert(!power.needsPowerCycle(true,0,-1,true,155000));
    assert(!power.missingAfterReset(155000));
    assert(!power.needsPowerCycle(true,0,-1,true,160000));
    assert(power.needsPowerCycle(true,0,-1,true,165000));
    int replyCode;
    Wire.reply = {254};
    receiveReading(ecAddress,true,90000,&replyCode);
    assert(replyCode == 254);
    receiveReading(ecAddress,false,95000,&replyCode);
    assert(replyCode == -1);
    std::cout << "Water sensor adapter checks passed: sensor-only addresses, payloads and failed reads.\n";
}
