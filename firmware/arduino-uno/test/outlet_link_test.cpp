/**
 * @file outlet_link_test.cpp
 * @brief Portable ESP32 client -> real Uno adapter -> fake GPIO/UART acceptance tests.
 * Frames travel through production encoders/parsers; time advances without sleep.
 * This verifies commanded state, not UART voltage, wiring, physical feedback,
 * AVR interrupt latency, USB contention or malicious replay resistance.
 */
#include <Arduino.h>
#include "outlet_client.h"
#include "dosing_decisions.h"
#include <cassert>
#include <iostream>
#include <limits>
std::vector<PinEvent> events;
uint32_t clockMs = 0;
uint8_t modes[20] = {}, levels[20] = {};
FakeSerial Serial;
#include "../src/outlet_link.cpp"
using namespace farm;

// Independent oracle: don't derive expected pin/polarity values from production map.
const uint8_t pins[] = {11, 8, 10, 9};
const uint8_t onLevels[] = {LOW, HIGH, LOW, LOW};
void expectMask(uint8_t mask) {
    for (unsigned i = 0; i < 4; ++i) {
        assert(modes[pins[i]] == OUTPUT);
        assert(levels[pins[i]] == ((mask & (1U << i)) ? onLevels[i] : !onLevels[i]));
    }
}
void fresh(uint32_t now = 0) {
    clockMs = now; Serial = FakeSerial{}; events.clear(); setup();
    expectMask(0);
    assert(Serial.baud == 9600 && Serial.output.empty());
    for (unsigned i = 0; i < 4; ++i) {
        assert(events[i].operation == 'W' && events[i].pin == pins[i] && events[i].value != onLevels[i]);
        assert(events[i + 4].operation == 'M');
    }
    for (unsigned pin = 4; pin <= 7; ++pin) assert(modes[pin] == INPUT);
}
Frame make(char kind, uint32_t session, uint32_t seq, uint8_t mask = 0, uint16_t ms = 0) {
    Frame frame; frame.kind = kind; frame.session = session; frame.sequence = seq;
    frame.mask = mask; frame.durationMs = ms; return frame;
}
std::string encoded(const Frame &frame) {
    char bytes[frameBytes]; encode(frame, bytes); return std::string(bytes, sizeof(bytes));
}
void bytesToUno(const std::string &bytes) {
    for (char c : bytes) Serial.input.push_back(c);
    for (unsigned step = 0; Serial.available() && step < 200; ++step) loop();
    assert(!Serial.available());
}
Frame raw(const Frame &frame, uint32_t now) {
    clockMs = now; Serial.output.clear(); bytesToUno(encoded(frame));
    Frame reply; assert(decode(Serial.output.data(), Serial.output.size(), reply));
    Serial.output.clear(); return reply;
}
// A zero-delay in-memory wire. Loss is controlled in either direction.
void exchange(OutletClient &client, uint32_t now, bool loseCommand = false, bool loseAck = false) {
    clockMs = now; client.tick(now); loop();
    Frame frame;
    if (client.takeTx(frame) && !loseCommand) bytesToUno(encoded(frame));
    if (!loseAck && !Serial.output.empty()) {
        Frame response;
        assert(decode(Serial.output.data(), Serial.output.size(), response));
        client.receive(response, now);
    }
    Serial.output.clear();
}
void connect(OutletClient &client, uint32_t now, uint32_t session = 0x12345678) {
    assert(client.connect(session, now)); exchange(client, now);
    assert(client.state() == LinkState::Ready && !client.waiting()); expectMask(0);
}

void framing() {
    assert(checksum("123456789", 9) == 0x29B1);
    const Frame original = make('R', 0x1234ABCD, 42, 8, 30000);
    const std::string good = encoded(original);
    Frame decoded;
    assert(good.substr(0, 32) == "CF1|R|1234ABCD|0000002A|8|30000|");
    assert(decode(good.data(), good.size(), decoded) && sameFrame(original, decoded));
    for (unsigned i = 0; i < frameBytes; ++i) {
        auto bad = good; bad[i] ^= 1;
        assert(!decode(bad.data(), bad.size(), decoded));
    }
    FrameParser parser;
    for (size_t i = 0; i < good.size(); ++i)
        assert(parser.push(good[i], static_cast<uint32_t>(i), decoded) ==
            (i + 1 == good.size() ? ParseResult::Complete : ParseResult::None));
    assert(parser.push('C', 100, decoded) == ParseResult::None);
    assert(!parser.expire(299) && parser.expire(300));
    // Discard timed-out suffix, including a valid embedded frame, to its newline.
    for (char c : good) assert(parser.push(c, 301, decoded) == ParseResult::None);
    for (size_t i = 0; i < good.size(); ++i)
        assert(parser.push(good[i], 302, decoded) == (i + 1 == good.size() ? ParseResult::Complete : ParseResult::None));
}
void mappedRuns(uint32_t start) {
    for (uint8_t outlet = 1; outlet <= 4; ++outlet) {
        fresh(start); OutletClient client; connect(client, start);
        assert(!client.run(0, 3000, start) && !client.run(5, 3000, start));
        assert(!client.run(outlet, 0, start) && !client.run(outlet, 30001, start));
        assert(client.run(outlet, 3000, start)); exchange(client, start);
        const uint8_t mask = static_cast<uint8_t>(1U << (outlet - 1));
        expectMask(mask); assert(client.acknowledgedMask() == mask);
        assert(!client.run(outlet, 3000, start)); // no overlapping/extended run
        for (uint32_t elapsed = 100; elapsed < 3000; elapsed += 100) {
            exchange(client, start + elapsed); expectMask(mask);
        }
        exchange(client, start + 2999); expectMask(mask);
        exchange(client, start + 3000); expectMask(0);
        assert(client.state() == LinkState::Disconnected && !client.run(outlet, 3000, start + 3000));
        // A fresh session and explicit new run are required after run completion.
        connect(client, start + 3100, 0x87654321);
        assert(client.run(outlet, maxRunMs, start + 3100)); exchange(client, start + 3100);
        for (uint32_t elapsed = 100; elapsed < maxRunMs; elapsed += 100) exchange(client, start + 3100 + elapsed);
        expectMask(mask); exchange(client, start + 3100 + maxRunMs); expectMask(0);
    }
}
void lossAndReset(uint32_t start) {
    fresh(start); OutletClient client; connect(client, start);
    assert(client.run(1, 30000, start)); exchange(client, start, false, true); expectMask(1);
    exchange(client, start + 499, true, true); expectMask(1);
    // Missing ACK faults the sender at 500ms. Even if its STOP is lost, the Uno
    // independently expires at 1500ms after the last fresh accepted frame.
    exchange(client, start + 500, true, true); assert(client.state() == LinkState::Fault && !client.hasAcknowledgement());
    clockMs = start + 1499; loop(); expectMask(1);
    clockMs = start + 1500; loop(); expectMask(0);
    assert(!client.run(1, 3000, clockMs));
    fresh(start); client = OutletClient{}; connect(client, start);
    assert(client.run(2, 30000, start)); exchange(client, start); expectMask(2);
    // Reset Uno while ESP32 still believes the run is active: heartbeat is
    // rejected until a new handshake, so the sender must not restore ON.
    clockMs = start + 100; setup(); expectMask(0);
    exchange(client, start + 500); assert(client.state() == LinkState::Fault); expectMask(0);
    fresh(start); client = OutletClient{}; connect(client, start);
    assert(client.run(3, 30000, start)); exchange(client, start); expectMask(4);
    client = OutletClient{}; // ESP32 reboot: default contains no remembered ON
    client.stop(); exchange(client, start + 100); expectMask(0);
    assert(client.state() == LinkState::Disconnected);
}
void duplicatesAndRejection() {
    fresh(); assert(raw(make('R', 7, 2, 1, 3000), 0).kind == 'E'); expectMask(0);
    assert(raw(make('H', 7, 1), 0).kind == 'A');
    const auto run = make('R', 7, 2, 8, 3000);
    assert(raw(run, 0).kind == 'A'); expectMask(8);
    raw(run, 1000); expectMask(8); // exact duplicate cannot renew link lease
    clockMs = 1500; loop(); expectMask(0);
    assert(raw(run, 1501).kind == 'E'); expectMask(0);
    fresh(); raw(make('H', 7, 1), 0); raw(run, 0);
    raw(make('K', 7, 3), 1000); raw(make('K', 7, 4), 2000);
    clockMs = 3000; loop(); expectMask(0); // heartbeats cannot renew run deadline
    assert(raw(make('K', 7, 5), 3000).mask == 0);
    for (const auto &bad : {make('R', 7, 2, 3, 3000), make('R', 7, 2, 16, 3000),
                            make('R', 7, 2, 1, 0), make('R', 7, 2, 1, 30001),
                            make('R', 8, 2, 1, 3000), make('R', 7, 4, 1, 3000),
                            make('K', 7, 2, 1), make('A', 7, 2)}) {
        fresh(); raw(make('H', 7, 1), 0);
        assert(raw(bad, 1).kind == 'E'); expectMask(0);
    }
    fresh(); raw(make('H', 7, 1), 0); raw(run, 1);
    assert(raw(make('R', 7, 2, 1, 3000), 2).kind == 'E'); expectMask(0); // conflicting duplicate
    fresh(); raw(make('H', 7, 1), 0); raw(run, 1);
    assert(raw(make('X', 99, 999), 2).kind == 'A'); expectMask(0); // STOP bypasses session/order
    fresh(); raw(make('H', 7, 1), 0); raw(run, 1);
    auto damaged = encoded(make('K', 7, 3)); damaged[10] ^= 1;
    bytesToUno(damaged); expectMask(0);
    fresh(); raw(make('H', 7, 1), 0); raw(run, 0);
    bytesToUno(std::string(90, 'Z') + encoded(make('R', 7, 3, 1, 3000))); expectMask(0);
    fresh(); raw(make('H', 7, 1), 0); raw(run, 0);
    bytesToUno(std::string(1, '\0')); expectMask(0);
    // A delimiter then fresh session recovers after discarded corrupt suffixes.
    bytesToUno("\n"); assert(raw(make('H', 8, 1), 10).kind == 'A'); expectMask(0);
    // Partial frame and serial congestion do not block independent timeouts.
    fresh(); raw(make('H', 7, 1), 0); raw(run, 0);
    bytesToUno("CF1"); clockMs = 199; loop(); expectMask(8);
    clockMs = 200; loop(); expectMask(0);
    fresh(); raw(make('H', 7, 1), 0); raw(run, 0);
    Serial.capacity = 0; clockMs = 100; bytesToUno(encoded(make('K', 7, 3)));
    clockMs = 1600; loop(); expectMask(0); // pending ACK cannot hold outlet ON
}
void clientAckChecks() {
    OutletClient client;
    assert(!client.connect(0, 0) && client.connect(7, 0));
    Frame tx; assert(client.takeTx(tx));
    client.receive(make('A', 8, 1), 10); assert(client.waiting());
    client.receive(make('A', 7, 2), 20); assert(client.waiting());
    client.receive(make('A', 7, 1), 30); assert(client.state() == LinkState::Ready);
    assert(client.run(1, 3000, 40)); assert(client.takeTx(tx));
    client.receive(make('A', 7, 2, 2, 3000), 50); assert(client.state() == LinkState::Fault);
    assert(client.takeTx(tx) && tx.kind == 'X');
    client.receive(make('A', 7, 2, 1, 3000), 60); assert(client.state() == LinkState::Fault);
    assert(client.connect(8, 70)); assert(client.takeTx(tx));
    client.receive(make('E', 8, 1), 80); assert(client.state() == LinkState::Fault);
    // STOP supersedes a queued run; the unsent ON frame must never escape later.
    fresh(); client = OutletClient{}; connect(client, 0);
    assert(client.run(1, 3000, 0)); client.stop();
    assert(client.takeTx(tx) && tx.kind == 'X'); assert(!client.takeTx(tx));
}
int main() {
    static_assert(!hydro::dosingEnabled, "Outlet work must not enable chemical dosing");
    framing();
    for (uint32_t start : {0U, UINT32_MAX - 1000}) { mappedRuns(start); lossAndReset(start); }
    duplicatesAndRejection(); clientAckChecks();
    std::cout << "Outlet link PASS: ESP32 frames -> Uno adapter -> independent 4-outlet GPIO map;\n"
                 "CRC/framing, ACK/loss, resets, duplicates, deadlines, congestion and rollover.\n"
                 "No hardware accessed; dosing remains disabled.\n";
}
