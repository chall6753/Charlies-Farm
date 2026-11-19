/**
 * @file relay_test.cpp
 * @brief Per-outlet manual commissioning controller, not production automation.
 *
 * Physical outlets 1..4 map to D11,D8,D10,D9. The NC contact on outlet 2 inverts
 * its outlet-level polarity, though all board inputs trigger LOW.
 * State flow: all-OFF -> ARM (30s window) -> one ON (30s) or TEST (3s) -> all-OFF.
 * OFF/STOP are always allowed. Reports describe commanded states, not feedback.
 * Reset/coil power loss can energize NC outlet 2; firmware cannot isolate mains.
 * Protocol and limits: documentation/RELAY-TEST.txt.
 */
#include <Arduino.h>
#include <string.h>

namespace {
/// Electrical mapping for one physical outlet, including contact-induced inversion.
struct Outlet {
    uint8_t pin;
    uint8_t onLevel;
};
// Physical outlet numbers 1..4, confirmed by user lamp tests on 2026-11-19.
// All boards trigger LOW; outlet 2 uses a normally-closed mechanical contact.
constexpr Outlet outlets[] = {{11, LOW}, {8, HIGH}, {10, LOW}, {9, LOW}};
constexpr uint8_t outletCount = sizeof(outlets) / sizeof(outlets[0]);
constexpr uint32_t armWindowMs = 30000;
constexpr uint32_t onLimitMs = 30000;
constexpr uint32_t testMs = 3000;
bool commandedOn[outletCount] = {};
bool armed = false;
uint8_t activeOutlet = 0; // 1-based; zero means none
uint32_t armedAt = 0;
uint32_t activeAt = 0;
uint32_t activeLimitMs = 0;
char command[24] = {};
uint8_t used = 0;
bool invalidLine = false;

uint8_t offLevel(const Outlet &outlet) {
    return outlet.onLevel == HIGH ? LOW : HIGH;
}

// index is zero-based internally; serial commands are 1-based. This records a
// commanded level only; no contact or load-current feedback is available.
void setOutlet(uint8_t index, bool on) {
    commandedOn[index] = on;
    digitalWrite(outlets[index].pin, on ? outlets[index].onLevel : offLevel(outlets[index]));
}

// Apply each outlet's OFF level and cancel authorization/deadlines. D8 must be
// LOW to energize the NC coil and interrupt outlet 2; uniform HIGH is not all-OFF.
void allOff() {
    for (uint8_t i = 0; i < outletCount; ++i) setOutlet(i, false);
    armed = false;
    activeOutlet = 0;
    activeLimitMs = 0;
}

// Deadlines use unsigned subtraction across millis rollover. Serial traffic
// cannot renew a running outlet; these are software, not hard real-time limits.
void serviceTimers() {
    const uint32_t now = millis();
    if (activeOutlet && static_cast<uint32_t>(now - activeAt) >= activeLimitMs) {
        allOff();
        Serial.println(F("Run ended; all outlets commanded OFF; disarmed."));
    } else if (armed && static_cast<uint32_t>(now - armedAt) >= armWindowMs) {
        allOff();
        Serial.println(F("Arm expired; all outlets commanded OFF; disarmed."));
    }
}

// Read-only report: must neither write outputs nor extend arm/run deadlines.
void status() {
    Serial.println(F("COMMAND STATUS ONLY - no physical outlet feedback"));
    Serial.println(activeOutlet ? F("RUNNING; arming consumed") : armed ? F("ARMED") : F("DISARMED"));
    for (uint8_t i = 0; i < outletCount; ++i) {
        Serial.print(F("Outlet "));
        Serial.print(static_cast<uint8_t>(i + 1));
        Serial.print(F(" D"));
        Serial.print(outlets[i].pin);
        Serial.print(F(" commanded "));
        const uint8_t level = commandedOn[i] ? outlets[i].onLevel : offLevel(outlets[i]);
        Serial.print(level == HIGH ? F("HIGH") : F("LOW"));
        Serial.print(F(" / intended "));
        Serial.println(commandedOn[i] ? F("ON") : F("OFF"));
    }
    if (activeOutlet) {
        const uint32_t elapsed = static_cast<uint32_t>(millis() - activeAt);
        Serial.print(F("Run remaining ms: "));
        Serial.println(elapsed >= activeLimitMs ? 0UL : activeLimitMs - elapsed);
    }
    if (armed) {
        const uint32_t elapsed = static_cast<uint32_t>(millis() - armedAt);
        Serial.print(F("Arm remaining ms: "));
        Serial.println(elapsed >= armWindowMs ? 0UL : armWindowMs - elapsed);
    }
}

// Strict single outlet number, not a pin number; reject suffixes and extra spaces.
uint8_t parseOutlet(const char *prefix) {
    const size_t length = strlen(prefix);
    if (strncmp(command, prefix, length) != 0) return 0;
    if (command[length] < '1' || command[length] > '4' || command[length + 1] != '\0') return 0;
    return static_cast<uint8_t>(command[length] - '0');
}

// Dispatch a complete validated line. Stop commands take priority; a new run
// consumes one ARM. Invalid/old-protocol commands command all outlets OFF.
void execute() {
    if (strcmp(command, "ALL OFF") == 0 || strcmp(command, "STOP") == 0) {
        allOff();
        Serial.println(F("All outlets commanded OFF; disarmed."));
        return;
    }
    if (strcmp(command, "STATUS") == 0) {
        status();
        return;
    }
    const uint8_t off = parseOutlet("OFF ");
    if (off) {
        setOutlet(off - 1, false);
        armed = false;
        if (activeOutlet == off) {
            activeOutlet = 0;
            activeLimitMs = 0;
        }
        Serial.print(F("Outlet "));
        Serial.print(off);
        Serial.println(F(" commanded OFF; pending arm cancelled."));
        return;
    }
    if (strcmp(command, "ARM") == 0) {
        if (activeOutlet) {
            Serial.println(F("Busy; stop the running outlet before arming."));
            return;
        }
        armed = true;
        armedAt = millis();
        Serial.println(F("Armed 30s for one ON or TEST; outlet numbers 1-4."));
        return;
    }
    const uint8_t on = parseOutlet("ON ");
    const uint8_t test = parseOutlet("TEST ");
    if (on || test) {
        if (activeOutlet) {
            Serial.println(F("Busy; use OFF, ALL OFF or STOP. No run queued or extended."));
            return;
        }
        if (!armed) {
            Serial.println(F("Rejected: ARM first. No output change."));
            return;
        }
        allOff(); // consume arm and ensure other outlets are commanded OFF
        activeOutlet = on ? on : test;
        activeLimitMs = on ? onLimitMs : testMs;
        activeAt = millis();
        setOutlet(activeOutlet - 1, true);
        Serial.print(F("Outlet "));
        Serial.print(activeOutlet);
        Serial.print(F(" commanded ON for up to "));
        Serial.print(activeLimitMs);
        Serial.println(F(" ms; then all OFF. No physical feedback."));
        return;
    }
    // Old ARM ACTIVE_* / TEST pin commands are deliberately not supported.
    allOff();
    Serial.println(F("Invalid command; all outlets commanded OFF; disarmed."));
}
} // namespace

// OFF latches are loaded before output drivers to avoid an unintended ON write.
// Bootloader/reset time before setup and loss of coil power are not controlled here.
void setup() {
    used = 0;
    invalidLine = false;
    allOff(); // preload every OFF latch before enabling any output driver
    for (const Outlet &outlet : outlets) pinMode(outlet.pin, OUTPUT);
    for (uint8_t pin = 4; pin <= 7; ++pin) pinMode(pin, INPUT);
    Serial.begin(115200);
    Serial.println(F("UNO OUTLET CONTROL v2 - ALL OFF COMMANDED - DISARMED"));
    Serial.println(F("ARM | ON n | OFF n | TEST n | ALL OFF | STOP | STATUS (n=1..4)"));
    Serial.println(F("TEST=3s; ON limit=30s; one outlet at a time; command state only."));
    Serial.println(F("Outlet 2 uses NC: reset/power loss can energize it. OFF is not isolation."));
}

// Service deadlines around bounded input processing; incomplete serial lines
// cannot block timing, and corrupt-line suffixes are discarded.
void loop() {
    serviceTimers();
    // Bounded input work keeps run deadlines serviced, even without a newline.
    for (uint8_t count = 0; count < 32 && Serial.available() > 0; ++count) {
        const char c = static_cast<char>(Serial.read());
        if (c == '\r' || c == '\n') {
            if (invalidLine) {
                allOff();
                Serial.println(F("Invalid serial line; all outlets commanded OFF; disarmed."));
            } else if (used > 0) {
                command[used] = '\0';
                execute();
            }
            used = 0;
            invalidLine = false;
            break;
        }
        if (invalidLine) continue;
        if (c < 32 || c > 126 || used >= sizeof(command) - 1) {
            invalidLine = true;
            used = 0;
            allOff();
        } else {
            command[used++] = c;
        }
    }
    serviceTimers();
}
