/**
 * @file diagnostic.cpp
 * @brief Observe Uno D4-D7 inputs without controlling relay outputs.
 *
 * A 20 ms sample interval counts observed level changes; 1 s reports summarize
 * them. Short pulses between samples can be missed. D8-D11 remain plain INPUT.
 * This is the default build; relay_test.cpp is a separate explicit selection.
 */
#include <Arduino.h>

namespace {
constexpr uint8_t inputPins[] = {4, 5, 6, 7};
constexpr uint8_t relayPins[] = {8, 9, 10, 11};
constexpr uint32_t sampleIntervalMs = 20;
constexpr uint32_t reportIntervalMs = 1000;
uint8_t levels[4] = {};
uint32_t changes[4] = {};
uint32_t lastSample = 0;
uint32_t lastReport = 0;

// Print sampled levels and counts; changes are observations, not complete edge capture.
void report(uint32_t now) {
    Serial.print(F("ms="));
    Serial.print(now);
    for (uint8_t i = 0; i < 4; ++i) {
        Serial.print(F(" D"));
        Serial.print(inputPins[i]);
        Serial.print('=');
        Serial.print(levels[i] == HIGH ? F("HIGH") : F("LOW"));
        Serial.print(F(" changes="));
        Serial.print(changes[i]);
    }
    Serial.println();
}
} // namespace

void setup() {
    // Arduino AVR pinMode(INPUT) also disables the internal pull-up.
    // High impedance is not a guaranteed relay OFF level. Disconnect equipment.
    for (uint8_t pin : relayPins) pinMode(pin, INPUT);
    for (uint8_t pin : inputPins) pinMode(pin, INPUT);
    Serial.begin(9600);
    Serial.println(F("UNO DIAGNOSTIC ONLY - NO RELAY DRIVE"));
    Serial.println(F("D4-D7 INPUT; D8-D11 INPUT; pull-ups disabled."));
    Serial.println(F("Keep relay equipment disconnected. Floating inputs are inconclusive."));
    Serial.println(F("20ms samples; 1s reports; changes are sampled, not all electrical edges."));
    for (uint8_t i = 0; i < 4; ++i) {
        levels[i] = digitalRead(inputPins[i]);
        changes[i] = 0;
    }
    lastSample = lastReport = millis();
    report(lastReport);
}

// Sample/report independently using rollover-safe elapsed times; never drive outputs.
void loop() {
    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - lastSample) >= sampleIntervalMs) {
        lastSample = now;
        for (uint8_t i = 0; i < 4; ++i) {
            const uint8_t next = digitalRead(inputPins[i]);
            if (next != levels[i]) {
                levels[i] = next;
                ++changes[i];
            }
        }
    }
    if (static_cast<uint32_t>(now - lastReport) >= reportIntervalMs) {
        lastReport = now;
        report(now);
    }
    // No serial command handling, output writes, pull-up tests or actuation.
}
