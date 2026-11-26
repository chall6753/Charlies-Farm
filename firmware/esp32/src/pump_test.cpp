/** @file pump_test.cpp
 * @brief USB-only, single-pump water bench test, selected by pump-test build.
 * Sensor recommendations cannot reach this entry point or its I2C commands.
 */
#include <Arduino.h>
#include <Wire.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr uint32_t primeMs = 15000;
constexpr uint32_t measureTimeoutMs = 60000, pollMs = 500;
bool measuring = false, sawRunning = false;
uint32_t lastPoll = 0;
uint32_t runLimitMs = 0;
constexpr uint32_t armMs = 15000, runMs = 5000, responseMs = 320;
enum class State { Idle, Armed, Running, Locked };
State state = State::Idle;
uint8_t address = 0;
uint32_t since = 0;
bool busReady = false;

// Log the original fault before STOP and the idle check use the bus again.
void reportError(const char *command, const char *stage, int value) {
    char line[128];
    snprintf(line, sizeof(line), "Pump 0x%02X command=%s %s=%d",
             static_cast<unsigned>(address), command, stage, value);
    Serial.println(line);
}

// Send only fixed protocol strings. Never forward serial input to the pump.
bool send(const char *command) {
    Wire.beginTransmission(address);
    Wire.write(reinterpret_cast<const uint8_t *>(command), strlen(command));
    const uint8_t error = Wire.endTransmission();
    if (error) reportError(command, "Wire.endTransmission", error);
    return error == 0;
}

bool reply(const char *command, char (&text)[32]) {
    const size_t received = Wire.requestFrom(address, static_cast<uint8_t>(32));
    if (!Wire.available()) {
        reportError(command, "reply bytes", static_cast<int>(received));
        return false;
    }
    const int status = Wire.read();
    if (status != 1) {
        reportError(command, "EZO status", status);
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
    if (!ended) reportError(command, "unterminated reply bytes", static_cast<int>(received));
    return ended;
}

bool query(const char *command, char (&text)[32]) {
    if (!send(command)) return false;
    delay(responseMs);
    return reply(command, text);
}

enum class PumpStatus { Idle, Running, Unknown };

PumpStatus readPumpStatus() {
    char text[32];
    if (!query("D,?", text) || strncmp(text, "?D,", 3)) return PumpStatus::Unknown;
    const char *status = strchr(text + 3, ',');
    if (!status || status == text + 3) return PumpStatus::Unknown;
    if (!strcmp(status, ",0")) return PumpStatus::Idle;
    if (!strcmp(status, ",1")) return PumpStatus::Running;
    return PumpStatus::Unknown;
}

bool pumpIdle() { return readPumpStatus() == PumpStatus::Idle; }

bool preflight() {
    char text[32];
    if (!query("i", text) || strncasecmp(text, "?i,PMP,", 7) || !text[7]) return false;
    if (!query("Dstart,?", text) || strncasecmp(text, "?Dstart,", 8)) return false;
    char *end = nullptr;
    const double amount = std::strtod(text + 8, &end);
    return end != text + 8 && *end == '\0' && amount == 0 && pumpIdle();
}

void stopPump(bool lock) {
    if (measuring) Serial.println("MEASURE incomplete. Discard this sample.");
    measuring = false;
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
    } else if (state == State::Running && elapsed >= runLimitMs) {
        if (measuring) Serial.println("MEASURE timed out.");
        stopPump(false);
    } else if (state == State::Running && measuring && millis() - lastPoll >= pollMs) {
        lastPoll = millis();
        const PumpStatus status = readPumpStatus();
        // Only a natural running-to-idle transition qualifies the sample.
        if (millis() - since >= measureTimeoutMs) {
            Serial.println("MEASURE timed out.");
            stopPump(false);
        } else if (status == PumpStatus::Running) {
            sawRunning = true;
        } else if (status == PumpStatus::Idle && sawRunning) {
            measuring = false;
            state = State::Idle;
            Serial.println("MEASURE completed. Pump reports idle. Record measured volume. Disarmed.");
        } else {
            Serial.println("MEASURE could not verify the run.");
            stopPump(true);
        }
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
    if (!strncmp(line, "CAL ", 4)) {
        // Bind each measured volume to its pump. Never forward console text over I2C.
        static constexpr struct {
            uint8_t address;
            const char *consoleCommand;
            const char *pumpCommand;
        } corrections[] = {
            {4, "CAL 7.9", "Cal,7.9"},
            {3, "CAL 9.0", "Cal,9.0"},
            {1, "CAL 7.8", "Cal,7.8"},
        };
        const char *pumpCommand = nullptr;
        for (const auto &correction : corrections) {
            if (address == correction.address && !strcmp(line, correction.consoleCommand))
                pumpCommand = correction.pumpCommand;
        }
        // Consume the arm even if a persistent write fails or its reply is lost.
        const bool authorized = state == State::Armed && pumpCommand;
        state = State::Idle;
        if (!authorized) {
            Serial.println("Calibration requires matching ARM and CAL commands. Disarmed.");
            return;
        }
        char response[32];
        if (!query(pumpCommand, response) || !query("Cal,?", response)) {
            Serial.println("Calibration unverified. Disarmed.");
            return;
        }
        Serial.println(response);
        if (!strcasecmp(response, "?Cal,1") || !strcasecmp(response, "?Cal,3"))
            Serial.println("Pump fixed-volume calibration confirmed. Disarmed.");
        else Serial.println("Fixed-volume calibration unverified. Disarmed.");
        return;
    }
    const bool prime = !strcmp(line, "PRIME");
    const bool measure = !strcmp(line, "MEASURE");
    if ((!prime && !measure && strcmp(line, "TEST")) || state != State::Armed) {
        state = State::Idle;
        Serial.println("Disarmed. Commands: ARM <decimal address>, TEST, PRIME, MEASURE, STOP.");
        return;
    }
    // Consume the arm before transmitting. A missing response is ambiguous,
    // so request STOP and lock out further starts instead of retrying a dose.
    since = millis();
    runLimitMs = prime ? primeMs : runMs;
    measuring = measure;
    if (measure) {
        runLimitMs = measureTimeoutMs;
        lastPoll = since;
        sawRunning = false;
    }
    state = State::Running;
    char response[32];
    // Match the lowercase prefix and three decimal places used by the Atlas library.
    // Bound each prime at the pump as well as with the ESP32 stop timer.
    if (!query((prime || measure) ? "d,10.000" : "d,1.000", response)) stopPump(true);
    else if (measure) Serial.println("MEASURE started. Collect the full nominal 10 mL.");
    else if (prime) Serial.println("Priming plain water. Press Enter to stop.");
    else Serial.println("Pump accepted the request. Confirm delivery with plain water.");
}
} // namespace

void setup() {
    Serial.begin(115200);
    for (const uint8_t pin : {12, 14, 26, 27}) pinMode(pin, INPUT);
    busReady = Wire.begin(21, 22, 100000);
    Wire.setTimeOut(50);
    Serial.println("MANUAL WATER BENCH TEST. Automatic dosing disabled. ARM <address>, TEST, PRIME, MEASURE, CAL <mL>, STOP.");
    Serial.println("Calibration pairs: ARM 4 / CAL 7.9, ARM 3 / CAL 9.0, ARM 1 / CAL 7.8.");
    if (!busReady) Serial.println("I2C unavailable.");
}

void loop() {
    static char line[24] = {};
    static size_t length = 0;
    static bool overflow = false;
    static bool previousCR = false;
    for (int count = 0; count < 32 && Serial.available(); ++count) {
        serviceTimers();
        const int byte = Serial.read();
        // Treat CRLF as one Enter so the newline after PRIME cannot stop it.
        const bool trailingLF = previousCR && byte == '\n';
        previousCR = byte == '\r';
        if (trailingLF) continue;
        if (byte == '\r' || byte == '\n') {
            if (overflow) {
                if (state == State::Armed) state = State::Idle;
                Serial.println("Invalid line.");
            } else if (length) {
                line[length] = '\0';
                command(line);
            } else if (state == State::Running) {
                stopPump(false);
            }
            length = 0;
            overflow = false;
        } else if (byte < 32 || byte > 126 || length >= sizeof(line) - 1) overflow = true;
        else if (!overflow) line[length++] = static_cast<char>(byte);
    }
    serviceTimers();
    delay(1);
}
