/** @file pump_test.cpp
 * @brief USB-only, single-pump water bench test, selected by pump-test build.
 * Sensor recommendations cannot reach this entry point or its I2C commands.
 */
#include <Arduino.h>
#include <Wire.h>
#include <cstdlib>
#include <cstring>

namespace {
constexpr uint32_t armMs = 15000, runMs = 5000, responseMs = 320;
enum class State { Idle, Armed, Running, Locked };
State state = State::Idle;
uint8_t address = 0;
uint32_t since = 0;
bool busReady = false;

// Send only fixed protocol strings. Never forward serial input to the pump.
bool send(const char *command) {
    Wire.beginTransmission(address);
    Wire.write(reinterpret_cast<const uint8_t *>(command), strlen(command));
    return Wire.endTransmission() == 0;
}

bool reply(char (&text)[32]) {
    Wire.requestFrom(address, static_cast<uint8_t>(32));
    if (!Wire.available() || Wire.read() != 1) {
        while (Wire.available()) Wire.read();
        return false;
    }
    size_t count = 0;
    bool ended = false;
    while (Wire.available()) {
        const int byte = Wire.read();
        if (byte == 0) ended = true;
        if (!ended && count < sizeof(text) - 1) text[count++] = static_cast<char>(byte);
    }
    text[count] = '\0';
    return ended;
}

bool query(const char *command, char (&text)[32]) {
    if (!send(command)) return false;
    delay(responseMs);
    return reply(text);
}

bool pumpIdle() {
    char text[32];
    if (!query("D,?", text) || strncmp(text, "?D,", 3)) return false;
    const char *status = strrchr(text + 3, ',');
    return status && strcmp(status, ",0") == 0;
}

bool preflight() {
    char text[32];
    if (!query("i", text) || strncasecmp(text, "?i,PMP,", 7) || !text[7]) return false;
    if (!query("Dstart,?", text) || strncasecmp(text, "?Dstart,", 8)) return false;
    char *end = nullptr;
    const double amount = std::strtod(text + 8, &end);
    return end != text + 8 && *end == '\0' && amount == 0 && pumpIdle();
}

void stopPump(bool lock) {
    state = State::Locked;
    char response[32];
    if (!query("X", response) || !pumpIdle()) {
        Serial.println("STOP UNVERIFIED. Disconnect motor power now. Reset required.");
        return;
    }
    if (!lock) state = State::Idle;
    Serial.println(lock ? "Pump reports idle after uncertain command. Reset required."
                        : "Pump reports idle. Disarmed.");
}

void serviceTimers() {
    const uint32_t elapsed = millis() - since;
    if (state == State::Armed && elapsed >= armMs) {
        state = State::Idle;
        Serial.println("Arm expired.");
    } else if (state == State::Running && elapsed >= runMs) {
        stopPump(false);
    }
}

void command(const char *line) {
    if (!busReady) return;
    if (!strcmp(line, "STOP")) {
        if (state == State::Running || state == State::Locked) stopPump(state == State::Locked);
        else {
            state = State::Idle;
            Serial.println("Disarmed.");
        }
        return;
    }
    if (state == State::Running || state == State::Locked) {
        Serial.println("Busy or locked. STOP is available.");
        return;
    }
    if (!strncmp(line, "ARM ", 4)) {
        state = State::Idle;
        const char *digits = line + 4;
        char *end = nullptr;
        const long value = std::strtol(digits, &end, 10);
        if (!*digits || strspn(digits, "0123456789") != strlen(digits) ||
            *end || value < 1 || value > 119 || (value >= 5 && value <= 7)) {
            Serial.println("Use ARM followed by a verified decimal I2C address.");
            return;
        }
        address = static_cast<uint8_t>(value);
        if (!preflight()) {
            Serial.println("Arm rejected. Verify pump identity, startup disabled, and idle status.");
            return;
        }
        state = State::Armed;
        since = millis();
        Serial.println("Armed for 15 seconds. TEST requests one nominal 1 mL water dose.");
        return;
    }
    if (strcmp(line, "TEST") || state != State::Armed) {
        state = State::Idle;
        Serial.println("Disarmed. Commands: ARM <decimal address>, TEST, STOP.");
        return;
    }
    // Consume the arm before transmitting. A missing response is ambiguous,
    // so request STOP and lock out further starts instead of retrying a dose.
    since = millis();
    state = State::Running;
    char response[32];
    if (!send("D,1")) {
        stopPump(true);
        return;
    }
    delay(responseMs);
    if (!reply(response)) stopPump(true);
    else Serial.println("Pump accepted the request. Confirm delivery with plain water.");
}
} // namespace

void setup() {
    Serial.begin(115200);
    for (const uint8_t pin : {12, 14, 26, 27}) pinMode(pin, INPUT);
    busReady = Wire.begin(21, 22, 100000);
    Wire.setTimeOut(50);
    Serial.println("MANUAL WATER BENCH TEST. Automatic dosing disabled. ARM <address>, TEST, STOP.");
    if (!busReady) Serial.println("I2C unavailable.");
}

void loop() {
    static char line[24] = {};
    static size_t length = 0;
    static bool overflow = false;
    for (int count = 0; count < 32 && Serial.available(); ++count) {
        serviceTimers();
        const int byte = Serial.read();
        if (byte == '\r' || byte == '\n') {
            if (overflow) {
                if (state == State::Armed) state = State::Idle;
                Serial.println("Invalid line.");
            } else if (length) {
                line[length] = '\0';
                command(line);
            }
            length = 0;
            overflow = false;
        } else if (byte < 32 || byte > 126 || length >= sizeof(line) - 1) overflow = true;
        else if (!overflow) line[length++] = static_cast<char>(byte);
    }
    serviceTimers();
    delay(1);
}
