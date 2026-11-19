/**
 * @file controller_schedule_test.cpp
 * @brief Deterministic timing acceptance checks, with no sleeps or hardware.
 *
 * Exercises production scheduling/decision functions with a simulated clock.
 * Network stalls mean withholding worker polls; this does not emulate FreeRTOS,
 * HTTPClient, I2C duration or electrical outputs. Firmware builds cover adapters.
 */
#include "controller_schedule.h"
#include "dosing_decisions.h"
#include <cassert>
#include <iostream>
#include <string>
using namespace hydro;

static void acquisitionBoundaries(uint32_t start) {
    AcquisitionSchedule schedule;
    assert(schedule.poll(start) == SensorAction::Begin);
    // Request traffic takes 100 ms: conversion time starts AFTER that traffic.
    schedule.complete(SensorAction::Begin, start + 100);
    assert(schedule.poll(start + 1099) == SensorAction::None);
    assert(schedule.poll(start + 1100) == SensorAction::ReadPhTemperature);
    schedule.complete(SensorAction::ReadPhTemperature, start + 1200);
    assert(schedule.poll(start + 2199) == SensorAction::None);
    assert(schedule.poll(start + 2200) == SensorAction::ReadEc);
    schedule.complete(SensorAction::ReadEc, start + 2250);
    assert(schedule.poll(start + 4999) == SensorAction::None);
    assert(schedule.poll(start + 5000) == SensorAction::Begin);
}

static void stalledCycles(uint32_t start) {
    for (bool afterPh : {false, true}) {
        AcquisitionSchedule schedule;
        assert(schedule.poll(start) == SensorAction::Begin);
        schedule.complete(SensorAction::Begin, start);
        if (afterPh) {
            assert(schedule.poll(start + 1000) == SensorAction::ReadPhTemperature);
            schedule.complete(SensorAction::ReadPhTemperature, start + 1000);
        }
        assert(schedule.poll(start + 7999) != SensorAction::Abort);
        assert(schedule.poll(start + 8000) == SensorAction::Abort);
        schedule.complete(SensorAction::Abort, start + 8000);
        // Recover with a new acquisition, never an overdue completion/read burst.
        assert(schedule.poll(start + 8000) == SensorAction::Begin);
        schedule.complete(SensorAction::Begin, start + 8000);
        assert(schedule.poll(start + 8000) == SensorAction::None);
        assert(schedule.poll(start + 9000) == SensorAction::ReadPhTemperature);
    }
}

static void remoteAndClock(uint32_t start) {
    const auto remote = decodeRemoteState("id:4status:0id:2status:0id:1status:1id:3status:1", start);
    assert(remote.valid && remote.pump && remote.fan);
    assert(remote.fresh(start + 59999) && !remote.fresh(start + 60000));
    assert(!RemoteState{}.fresh(start));
    // Preserve the legacy ID-3 interpretation; do not quietly adopt the web UI's ID 4.
    assert(!decodeRemoteState("id:1status:0id:2status:0id:3status:0id:4status:1", start).fan);
    for (const char *bad : {static_cast<const char *>(nullptr), "", "<html>server failure</html>",
             "id:1status:1id:1status:0id:3status:0id:4status:0",
             "id:1status:1id:2status:0id:3status:0id:5status:0",
             "id:1status:1id:2status:0id:3status:2id:4status:0",
             "id:1status:1id:2status:0id:3status:0",
             "id:1status:1id:2status:0id:3status:0id:4status:0x"})
        assert(!decodeRemoteState(bad, start).valid);
    std::string malformed = "id:1status:1id:2status:0id:3status:0id:4status:0";
    malformed[0] = 'X';
    assert(!decodeRemoteState(malformed.c_str(), start).valid);
    auto levels = relayLevels(remote, start, false, 12);
    assert(levels.pumpHigh && levels.fanHigh && !levels.scheduleHigh);
    for (uint8_t hour : {0, 6, 22, 23, 255}) assert(!relayLevels(remote, start, true, hour).scheduleHigh);
    for (uint8_t hour : {7, 12, 21}) assert(relayLevels(remote, start, true, hour).scheduleHigh);
    levels = relayLevels(remote, start + 60000, true, 12);
    assert(!levels.pumpHigh && !levels.fanHigh && levels.scheduleHigh);
    assert(telemetryFresh(start + 10000, start));
    assert(!telemetryFresh(start + 10001, start));
}

static void networkRecovery(uint32_t start) {
    NetworkSchedule schedule;
    auto action = schedule.poll(start, false, false);
    assert(!action.connect && !action.fetch && !action.invalidate);
    action = schedule.poll(start, false, true);
    assert(action.connect && !action.fetch);
    assert(!schedule.poll(start + 29999, false, true).connect);
    assert(schedule.poll(start + 30000, false, true).connect);
    assert(schedule.poll(start + 31000, true, true).fetch);
    assert(!schedule.poll(start + 60999, true, true).fetch);
    assert(schedule.poll(start + 61000, true, true).fetch);
    action = schedule.poll(start + 61001, false, true);
    assert(action.invalidate && action.connect);
    assert(!schedule.poll(start + 61002, false, true).invalidate);
    assert(schedule.poll(start + 61003, true, true).fetch); // immediate fetch after reconnect
    // A late worker does one fetch, not every missed 30-second request.
    assert(schedule.poll(start + 300000, true, true).fetch);
    assert(!schedule.poll(start + 300000, true, true).fetch);
}

static void independentCadences() {
    AcquisitionSchedule sensors;
    Periodic publication(300000), clock(1000);
    NetworkSchedule network;
    unsigned completed = 0, published = 0, clockTicks = 0;
    uint32_t lastCompleted = 0;
    // Eleven minutes of simulated controller polling. Worker is entirely stalled
    // for the first ten; sensor/clock schedules still service their own deadlines.
    for (uint32_t now = 0; now <= 660000; now += 10) {
        const auto action = sensors.poll(now);
        if (action != SensorAction::None) {
            assert(action != SensorAction::Abort);
            if (action == SensorAction::ReadEc) {
                if (completed) assert(now - lastCompleted == 5000);
                lastCompleted = now;
                ++completed;
                if (publication.due(now)) ++published;
                // Representative missing/recovered samples cannot actuate dosing.
                WaterReadings readings;
                if (completed % 2 == 0) {
                    readings.ph = Reading(5.0f, ReadStatus::Ready, now);
                    readings.ec = Reading(500, ReadStatus::Ready, now);
                    readings.temperature = Reading(22, ReadStatus::Ready, now);
                }
                const auto preview = evaluateDosing(readings, now, DosingPolicy{});
                assert(preview.ph == (completed % 2 == 0 ? PhSuggestion::Raise : PhSuggestion::None));
                assert(!preview.nutrients && !dosingEnabled);
            }
            sensors.complete(action, now);
        }
        if (clock.due(now)) {
            ++clockTicks;
            assert(!relayLevels(RemoteState{}, now, false, 12).scheduleHigh);
        }
        if (now >= 600000) network.poll(now, true, true);
    }
    assert(completed == 132 && published == 3 && clockTicks == 661);
    Periodic late(300000);
    assert(late.due(0) && late.due(900000));
    assert(!late.due(900000) && !late.due(1199999) && late.due(1200000));
}

int main() {
    static_assert(!dosingEnabled, "Simulations must not enable dosing");
    for (uint32_t start : {0U, 0xFFFFFF00U}) {
        acquisitionBoundaries(start);
        stalledCycles(start);
        remoteAndClock(start);
        networkRecovery(start);
        Periodic timer(300000);
        assert(timer.due(start));
        assert(!timer.due(start + 299999));
        assert(timer.due(start + 300000));
    }
    independentCadences();
    std::cout << "Schedule checks passed: conversion waits, timeout/recovery, rollover,\n"
                 "network retry/expiry, clock boundaries, 132 cycles / 3 publications\n"
                 "in 11 simulated minutes. DOSING DISABLED. No hardware accessed.\n";
}
