/**
 * @file controller_schedule_test.cpp
 * @brief Deterministic timing acceptance checks, with no sleeps or hardware.
 *
 * Exercises production scheduling/decision functions with a simulated clock.
 * No network worker is serviced here; this does not emulate FreeRTOS,
 * HTTPClient, I2C duration or electrical outputs. Firmware builds cover adapters.
 */
#include "controller_schedule.h"
#include "telemetry_report.h"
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

static void independentCadences() {
    AcquisitionSchedule sensors;
    Periodic clock(1000);
    unsigned completed = 0, published = 0, clockTicks = 0;
    uint32_t lastCompleted = 0;
    // Eleven minutes of simulated controller polling with no network services;
    // sensor/clock schedules still service their own deadlines.
    for (uint32_t now = 0; now <= 660000; now += 10) {
        const auto action = sensors.poll(now);
        if (action != SensorAction::None) {
            assert(action != SensorAction::Abort);
            if (action == SensorAction::ReadEc) {
                if (completed) assert(now - lastCompleted == 5000);
                lastCompleted = now;
                ++completed;
                // Representative missing/recovered samples cannot actuate dosing.
                WaterReadings readings;
                if (completed % 2 == 0) {
                    readings.ph = Reading(5.0f, ReadStatus::Ready, now);
                    readings.ec = Reading(500, ReadStatus::Ready, now);
                    readings.temperature = Reading(22, ReadStatus::Ready, now);
                }
                TelemetryJob job{};
                if (encodeTelemetry(job, readings, {}, {}, now)) ++published;
                const auto preview = evaluateDosing(readings, now, DosingPolicy{});
                assert(preview.ph == PhSuggestion::None && preview.phPumpAddress == 0);
                assert(preview.phReason == (completed % 2 == 0 ? DecisionReason::LowPhAttention : DecisionReason::InvalidSensor));
                assert(!preview.nutrients && !dosingEnabled);
            }
            sensors.complete(action, now);
        }
        if (clock.due(now)) {
            ++clockTicks;
        }
    }
    assert(completed == 132 && published == completed && clockTicks == 661);
    Periodic late(300000);
    assert(late.due(0) && late.due(900000));
    assert(!late.due(900000) && !late.due(1199999) && late.due(1200000));
}

int main() {
    static_assert(!dosingEnabled, "Simulations must not enable dosing");
    for (uint32_t start : {0U, 0xFFFFFF00U}) {
        acquisitionBoundaries(start);
        stalledCycles(start);
        assert(telemetryFresh(start + 10000, start));
        assert(!telemetryFresh(start + 10001, start));
        Periodic timer(300000);
        assert(timer.due(start));
        assert(!timer.due(start + 299999));
        assert(timer.due(start + 300000));
    }
    independentCadences();
    std::cout << "Schedule checks passed: conversion waits, timeout/recovery, rollover,\n"
                 "telemetry expiry, independent cadences, 132 cycles / 132 telemetry reports\n"
                 "in 11 simulated minutes. DOSING DISABLED. No hardware accessed.\n";
}
