/** @file outlet_link_io_test.cpp
 * @brief Real ESP32 console/UART adapter with fake ports/time, enabled and disabled.
 * Verifies gating, framing, explicit authorization, malformed input and backpressure.
 * Does not emulate GPIO voltage, UART interrupts, task timing or hardware connections.
 */
#include <Arduino.h>
#include <cassert>
#include <iostream>
uint32_t clockMs = 0, nextSession = 100;
unsigned uartBegins = 0;
HardwareSerial Serial;
#include "outlet_link_io.h"
#if FARM_LINK_ENABLE
using namespace outlet_io;
void feed(HardwareSerial &port, const std::string &text) {
    for (char c : text) port.input.push_back(c);
    while (port.available()) service();
}
farm::Frame transmitted(bool hello = false) {
    farm::Frame frame;
    std::string bytes = peer.output; peer.output.clear();
    if (hello) { assert(bytes[0] == '\n'); bytes.erase(0, 1); }
    assert(farm::decode(bytes.data(), bytes.size(), frame)); return frame;
}
void acknowledge(const farm::Frame &request) {
    auto response = request; response.kind = 'A';
    char bytes[farm::frameBytes]; farm::encode(response, bytes);
    feed(peer, std::string(bytes, sizeof(bytes)));
}
void establish() {
    feed(Serial, "CONNECT\r\n"); const auto hello = transmitted(true);
    assert(hello.kind == 'H'); acknowledge(hello);
    assert(client.state() == farm::LinkState::Ready && client.hasAcknowledgement());
}
#endif
int main() {
    outlet_io::begin(); outlet_io::service();
#if FARM_LINK_ENABLE
    assert(uartBegins == 1 && peer.baud == 9600 && peer.rx == 16 && peer.tx == 17);
    assert(transmitted().kind == 'X'); // reboot sends OFF, never reconnects/runs automatically
    feed(Serial, "TEST 1\n"); assert(peer.output.empty());
    establish();
    feed(Serial, "TEST 2\n"); auto run = transmitted();
    assert(run.kind == 'R' && run.mask == 2 && run.durationMs == 3000);
    acknowledge(run); assert(client.acknowledgedMask() == 2);
    feed(Serial, "ON 3\n"); assert(peer.output.empty()); // busy: not queued
    clockMs = 3000; service(); assert(transmitted().kind == 'X');
    assert(client.state() == farm::LinkState::Disconnected && !client.hasAcknowledgement());
    establish(); feed(Serial, "ON 4\n"); run = transmitted();
    assert(run.mask == 8 && run.durationMs == 30000);
    acknowledge(run); feed(Serial, "STOP\n"); assert(transmitted().kind == 'X');
    establish(); feed(Serial, "ON 0\n"); assert(transmitted().kind == 'X');
    assert(client.state() == farm::LinkState::Fault);
    establish(); feed(Serial, std::string(40, 'Z') + "ON 1\n");
    assert(transmitted().kind == 'X' && client.state() == farm::LinkState::Fault);
    establish(); feed(Serial, "ON "); clockMs += 1000; service();
    assert(transmitted().kind == 'X'); feed(Serial, "1\n"); assert(peer.output.empty());
    // Full UART: a timed-out unsent handshake must be replaced by STOP.
    peer.capacity = 0; feed(Serial, "CONNECT\n"); assert(peer.output.empty());
    clockMs += 500; service(); assert(client.state() == farm::LinkState::Fault);
    peer.capacity = 128; service(); assert(transmitted().kind == 'X');
    establish(); feed(peer, "garbage\n"); assert(transmitted().kind == 'X');
    feed(Serial, "STATUS\n"); assert(Serial.output.find("ack_valid=0") != std::string::npos);
#else
    assert(uartBegins == 0);
    for (char c : std::string("CONNECT\nON 1\n")) Serial.input.push_back(c);
    clockMs = 60000; outlet_io::service();
    assert(uartBegins == 0 && Serial.available() > 0); // disabled code cannot consume/run commands
#endif
    std::cout << "ESP32 outlet UART adapter PASS (enabled=" << FARM_LINK_ENABLE << "). No device access.\n";
}
