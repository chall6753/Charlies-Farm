/** Host-only integration test. Both production adapters exchange their actual
 * UART bytes. Only time, USB input, the wire and the Uno GPIOs are simulated.
 * No device headers, serial ports or electrical relay behavior are required.
 */
#include <Arduino.h>
#include <array>
#include <cassert>
#include <iostream>
#include "outlet_receiver.h"
#include "dosing_decisions.h"
#include "climate_rules.h"
#include "wifi_outlet_run.h"

uint32_t clockMs = 0, nextSession = 100;
unsigned uartBegins = 0;
HardwareSerial Serial; // ESP32 USB console
#include "outlet_link_io.h"

namespace uno {
// The Uno firmware calls its D0/D1 hardware port Serial. Keep it distinct
// from the ESP32 console and peer port, as on two independent boards.
HardwareSerial Serial;
constexpr uint8_t INPUT = 0, OUTPUT = 1;
std::array<uint8_t, 20> levels{}, modes{};
unsigned transitions = 0;
void digitalWrite(uint8_t pin, uint8_t value) {
    if (levels.at(pin) != value) ++transitions;
    levels.at(pin) = value;
}
void pinMode(uint8_t pin, uint8_t mode) { modes.at(pin) = mode; }
#include "../src/outlet_link.cpp"
}

using farm::LinkState;
namespace esp = outlet_io;

// Oracle from the confirmed wiring, ordered by physical pin D8 through D11.
void expectOutlet(unsigned outlet) {
    const std::array<uint8_t, 4> expected = {
        outlet == 2, outlet != 4, outlet != 3, outlet != 1
    };
    for (unsigned i = 0; i < expected.size(); ++i) {
        assert(uno::modes.at(8 + i) == uno::OUTPUT);
        assert(uno::levels.at(8 + i) == expected[i]);
    }
}

std::string transfer(HardwareSerial &from, HardwareSerial &to, bool connected = true) {
    std::string bytes;
    bytes.swap(from.output);
    if (connected) to.input.insert(to.input.end(), bytes.begin(), bytes.end());
    return bytes;
}

// One scheduler step. Dropped bytes are consumed even when the cable is out.
void step(uint32_t now, bool connected = true) {
    clockMs = now;
    esp::service();
    transfer(esp::peer, uno::Serial, connected);
    uno::loop();
    transfer(uno::Serial, esp::peer, connected);
    esp::service();
}
void command(const std::string &line) {
    Serial.input.insert(Serial.input.end(), line.begin(), line.end());
    Serial.input.push_back('\n');
    step(clockMs);
}
void connect() {
    command("CONNECT");
    assert(esp::client.state() == LinkState::Ready && esp::client.hasAcknowledgement());
    expectOutlet(0);
}
void run(unsigned outlet) {
    command("ON " + std::to_string(outlet));
    expectOutlet(outlet);
    assert(!esp::client.waiting() && esp::client.hasAcknowledgement());
    assert(esp::client.acknowledgedMask() == (1U << (outlet - 1)));
}
void requireFreshCommand() {
    const auto transitions = uno::transitions;
    command("ON 2");
    expectOutlet(0);
    assert(!esp::client.hasAcknowledgement());
    connect();
    assert(uno::transitions == transitions); // neither old intent nor rejected command replayed
    run(2);
    command("STOP");
    expectOutlet(0);
}

void lostAcknowledgment() {
    connect();
    for (char c : std::string("ON 1\n")) Serial.input.push_back(c);
    esp::service();
    const auto request = transfer(esp::peer, uno::Serial);
    uno::loop();
    expectOutlet(1);
    const auto lateAck = transfer(uno::Serial, esp::peer, false);
    assert(!lateAck.empty() && esp::client.waiting());
    const unsigned transitions = uno::transitions;

    // Replay the actual RUN bytes as a transport duplicate. The client itself
    // never retries an uncertain RUN. Lose the duplicate's reply as well.
    uno::Serial.input.insert(uno::Serial.input.end(), request.begin(), request.end());
    uno::loop();
    transfer(uno::Serial, esp::peer, false);
    step(clockMs + 499);
    expectOutlet(1);
    assert(uno::transitions == transitions && esp::client.waiting());
    step(clockMs + 1);
    expectOutlet(0); // sender timed out and its priority STOP reached the Uno
    esp::peer.input.insert(esp::peer.input.end(), lateAck.begin(), lateAck.end());
    step(clockMs);
    assert(esp::client.state() == LinkState::Fault && !esp::client.hasAcknowledgement());
    requireFreshCommand();
}

void disconnectedCable() {
    connect();
    run(3);
    const auto cut = clockMs;
    step(cut + 500, false);  // lose heartbeat
    step(cut + 1000, false); // lose timeout STOP too
    assert(esp::client.state() == LinkState::Fault);
    step(cut + 1499, false);
    expectOutlet(3);
    step(cut + 1500, false); // Uno's own lease expires
    expectOutlet(0);
    step(cut + 2000);
    requireFreshCommand();
}

void restarts() {
    connect();
    run(4);
    uno::Serial = HardwareSerial{};
    uno::setup(); // same initialization the Uno executes after reset
    expectOutlet(0);
    step(clockMs + 500); // rebooted Uno rejects the old session's heartbeat
    assert(esp::client.state() == LinkState::Fault);
    step(clockMs);
    requireFreshCommand();

    connect();
    run(2);
    // Recreate the ESP32 adapter's volatile state. Leave the running Uno alone.
    esp::client = {};
    esp::replies = {};
    esp::peer = HardwareSerial(2);
    Serial = HardwareSerial{};
    esp::used = 0;
    esp::discard = false;
    esp::commandAt = 0;
    esp::begin();
    step(clockMs); // boot STOP crosses the wire before the Uno lease expires
    expectOutlet(0);
    assert(esp::client.state() == LinkState::Disconnected);
    requireFreshCommand();
}

void climateSimulation() {
    clockMs += 10000;
    connect();
    const hydro::Reading water{17, hydro::ReadStatus::Ready, clockMs - 10000};
    const hydro::Reading air{28, hydro::ReadStatus::Ready, clockMs};
    auto demand = hydro::evaluateClimate(water, air, {}, clockMs, {});
    assert(demand.heater && demand.fan());
    assert(esp::client.setClimate(0x09, clockMs));
    step(clockMs);
    assert(esp::client.acknowledgedMask() == 0x09);
    assert(uno::levels.at(11) == 0 && uno::levels.at(9) == 0);
    assert(uno::levels.at(8) == 0 && uno::levels.at(10) == 1);
    const unsigned transitions = uno::transitions;

    // Water crosses its freshness deadline. The fan pin must not toggle.
    ++clockMs;
    demand = hydro::evaluateClimate(water, air, {}, clockMs, demand);
    assert(!demand.heater && demand.fan());
    assert(esp::client.setClimate(0x08, clockMs));
    step(clockMs);
    expectOutlet(4);
    assert(esp::client.acknowledgedMask() == 0x08 && uno::transitions == transitions + 1);
    assert(!esp::client.setClimate(0x09, clockMs));

    uno::setup();
    expectOutlet(0);
    step(clockMs + 500);
    assert(esp::client.state() == LinkState::Fault && !esp::client.hasAcknowledgement());
    assert(!esp::client.setClimate(0x08, clockMs));
    step(clockMs);
    connect();
    demand = hydro::evaluateClimate(water, air, {}, clockMs, {});
    assert(!demand.heater && demand.fan());
    assert(esp::client.setClimate(0x08, clockMs));
    step(clockMs);
    expectOutlet(4);
    command("STOP");

    connect();
    assert(esp::client.setClimate(0x09, clockMs));
    step(clockMs);
    const auto cut = clockMs;
    step(cut + 500, false);
    step(cut + 1000, false);
    step(cut + 1500, false);
    expectOutlet(0);
    assert(!esp::client.hasAcknowledgement());
}

void wifiAndUsbDriveTheSamePins() {
    hydro::WifiOutletRun wifi;
    for (const uint8_t outlet : {1, 3, 4}) {
        connect();
        auto transitionsBefore = uno::transitions;
        command("TEST " + std::to_string(outlet));
        expectOutlet(outlet);
        assert(esp::client.acknowledgedMask() == farm::outletMask(outlet));
        const auto usbStart = clockMs;
        for (uint32_t elapsed = 250; elapsed < 3000; elapsed += 250) step(usbStart + elapsed);
        step(usbStart + 2999);
        expectOutlet(outlet);
        step(usbStart + 3000);
        expectOutlet(0);
        assert(uno::transitions == transitionsBefore + 2);

        transitionsBefore = uno::transitions;
        const auto wifiStart = clockMs + 1;
        const uint64_t id = outlet;
        const char action = static_cast<char>('0' + outlet);
        wifi.offer({id, action, wifiStart}, wifiStart, esp_random(), esp::client);
        step(wifiStart); // handshake traverses the production UART adapters
        wifi.service(wifiStart, esp::client);
        step(wifiStart); // run reaches the production Uno GPIO adapter
        wifi.service(wifiStart, esp::client);
        assert(wifi.status().state == 'a' && esp::client.acknowledgedMask() == farm::outletMask(outlet));
        expectOutlet(outlet);
        for (uint32_t elapsed = 250; elapsed < 3000; elapsed += 250) {
            const auto at = wifiStart + elapsed;
            wifi.offer({id, 'k', at}, at, 0, esp::client);
            step(at);
        }
        step(wifiStart + 2999);
        expectOutlet(outlet);
        step(wifiStart + 3000);
        wifi.service(clockMs, esp::client);
        expectOutlet(0);
        assert(wifi.status().state == 'd' && uno::transitions == transitionsBefore + 2);
    }
}

int main() {
    static_assert(!hydro::dosingEnabled, "Automatic dosing must stay disabled");
    uno::setup();
    esp::begin();
    step(0);
    assert(uno::Serial.baud == 9600 && esp::peer.baud == 9600);
    assert(esp::peer.rx == 16 && esp::peer.tx == 17);
    for (unsigned outlet = 1; outlet <= 4; ++outlet) {
        connect();
        run(outlet);
        command("STOP");
        expectOutlet(0);
    }
    lostAcknowledgment();
    disconnectedCable();
    restarts();
    climateSimulation();
    wifiAndUsbDriveTheSamePins();
    std::cout << "End-to-end PASS: four outlets, lost/late ACK, duplicate RUN, cable loss, "
                 "Uno and ESP32 restart, explicit recovery, climate mask reduction and USB/Wi-Fi GPIO parity.\n";
}
