/**
 * @file outlet_link.cpp
 * @brief Explicit Uno outlet-link build: UART commands -> mapped relay levels.
 * Serial (D0 RX / D1 TX) is exclusively the machine protocol, not a log console.
 * Old D4-D7 mirroring is disabled. Defaults elsewhere remain input diagnostics.
 * OFF is not isolation: NC outlet 2 may conduct during reset or coil-power loss.
 */
#include <Arduino.h>
#include "outlet_receiver.h"
#ifndef FARM_AUTOMATION_RECEIVER
#define FARM_AUTOMATION_RECEIVER 0
#endif
namespace {
farm::OutletReceiver receiver{FARM_AUTOMATION_RECEIVER != 0};
farm::FrameParser parser;
farm::Frame reply;
bool replyPending = false;
uint8_t appliedMask = 0;

/// Break-before-make when the commanded mask changes; no physical feedback.
void applyOutputs() {
    const uint8_t next = receiver.mask();
    if (next == appliedMask) return;
    const uint8_t changed = appliedMask ^ next;
    for (uint8_t i = 0; i < farm::outletCount; ++i) {
        const uint8_t bit = 1U << i;
        if ((changed & bit) && !(next & bit)) digitalWrite(farm::outlets[i].pin, farm::offLevel(farm::outlets[i]));
    }
    for (uint8_t i = 0; i < farm::outletCount; ++i) {
        const uint8_t bit = 1U << i;
        if (changed & next & bit) digitalWrite(farm::outlets[i].pin, farm::outlets[i].onLevel);
    }
    appliedMask = next;
}
} // namespace

void setup() {
    receiver.fail(); parser = farm::FrameParser{}; replyPending = false; appliedMask = 0;
    // Preload ALL OFF latches before enabling any driver, including inverted NC.
    for (const auto &outlet : farm::outlets) digitalWrite(outlet.pin, farm::offLevel(outlet));
    for (const auto &outlet : farm::outlets) pinMode(outlet.pin, OUTPUT);
    for (uint8_t pin = 4; pin <= 7; ++pin) pinMode(pin, INPUT);
    Serial.begin(9600); // also connected to Uno USB serial: exclusive ownership required
}

void loop() {
    receiver.tick(millis());
    if (parser.expire(millis())) receiver.fail();
    applyOutputs();
    // One reply buffer and bounded input work; congestion cannot block deadlines.
    if (!replyPending) {
        for (uint8_t count = 0; count < 48 && Serial.available(); ++count) {
            farm::Frame frame;
            const auto parsed = parser.push(static_cast<char>(Serial.read()), millis(), frame);
            if (parsed == farm::ParseResult::Invalid) receiver.fail();
            if (parsed == farm::ParseResult::Complete) {
                reply = receiver.receive(frame, millis()); replyPending = true; break;
            }
        }
    }
    receiver.tick(millis());
    applyOutputs(); // apply accepted intent BEFORE acknowledging it
    if (replyPending && Serial.availableForWrite() >= static_cast<int>(farm::frameBytes)) {
        char bytes[farm::frameBytes]; farm::encode(reply, bytes);
        Serial.write(reinterpret_cast<const uint8_t *>(bytes), sizeof(bytes));
        replyPending = false;
    }
}
