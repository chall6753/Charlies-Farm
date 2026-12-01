/**
 * @file relay_test_test.cpp
 * @brief Host-only regression checks for relay.
 *
 * Run on the development computer; no board or serial port is opened.
 * Assertions encode expected behavior using simulated readings, time or GPIO.
 * They do not validate physical wiring, sensor calibration or actual relay state.
 */
#include <Arduino.h>
#include <cassert>
#include <iostream>
#include <limits>
std::vector<PinEvent> events;
uint32_t clockMs = 0;
uint8_t modes[20] = {}, levels[20] = {};
FakeSerial Serial;
#include "../src/relay_test.cpp"

// Independent acceptance oracle: final user-confirmed outlet wiring.
const uint8_t expectedPins[] = {11, 8, 10, 9};
const uint8_t expectedOn[] = {LOW, HIGH, LOW, LOW};

void clearOutput() { Serial.output.str(""); Serial.output.clear(); }
void feed(const std::string &s) {
    for (char c : s) Serial.input.push_back(c);
    while (Serial.available()) loop();
}
void expectOnly(uint8_t outlet) {
    for (uint8_t i = 0; i < 4; ++i) {
        const bool on = outlet == i + 1;
        assert(levels[expectedPins[i]] == (on ? expectedOn[i] : !expectedOn[i]));
        assert(commandedOn[i] == on);
        assert(modes[expectedPins[i]] == OUTPUT);
    }
}
void fresh() {
    clockMs = 0;
    Serial.input.clear();
    clearOutput();
    events.clear();
    setup();
    expectOnly(0);
    assert(!armed && activeOutlet == 0 && Serial.baud == 115200);
    assert(Serial.output.str().find("UNO OUTLET CONTROL v2") != std::string::npos);
    // Check every OFF latch is preloaded before any driver is enabled.
    for (unsigned i = 0; i < 4; ++i) {
        assert(events[i].operation == 'W');
        assert(events[i].pin == expectedPins[i]);
        assert(events[i].value != expectedOn[i]);
        assert(events[i + 4].operation == 'M' && events[i + 4].value == OUTPUT);
    }
    for (uint8_t p = 4; p <= 7; ++p) assert(modes[p] == INPUT);
    clearOutput();
}
void start(const std::string &verb, unsigned outlet) {
    feed("ARM\r\n" + verb + " " + std::to_string(outlet) + "\r\n");
    expectOnly(outlet);
    assert(!armed && activeOutlet == outlet);
}
int main() {
    fresh();
    feed("ON 1\nTEST 2\n"); expectOnly(0);
    assert(Serial.output.str().find("ARM first") != std::string::npos);
    const auto count = events.size();
    clearOutput(); feed("STATUS\n");
    assert(events.size() == count); // status must not actuate anything
    const std::string statusText = Serial.output.str();
    assert(statusText.find("no physical outlet feedback") != std::string::npos);
    for (unsigned i = 0; i < 4; ++i) {
        const std::string line = "Outlet " + std::to_string(i+1) + " D" +
            std::to_string(expectedPins[i]) + " commanded " +
            (expectedOn[i] == LOW ? "HIGH" : "LOW") + " / intended OFF";
        assert(statusText.find(line) != std::string::npos);
    }
    for (unsigned n = 1; n <= 4; ++n) {
        for (const std::string verb : {"TEST", "ON"}) {
            fresh(); start(verb, n);
            const uint32_t deadline = verb == "TEST" ? 3000 : 30000;
            clockMs = 1000;
            // Status, repeated ON, ARM and another TEST must not extend or queue a run.
            clearOutput(); feed("STATUS\nARM\nON 1\nTEST 4\n");
            expectOnly(n);
            assert(Serial.output.str().find("intended ON") != std::string::npos);
            clockMs = deadline - 1; loop(); expectOnly(n);
            clockMs = deadline; loop(); expectOnly(0);
            assert(activeOutlet == 0 && !armed);
            clockMs += 5000; feed("ON 2\n"); expectOnly(0);
        }
        fresh(); start("ON", n);
        feed("OFF " + std::to_string(n) + "\n"); expectOnly(0);
        assert(activeOutlet == 0 && !armed);
        // OFF another outlet must not kill or extend the active outlet's deadline.
        fresh(); start("ON", n);
        clockMs = 29999;
        feed("OFF " + std::to_string(n % 4 + 1) + "\n"); expectOnly(n);
        clockMs = 30000; loop(); expectOnly(0);
        for (const std::string cancel : {"STOP", "ALL OFF"}) {
            fresh(); start("TEST", n); feed(cancel + "\n");
            expectOnly(0); assert(!armed && activeOutlet == 0);
        }
        fresh(); start("ON", n); events.clear(); setup();
        expectOnly(0); assert(!armed && activeOutlet == 0); // no restored ON state
    }
    fresh(); feed("ARM\n"); clockMs = 29999; loop(); assert(armed);
    clockMs = 30000; feed("ON 2\n"); expectOnly(0); assert(!armed);
    for (const std::string cancel : {"STOP", "ALL OFF", "OFF 3"}) {
        fresh(); feed("ARM\n" + cancel + "\nON 1\n"); expectOnly(0); assert(!armed);
    }
    for (const std::string bad : {"TEST 8", "ON 0", "ON 5", "ON 11", "OFF 9", "TEST -1",
          "ON 1x", "ON  1", "ON 1 ", "ON", "TEST ", "ARM ACTIVE_LOW", "ARM ACTIVE_HIGH",
          "on 1", "ALL ON", "ALL OFF extra"}) {
        fresh(); start("ON", 2); feed(bad + "\n"); expectOnly(0);
        assert(!armed && activeOutlet == 0);
    }
    // Overflow/non-printable input stops immediately, before a newline; discard its suffix.
    for (const std::string &corrupt : {std::string(80, 'x'), std::string(1, '\0'), std::string(1, '\xFF')}) {
        fresh(); start("ON", 1); feed(corrupt); expectOnly(0);
        feed("ARM\nON 4\n"); expectOnly(0);
        start("TEST", 3); expectOnly(3); // recovery only after a fresh complete ARM
    }
    fresh(); start("TEST", 4);
    feed("\r\n\n"); expectOnly(4); // blank lines neither cancel nor extend
    feed("OFF "); clockMs = 3000; loop(); expectOnly(0); // partial command cannot starve timer
    feed("4\n"); expectOnly(0);
    for (const std::string verb : {"ON", "TEST"}) {
        fresh(); clockMs = std::numeric_limits<uint32_t>::max() - 100;
        start(verb, 2);
        const uint32_t interval = verb == "ON" ? 30000 : 3000;
        clockMs += interval - 1; loop(); expectOnly(2);
        clockMs += 1; loop(); expectOnly(0);
    }
    fresh(); clockMs = std::numeric_limits<uint32_t>::max() - 100;
    feed("ARM\n"); clockMs += 30000; feed("TEST 1\n"); expectOnly(0); assert(!armed);
    std::cout << "Outlet control host checks passed: map, startup, commands, deadlines, malformed input, rollover\n";
}
