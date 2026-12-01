/**
 * @file outlet_link_io.h
 * @brief ESP32 UART/USB-console adapter for the portable outlet client.
 * FARM_LINK_ENABLE defaults to 0. Only the explicit outlet-link build enables
 * GPIO16 RX / GPIO17 TX on the bench-verified link.
 * loop() is the sole owner. The separate Wi-Fi test build keeps USB STOP/STATUS.
 */
#pragma once
#include <Arduino.h>
#include <string.h>
#include "outlet_client.h"
#ifndef FARM_LINK_ENABLE
#define FARM_LINK_ENABLE 0
#endif
#ifndef FARM_WIFI_OUTLET_TEST
#define FARM_WIFI_OUTLET_TEST 0
#endif
#ifndef FARM_AUTOMATION
#define FARM_AUTOMATION 0
#endif
#ifndef FARM_DOSING
#define FARM_DOSING 0
#endif
#if FARM_AUTOMATION
#include "automation_run.h"
#endif
namespace outlet_io {
#if FARM_LINK_ENABLE
HardwareSerial peer(2);
farm::OutletClient client;
#if FARM_AUTOMATION
hydro::AutomationRun automation;
hydro::AutomationSamples automaticSamples;
bool pumpCheckRequested = false;
uint8_t testOutlet = 0;
bool testSent = false;
void setClock(const char *digits);
#if FARM_DOSING
void doseCommand(const char *command);
void testEcPower();
#endif
#endif
farm::FrameParser replies;
#if FARM_AUTOMATION
char command[21] = {};
#else
char command[16] = {};
#endif
uint8_t used = 0;
bool discard = false;
uint32_t commandAt = 0;
#if FARM_WIFI_OUTLET_TEST
bool manualStop = false;
#endif

/// Human commands are accepted only on USB Serial, never on the machine UART.
void execute(uint32_t now) {
    if (strcmp(command, "STOP") == 0) {
#if FARM_AUTOMATION
        testOutlet = 0;
        automation.stop(client);
#if FARM_DOSING
        doseCommand("PAUSED");
#endif
#else
        client.stop();
#endif
#if FARM_WIFI_OUTLET_TEST
        manualStop = true;
#endif
    } else if (strcmp(command, "STATUS") == 0) {
        Serial.printf("Link state=%u awaiting_ack=%u ack_valid=%u last_ack_mask=%u; commanded state only\n",
            static_cast<unsigned>(client.state()), client.waiting(), client.hasAcknowledgement(), client.acknowledgedMask());
#if FARM_AUTOMATION
        Serial.printf("Automation armed=%u requested_mask=%u%s\n", automation.armed(), automation.requested(),
                      FARM_DOSING ? "" : "; dosing disabled");
#if FARM_DOSING
        doseCommand("STATUS");
#endif
        Serial.printf("Local clock valid=%u time=%02u:%02u\n", automaticSamples.clockValid,
                      static_cast<unsigned>(automaticSamples.minuteOfDay / 60),
                      static_cast<unsigned>(automaticSamples.minuteOfDay % 60));
    } else if (strcmp(command, "AUTO ARM") == 0) {
        if (!testOutlet && automation.arm(now, esp_random(), client)) Serial.println("Automation armed; waiting for all-off handshake");
        else Serial.println("Automation arm rejected; use STATUS");
    } else if (strncmp(command, "CLOCK ", 6) == 0) {
        if (automation.armed() || testOutlet) Serial.println("Clock set rejected; send STOP first");
        else setClock(command + 6);
    } else if (strcmp(command, "TEST 1") == 0 || strcmp(command, "TEST 4") == 0) {
        if (automation.armed() || testOutlet || !client.connect(esp_random(), now)) {
            Serial.println("Outlet test rejected; send STOP first");
        } else {
            testOutlet = static_cast<uint8_t>(command[5] - '0');
            testSent = false;
            Serial.printf("Outlet %u test waiting for all-off handshake\n", testOutlet);
        }
    } else if (strcmp(command, "CHECK PUMPS") == 0) {
        pumpCheckRequested = true;
#if FARM_DOSING
    } else if (!strcmp(command, "EC PULSE")) {
        testEcPower();
    } else if (!strncmp(command, "DOSE ", 5)) {
        doseCommand(command + 5);
#endif
    } else {
        Serial.println("Use AUTO ARM, STOP, STATUS, CHECK PUMPS, CLOCK YYYYMMDDhhmmss, TEST 1, or TEST 4");
#elif FARM_WIFI_OUTLET_TEST
    } else {
        (void)now;
        Serial.println("Use the local Wi-Fi test panel; USB accepts STOP and STATUS");
#else
    } else if (strcmp(command, "CONNECT") == 0) {
        const uint32_t session = esp_random();
        if (!client.connect(session, now)) Serial.println("Connection token rejected; retry CONNECT");
    } else {
        uint8_t outlet = 0;
        uint16_t duration = 0;
        if (strncmp(command, "TEST ", 5) == 0 && strlen(command) == 6) {
            outlet = static_cast<uint8_t>(command[5] - '0'); duration = 3000;
        } else if (strncmp(command, "ON ", 3) == 0 && strlen(command) == 4) {
            outlet = static_cast<uint8_t>(command[3] - '0'); duration = farm::maxRunMs;
        }
        if (!outlet || outlet > 4 || !duration) {
            client.fault(); Serial.println("Invalid command; STOP queued; reconnect required");
        } else if (!client.run(outlet, duration, now)) {
            Serial.println("Run rejected: CONNECT/ACK first, idle link required; no run queued");
        }
#endif
    }
}
void begin() {
    peer.begin(9600, SERIAL_8N1, 16, 17);
#if FARM_AUTOMATION
#if FARM_DOSING
    Serial.println("AUTOMATION DISARMED; dosing disarmed; use STATUS or DOSE STATUS");
#else
    Serial.println("AUTOMATION DISARMED: AUTO ARM | STOP | STATUS | CHECK PUMPS; dosing disabled");
#endif
#elif FARM_WIFI_OUTLET_TEST
    Serial.println("WI-FI OUTLET TEST enabled: one bounded pulse; USB STOP | STATUS");
#else
    Serial.println("OUTLET LINK enabled: CONNECT | TEST n | ON n | STOP | STATUS; n=1..4");
    Serial.println("One outlet; TEST=3s, ON<=30s; no automatic replay or physical feedback");
#endif
    client.stop(); // first frame requests OFF; no automatic handshake/ON after reboot
}
/// Bounded serial work; the main loop calls this around synchronous sensor work.
void service() {
    const auto previous = client.state();
    client.tick(millis());
#if FARM_AUTOMATION
    if (testOutlet) {
        if (client.state() == farm::LinkState::Fault || client.state() == farm::LinkState::Disconnected) {
            Serial.printf("Outlet %u test ended; link state=%u\n", testOutlet, static_cast<unsigned>(client.state()));
            testOutlet = 0;
        } else if (!testSent && client.state() == farm::LinkState::Ready && !client.waiting()) {
            testSent = client.run(testOutlet, 3000, millis());
        }
    }
#endif
    if (replies.expire(millis())) client.fault();
    for (uint8_t count = 0; count < 48 && peer.available(); ++count) {
        farm::Frame frame;
        const auto parsed = replies.push(static_cast<char>(peer.read()), millis(), frame);
        if (parsed == farm::ParseResult::Invalid) client.fault();
        else if (parsed == farm::ParseResult::Complete) client.receive(frame, millis());
    }
    if (used && static_cast<uint32_t>(millis() - commandAt) >= 1000) {
        used = 0; discard = true; client.fault();
    }
    for (uint8_t count = 0; count < 32 && Serial.available(); ++count) {
        const char c = static_cast<char>(Serial.read());
        if (c == '\r' || c == '\n') {
            if (!discard && used) { command[used] = '\0'; execute(millis()); }
            used = 0; discard = false; break;
        }
        if (discard) continue;
        if (c < 32 || c > 126 || used >= sizeof(command) - 1) {
            used = 0; discard = true; client.fault();
        } else {
            if (!used) commandAt = millis();
            command[used++] = c;
        }
    }
    client.tick(millis());
    if (peer.availableForWrite() >= static_cast<int>(farm::frameBytes + 1)) {
        farm::Frame frame;
        if (client.takeTx(frame)) {
            char bytes[farm::frameBytes]; farm::encode(frame, bytes);
            // Flush any leftover partial frame boundary before explicit reconnect.
            if (frame.kind == 'H') peer.write(static_cast<uint8_t>('\n'));
            peer.write(reinterpret_cast<const uint8_t *>(bytes), sizeof(bytes));
        }
    }
    if (previous != client.state()) Serial.printf("Outlet link state=%u (0=disconnected,1=connecting,2=ready,3=running,4=fault)\n",
        static_cast<unsigned>(client.state()));
}
#else
inline void begin() { Serial.println("Outlet UART disabled; legacy relay GPIOs released; dosing disabled"); }
inline void service() {}
#endif
} // namespace outlet_io
