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
    if (requested == "Cal,?") payload = "?Cal,1";
    if (requested == "Dstart,?") payload = startup;
    if (requested == "D,?") payload = running ? "?D,1.00,1" : "?D,1.00,0";
    if (requested == "d,1.000" || requested == "d,10.000") { running = true; if (loseStart) code = 254; }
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
    assert(sent("d,1.000") == 0);
    identity = "?i,PMP,1.1";
    startup = "?Dstart,*";
    type("ARM 103\nTEST\n");
    assert(sent("d,1.000") == 0);
    startup = "?Dstart,0";
    type("ARM 103\n");
    clockMs += armMs;
    type("TEST\n");
    assert(sent("d,1.000") == 0);
    type("ARM 103\nTEST\nTEST\nARM 99\n");
    assert(sent("d,1.000") == 1 && running);
    clockMs += runMs;
    loop();
    assert(sent("X") == 1 && !running);
    type("ARM 103\nTEST\nSTOP\n");
    assert(sent("d,1.000") == 2 && sent("X") == 2 && !running);
    type("PRIME\r\n");
    assert(sent("d,10.000") == 0);
    type("ARM 103\r\nPRIME\r\n");
    assert(sent("d,10.000") == 1 && running);
    type("\r\n");
    assert(sent("X") == 3 && !running);
    type("ARM 103\nPRIME\n");
    clockMs += primeMs;
    loop();
    assert(sent("d,10.000") == 2 && sent("X") == 4 && !running);
    loseStart = loseStop = true;
    type("ARM 103\nTEST\nARM 103\nTEST\n");
    assert(sent("d,1.000") == 3 && sent("X") == 5 && running);
    assert(Serial.output.find("Pump 0x67 command=d,1.000 EZO status=254") != std::string::npos);
    assert(Serial.output.find("Pump 0x67 command=X EZO status=254") != std::string::npos);
    loseStop = false;
    type("STOP\nARM 103\nTEST\n");
    assert(sent("d,1.000") == 3 && sent("X") == 6 && !running);
    // Simulate a fresh boot after the preceding lockout.
    state = State::Idle;
    loseStart = false;
    Serial.output.clear();
    const auto beforeMeasure = sent("d,10.000");
    type("MEASURE\n");
    assert(sent("d,10.000") == beforeMeasure);
    type("ARM 103\nMEASURE\n");
    clockMs += primeMs + 1;
    loop();
    assert(running && state == State::Running && sawRunning);
    running = false;
    clockMs += pollMs;
    loop();
    assert(state == State::Idle && sent("X") == 6);
    assert(Serial.output.find("MEASURE completed.") != std::string::npos);

    Serial.output.clear();
    type("ARM 103\nMEASURE\n");
    clockMs += measureTimeoutMs;
    loop();
    assert(!running && state == State::Idle && sent("X") == 7);
    assert(Serial.output.find("MEASURE timed out.") != std::string::npos);
    type("ARM 103\nMEASURE\nSTOP\n");
    assert(!running && state == State::Idle && sent("X") == 8);
    type("ARM 103\nMEASURE\n");
    running = false; // Idle alone does not prove that dispensing happened.
    clockMs += pollMs;
    loop();
    assert(state == State::Locked && sent("X") == 9);
    assert(Serial.output.find("MEASURE completed.") == std::string::npos);
    // Exercise the concrete pump A address against the fake bus.
    address = 4;
    Wire.error = 2;
    assert(!send("d,1.000"));
    assert(Serial.output.find("Pump 0x04 command=d,1.000 Wire.endTransmission=2") != std::string::npos);
    char text[32];
    Wire.reply.clear();
    assert(!reply("d,1.000", text));
    assert(Serial.output.find("Pump 0x04 command=d,1.000 reply bytes=0") != std::string::npos);
    Wire.reply = {1, 'a'};
    assert(!reply("d,1.000", text));
    assert(Serial.output.find("Pump 0x04 command=d,1.000 unterminated reply bytes=2") != std::string::npos);
    Wire.error = 0;
    state = State::Idle;
    type("ARM 3\nCAL 7.9\nCAL 7.9\n");
    assert(Wire.sent.back().address == 3);
    assert(std::string(Wire.sent.back().bytes.begin(), Wire.sent.back().bytes.end()) == "D,?");
    type("ARM 4\nCAL 7.9\n");
    const auto &write = Wire.sent[Wire.sent.size()-2];
    assert(write.address == 4 && std::string(write.bytes.begin(), write.bytes.end()) == "Cal,7.9");
    assert(Serial.output.find("fixed-volume calibration confirmed") != std::string::npos);
    const auto count = Wire.sent.size();
    type("CAL 7.9\nMEASURE\n");
    assert(Wire.sent.size() == count && state == State::Idle);
    // A mismatched volume consumes the arm without writing or starting a dose.
    type("ARM 3\nCAL 7.8\nCAL 9.0\nMEASURE\n");
    assert(Wire.sent.size() == count + 3 && state == State::Idle);
    type("ARM 3\nCAL 9.0\n");
    type("ARM 1\nCAL 7.8\n");
    assert(Wire.sent.size() == count + 13 && state == State::Idle && !running);
    const auto &pumpBWrite = Wire.sent[count + 6];
    const auto &pump3Write = Wire.sent[count + 11];
    assert(pumpBWrite.address == 3);
    assert(std::string(pumpBWrite.bytes.begin(), pumpBWrite.bytes.end()) == "Cal,9.0");
    assert(pump3Write.address == 1);
    assert(std::string(pump3Write.bytes.begin(), pump3Write.bytes.end()) == "Cal,7.8");
}
