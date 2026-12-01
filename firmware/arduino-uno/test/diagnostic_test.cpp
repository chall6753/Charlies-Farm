/**
 * @file diagnostic_test.cpp
 * @brief Host-only regression checks for diagnostic.
 *
 * Run on the development computer; no board or serial port is opened.
 * Assertions encode expected behavior using simulated readings, time or GPIO.
 * They do not validate physical wiring, sensor calibration or actual relay state.
 */
#include <Arduino.h>
#include <cassert>
#include <iostream>
#include <limits>

uint32_t clockMs = 0;
uint8_t pinLevels[20] = {};
int pinModes[20];
unsigned reads = 0;
FakeSerial Serial;
#include "../src/diagnostic.cpp"

int main() {
    for (auto &mode : pinModes) mode = -1;
    pinLevels[5] = HIGH;
    setup();
    assert(Serial.baud == 9600);
    for (unsigned pin = 0; pin < 20; ++pin)
        assert(pinModes[pin] == (pin >= 4 && pin <= 11 ? INPUT : -1));
    assert(Serial.output.str().find("D5=HIGH changes=0") != std::string::npos);
    assert(reads == 4);
    pinLevels[4] = HIGH;
    clockMs = 19; loop(); assert(reads == 4);
    clockMs = 20; loop(); assert(changes[0] == 1 && reads == 8);
    clockMs = 40; loop(); assert(changes[0] == 1);
    pinLevels[4] = LOW;
    clockMs = 60; loop(); assert(changes[0] == 2);
    const auto previous = Serial.output.str();
    clockMs = 999; loop(); assert(Serial.output.str() == previous);
    clockMs = 1000; loop();
    assert(Serial.output.str().find("ms=1000 D4=LOW changes=2") != std::string::npos);
    for (unsigned i = 1; i < 4; ++i) assert(changes[i] == 0);
    // millis wraparound must not suppress the next sample or periodic report.
    clockMs = std::numeric_limits<uint32_t>::max() - 10;
    setup();
    pinLevels[7] = HIGH;
    clockMs = 9; loop(); assert(changes[3] == 1);
    const auto beforeReport = Serial.output.str();
    clockMs = 989; loop(); assert(Serial.output.str() != beforeReport);
    std::cout << "Uno diagnostic host checks passed\n";
}
