#include <Arduino.h>
#include <string.h>

namespace {
constexpr uint8_t relayPins[] = {8, 9, 10, 11};
constexpr uint32_t armWindowMs = 30000;
constexpr uint32_t pulseMs = 1000;
bool configured = false;
bool armed = false;
bool pulsing = false;
uint8_t activeLevel = LOW;
uint8_t pulsePin = 0;
uint32_t armedAt = 0;
uint32_t pulseAt = 0;
char command[24] = {};
uint8_t used = 0;
bool overflow = false;

void inactive() {
    if (!configured) return;
    for (uint8_t pin : relayPins) digitalWrite(pin, activeLevel == HIGH ? LOW : HIGH);
}

void stop() {
    inactive();
    armed = false;
    pulsing = false;
}

void serviceTimers() {
    const uint32_t now = millis();
    if (pulsing && static_cast<uint32_t>(now - pulseAt) >= pulseMs) {
        stop();
        Serial.println(F("Pulse ended; disarmed."));
    } else if (armed && static_cast<uint32_t>(now - armedAt) >= armWindowMs) {
        stop();
        Serial.println(F("Arm expired; disarmed."));
    }
}

void execute() {
    if (strcmp(command, "STOP") == 0) {
        stop();
        Serial.println(F("Stopped; disarmed."));
        return;
    }
    if (strcmp(command, "STATUS") == 0) {
        Serial.println(!configured ? F("UNCONFIGURED: D8-D11 INPUT") :
                       activeLevel == HIGH ? F("POLARITY: ACTIVE_HIGH") : F("POLARITY: ACTIVE_LOW"));
        Serial.println(pulsing ? F("PULSING") : armed ? F("ARMED") : F("DISARMED"));
        return;
    }
    if (pulsing) {
        Serial.println(F("Busy; only STOP or STATUS accepted."));
        return;
    }
    const bool high = strcmp(command, "ARM ACTIVE_HIGH") == 0;
    const bool low = strcmp(command, "ARM ACTIVE_LOW") == 0;
    if (high || low) {
        const uint8_t requested = high ? HIGH : LOW;
        if (configured && requested != activeLevel) {
            stop();
            Serial.println(F("Polarity locked until reset; disarmed."));
            return;
        }
        activeLevel = requested;
        configured = true;
        // Preload the chosen inactive latch before enabling output drivers.
        // Wrong polarity can energize ALL relays. Confirm it before arming.
        inactive();
        for (uint8_t pin : relayPins) pinMode(pin, OUTPUT);
        armed = true;
        armedAt = millis();
        Serial.println(F("Armed 30s; one TEST allowed. STOP cancels."));
        return;
    }
    uint8_t requestedPin = 0;
    if (strcmp(command, "TEST 8") == 0) requestedPin = 8;
    else if (strcmp(command, "TEST 9") == 0) requestedPin = 9;
    else if (strcmp(command, "TEST 10") == 0) requestedPin = 10;
    else if (strcmp(command, "TEST 11") == 0) requestedPin = 11;
    if (requestedPin != 0) {
        if (!armed) {
            Serial.println(F("Rejected: arm first."));
            return;
        }
        inactive();
        armed = false; // one-shot authorization consumed immediately
        pulsePin = requestedPin;
        pulseAt = millis();
        pulsing = true;
        digitalWrite(pulsePin, activeLevel);
        Serial.print(F("Pulse D"));
        Serial.print(pulsePin);
        Serial.println(F(" ~1000ms; then inactive/disarmed."));
        return;
    }
    // Malformed commands fail closed once a polarity has been configured.
    stop();
    Serial.println(F("Invalid command; disarmed."));
}
} // namespace

void setup() {
    for (uint8_t pin : relayPins) pinMode(pin, INPUT);
    for (uint8_t pin = 4; pin <= 7; ++pin) pinMode(pin, INPUT);
    configured = armed = pulsing = false;
    used = 0;
    overflow = false;
    Serial.begin(115200);
    Serial.println(F("UNO MANUAL RELAY TEST - DISARMED"));
    Serial.println(F("Unknown polarity! Wrong ARM can energize all relays."));
    Serial.println(F("ARM ACTIVE_HIGH | ARM ACTIVE_LOW (verify first)"));
    Serial.println(F("TEST 8 | TEST 9 | TEST 10 | TEST 11 | STOP | STATUS"));
}

void loop() {
    serviceTimers();
    // Bounded serial work prevents sustained input from starving pulse timing.
    // No blocking readString/readBytes, delay, input mirroring, or test sequence.
    for (uint8_t count = 0; count < 32 && Serial.available() > 0; ++count) {
        const char c = static_cast<char>(Serial.read());
        if (c == '\r' || c == '\n') {
            if (overflow) {
                stop();
                Serial.println(F("Line too long; disarmed."));
            } else if (used > 0) {
                command[used] = '\0';
                execute();
            }
            used = 0;
            overflow = false;
            break; // at most one completed line per loop
        }
        if (overflow) continue;
        if (c < 32 || c > 126 || used >= sizeof(command) - 1) {
            overflow = true; // discard whole line, including any valid suffix
            used = 0;
            stop();
        } else {
            command[used++] = c;
        }
    }
    serviceTimers();
}
