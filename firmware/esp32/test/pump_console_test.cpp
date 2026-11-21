/** @brief Exercise the production USB console against a fake EZO-PMP. */
#include <algorithm>
#include <cassert>
#include <string>
#include "../src/pump_test.cpp"

FakeWire Wire;
FakePumpSerial Serial;
uint32_t clockMs = 0;
std::string identity = "?i,PMP,1.1", startup = "?Dstart,0";
bool running = false, loseStart = false, loseStop = false;

uint32_t millis() { return clockMs; }

void delay(uint32_t ms) {
    clockMs += ms;
    if (ms != responseMs) return;
    const auto &bytes = Wire.sent.back().bytes;
    const std::string requested(bytes.begin(), bytes.end());
    std::string payload;
    uint8_t code = 1;
    if (requested == "i") payload = identity;
    if (requested == "Dstart,?") payload = startup;
    if (requested == "D,?") payload = running ? "?D,1.00,1" : "?D,1.00,0";
    if (requested == "D,1") { running = true; if (loseStart) code = 254; }
    if (requested == "X") { if (loseStop) code = 254; else running = false; }
    Wire.reply = {code};
    Wire.reply.insert(Wire.reply.end(), payload.begin(), payload.end());
    Wire.reply.push_back(0);
}

void type(const std::string &line) {
    Serial.input.insert(Serial.input.end(), line.begin(), line.end());
    while (Serial.available()) loop();
}

size_t sent(const std::string &payload) {
    return std::count_if(Wire.sent.begin(), Wire.sent.end(), [&](const auto &tx) {
        assert(tx.address == 103);
        return std::string(tx.bytes.begin(), tx.bytes.end()) == payload;
    });
}

int main() {
    setup();
    assert(Wire.sent.empty());
    type("TEST\nARM 0\n");
    assert(Wire.sent.empty());
    identity = "?i,EC,1.1";
    type("ARM 103\nTEST\n");
    assert(sent("D,1") == 0);
    identity = "?i,PMP,1.1";
    startup = "?Dstart,*";
    type("ARM 103\nTEST\n");
    assert(sent("D,1") == 0);
    startup = "?Dstart,0";
    type("ARM 103\n");
    clockMs += armMs;
    type("TEST\n");
    assert(sent("D,1") == 0);
    type("ARM 103\nTEST\nTEST\nARM 99\n");
    assert(sent("D,1") == 1 && running);
    clockMs += runMs;
    loop();
    assert(sent("X") == 1 && !running);
    type("ARM 103\nTEST\nSTOP\n");
    assert(sent("D,1") == 2 && sent("X") == 2 && !running);
    loseStart = loseStop = true;
    type("ARM 103\nTEST\nARM 103\nTEST\n");
    assert(sent("D,1") == 3 && sent("X") == 3 && running);
    loseStop = false;
    type("STOP\nARM 103\nTEST\n");
    assert(sent("D,1") == 3 && sent("X") == 4 && !running);
}
