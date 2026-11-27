/**
 * @file dosing_decisions_test.cpp
 * @brief Host-only regression checks for dosing decisions.
 *
 * Run on the development computer; no board or serial port is opened.
 * Assertions encode expected behavior using simulated readings, time or GPIO.
 * They do not validate physical wiring, sensor calibration or actual relay state.
 */
#include "dosing_decisions.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <vector>
#include <string>

using namespace hydro;
Reading ready(float value, uint32_t at = 1000) { return Reading(value, ReadStatus::Ready, at); }
WaterReadings readings(float ph = 5.9f, float ec = 1200, float temperature = 22) {
    WaterReadings result;
    result.ph = ready(ph); result.ec = ready(ec); result.temperature = ready(temperature);
    return result;
}
Reading decode(const std::string &text, uint8_t status = 1) {
    std::vector<uint8_t> bytes{status};
    bytes.insert(bytes.end(), text.begin(), text.end()); bytes.push_back(0);
    return decodeEzoResponse(bytes.data(), bytes.size(), 1000);
}
void show(const char *name, const DosingPreview &p) {
    std::cout << name << ": pH=" << phName(p.ph) << " (" << reasonName(p.phReason)
              << "), nutrients=" << (p.nutrients ? "A+B suggested" : "none")
              << " (" << reasonName(p.nutrientReason) << "); DOSING DISABLED\n";
}
int main() {
    static_assert(!dosingEnabled, "Simulations must never enable real dosing");
    DosingPolicy policy;
    auto r = readings();
    auto p = evaluateDosing(r, 1000, policy);
    assert(p.ph == PhSuggestion::None && !p.nutrients);
    assert(p.nutrientReason == DecisionReason::UnitsUnconfirmed);
    show("Default policy / unknown EC units", p);
    policy.ecUnitsConfirmed = true; // simulated units only, not a hardware setting
    struct Scenario { float ph; float ec; PhSuggestion suggestion; bool nutrients; };
    const Scenario scenarios[] = {
        {5.5f, 1199, PhSuggestion::None, true},
        {5.5001f, 1200, PhSuggestion::None, false},
        {6.2999f, 1201, PhSuggestion::None, false},
        {6.3f, 1199, PhSuggestion::Lower, true},
        {0, 0, PhSuggestion::None, true}, // Actual valid zero still calls for attention.
        {14, 1000000000, PhSuggestion::Lower, false}
    };
    for (const auto &s : scenarios) {
        p = evaluateDosing(readings(s.ph, s.ec), 1000, policy);
        assert(p.ph == s.suggestion && p.nutrients == s.nutrients);
        assert(p.phPumpAddress == (s.suggestion == PhSuggestion::Lower ? 0x01 : 0));
        if (s.ph <= policy.phLow) assert(p.phReason == DecisionReason::LowPhAttention);
    }
    show("Low pH / low EC", evaluateDosing(readings(5.4f, 1100), 1000, policy));
    show("High pH / target EC", evaluateDosing(readings(6.5f, 1200), 1000, policy));
    // Each sensor's invalid latest reading suppresses only the dependent branch.
    const Reading invalid[] = {Reading{}, Reading(5.4f, ReadStatus::ReadError, 1000),
        Reading(5.4f, ReadStatus::Malformed, 1000), ready(NAN), ready(INFINITY),
        ready(-INFINITY), ready(-1001), ready(1000000001.0f * 2),
        Reading(5.4f, ReadStatus::Ready, 0), ready(5.4f, 20000)};
    for (const auto &bad : invalid) {
        r = readings(5.4f, 1100);
        r.ph = bad;
        p = evaluateDosing(r, 10001, policy);
        assert(p.ph == PhSuggestion::None && p.phReason == DecisionReason::InvalidSensor);
        assert(p.nutrients);
        r = readings(5.4f, 1100); r.ec = bad;
        p = evaluateDosing(r, 10001, policy);
        assert(!p.nutrients && p.ph == PhSuggestion::None && p.phReason == DecisionReason::LowPhAttention);
        r = readings(5.4f, 1100); r.temperature = bad;
        p = evaluateDosing(r, 10001, policy);
        assert(!p.nutrients && p.ph == PhSuggestion::None && p.phReason == DecisionReason::LowPhAttention);
    }
    // Age exactly at the limit is valid; one millisecond beyond is stale.
    r = readings(5.4f, 1100);
    p = evaluateDosing(r, 11000, policy);
    assert(p.ph == PhSuggestion::None && p.phReason == DecisionReason::LowPhAttention && p.nutrients);
    p = evaluateDosing(r, 11001, policy);
    assert(p.ph == PhSuggestion::None && !p.nutrients);
    show("Stale cycle", p);
    p = evaluateDosing(readings(6.5f), 11001, policy);
    assert(p.ph == PhSuggestion::None && p.phPumpAddress == 0 && p.phReason == DecisionReason::InvalidSensor);
    const Range phRange{0, 14};
    assert(validate(ready(0), phRange, 1000, 10000) == Quality::Valid);
    assert(validate(ready(14), phRange, 1000, 10000) == Quality::Valid);
    assert(validate(ready(-0.01f), phRange, 1000, 10000) == Quality::OutOfRange);
    assert(validate(ready(14.01f), phRange, 1000, 10000) == Quality::OutOfRange);
    assert(validate(ready(NAN), phRange, 1000, 10000) == Quality::NonFinite);
    assert(validate(ready(5.4f, 1001), phRange, 1000, 10000) == Quality::Stale);
    assert(validate(ready(5.4f, UINT32_MAX-10), phRange, 9, 20) == Quality::Valid);
    assert(validate(ready(5.4f, UINT32_MAX-10), phRange, 10, 20) == Quality::Stale);
    assert(validate(ready(5.4f), {NAN,14}, 1000, 10000) == Quality::InvalidPolicy);
    assert(validate(ready(5.4f), phRange, 1000, 0) == Quality::InvalidPolicy);
    assert(validate(ready(5.4f), phRange, 1000, 0x80000000UL) == Quality::InvalidPolicy);
    // The next failed attempt must never reuse a previous recommendation.
    r = readings(5.4f, 1100); p = evaluateDosing(r, 1000, policy); assert(p.nutrients);
    r.ec = Reading(1100, ReadStatus::ReadError, 1000);
    r.ph = Reading(5.4f, ReadStatus::ReadError, 1000);
    p = evaluateDosing(r, 1000, policy); assert(!p.nutrients && p.ph == PhSuggestion::None);
    show("Failed read after successful cycle", p);
    // Invalid policy is never silently clamped or applied.
    for (int variation = 0; variation < 9; ++variation) {
        DosingPolicy bad = policy;
        switch (variation) {
            case 0: bad.phLow = bad.phHigh; break;
            case 1: bad.phLow = NAN; break;
            case 2: bad.ecLow = INFINITY; break;
            case 3: bad.ecLow = -1; break;
            case 4: bad.phRange = {14,0}; break;
            case 5: bad.maxAgeMs = 0; break;
            case 6: bad.maxAgeMs = 0x80000000UL; break;
            case 7: bad.phHigh = 15; break;
            case 8: bad.temperatureRange.maximum = NAN; break;
        }
        p = evaluateDosing(readings(5.4f,1100), 1000, bad);
        assert(!p.nutrients && p.ph == PhSuggestion::None);
        assert(p.phReason == DecisionReason::InvalidPolicy && p.nutrientReason == DecisionReason::InvalidPolicy);
    }
    for (uint8_t status : {0,2,42,254,255}) assert(decode("5.4", status).status == ReadStatus::ReadError);
    for (const char *text : {"", "nan", "inf", "-inf", "1e999", "1e-999", "1200,600",
        "6.1junk", " 6.1", "6.1 ", "0x1p2", "--5", "+", ".", "1e"}) {
        const auto bad = decode(text);
        assert(bad.status == ReadStatus::Malformed && std::isnan(bad.value));
    }
    assert(decode("0").value == 0 && decode("0").status == ReadStatus::Ready);
    assert(decode("-10.25").value == -10.25f);
    assert(decode("1.2e3").value == 1200);
    const uint8_t truncated[] = {1,'5','.','4'};
    assert(decodeEzoResponse(truncated, sizeof(truncated), 0).status == ReadStatus::Malformed);
    assert(decodeEzoResponse(nullptr, 0, 0).status == ReadStatus::ReadError);
    uint8_t oversized[33] = {1, '1', 0};
    assert(decodeEzoResponse(oversized, sizeof(oversized), 0).status == ReadStatus::Malformed);
    // Air validation uses the same pure function, independently of water decisions.
    assert(validate(ready(101), {0,100}, 1000,10000) == Quality::OutOfRange);
    assert(validate(ready(998), {-40,125}, 1000,10000) == Quality::OutOfRange);
    std::cout << "Sensor validation and dosing preview checks passed; no actuation interface exists.\n";
}
