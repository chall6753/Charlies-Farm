#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "pump_preflight.h"

namespace hydro {
struct PumpPreflightWire {
    static constexpr int accepted = 1, processing = 254;
    bool send(uint8_t address, const char *query) const {
        Wire.beginTransmission(address);
        Wire.write(reinterpret_cast<const uint8_t *>(query), strlen(query));
        return Wire.endTransmission() == 0;
    }
    bool reply(uint8_t address, char (&text)[32]) const {
        return readReply(address, text) == accepted;
    }

    // Keep Atlas's response code available for the live dose state machine.
    // -1 is an empty read and -2 is an unterminated success response.
    int readReply(uint8_t address, char (&text)[32]) const {
        Wire.requestFrom(address, static_cast<uint8_t>(sizeof text));
        if (!Wire.available()) return -1;
        const int status = Wire.read();
        size_t count = 0;
        bool terminated = false;
        while (Wire.available()) {
            const int ch = Wire.read();
            if (ch == 0) terminated = true;
            else if (!terminated && count < sizeof text - 1) text[count++] = static_cast<char>(ch);
        }
        return status == accepted && !terminated ? -2 : status;
    }
};

inline void servicePumpPreflight(bool requested, bool busReady, PumpPreflight &check) {
    if (requested) {
        if (!busReady) Serial.println("Pump check unavailable; I2C not ready");
        else if (!check.start(true)) Serial.println("Pump check already running");
        else Serial.println("Checking pump identity, startup volume, idle state and motor voltage; no motor commands");
    }
    if (!check.busy()) return;
    PumpPreflightWire bus;
    check.service(bus, millis());
    if (check.busy()) return;
    const char *const messages[] = {
        "pending", "idle with startup dose disabled", "identity unavailable or unexpected",
        "startup dose not confirmed disabled", "idle state not confirmed"
    };
    for (unsigned i = 0; i < dosePumpAddresses.size(); ++i) {
        Serial.printf("Pump 0x%02X: %s\n", static_cast<unsigned>(dosePumpAddresses[i]),
                      messages[static_cast<unsigned>(check.result(i))]);
        const auto address = static_cast<unsigned>(dosePumpAddresses[i]);
        const double voltage = check.voltage(i);
        if (std::isfinite(voltage)) Serial.printf("Pump 0x%02X motor voltage: %.2f V\n", address, voltage);
        else Serial.printf("Pump 0x%02X motor voltage unavailable\n", address);
    }
}
} // namespace hydro
