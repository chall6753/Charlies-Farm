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
    std::cout << "Water sensor adapter checks passed: sensor-only addresses, payloads and failed reads.\n";
}
