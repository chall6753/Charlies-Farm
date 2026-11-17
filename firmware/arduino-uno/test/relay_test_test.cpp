#include <Arduino.h>
#include <cassert>
#include <iostream>
#include <limits>
std::vector<PinEvent> events;
uint32_t clockMs=0;
uint8_t modes[20]={}, levels[20]={};
FakeSerial Serial;
#include "../src/relay_test.cpp"

void feed(const std::string &s) {
    for(char c:s) Serial.input.push_back(c);
    while(Serial.available()) loop();
}
void assertInactive(uint8_t active) {
    for(uint8_t pin=8;pin<=11;++pin) assert(levels[pin] != active);
}
int main() {
    for(uint8_t active : {LOW,HIGH}) {
        clockMs=0; events.clear(); setup();
        assert(!configured && !armed && !pulsing && Serial.baud==115200);
        for(const auto &e:events) assert(e.operation=='M' && e.value==INPUT);
        const auto startupEvents=events.size();
        feed("TEST 8\nSTOP\nSTATUS\n");
        assert(events.size()==startupEvents); // no output writes before explicit arming
        const std::string arm = active==HIGH ? "ARM ACTIVE_HIGH\n" : "ARM ACTIVE_LOW\n";
        feed(arm); assert(armed); assertInactive(active);
        // All four inactive latches must be written before any output enable.
        for(unsigned i=0;i<4;++i) assert(events[startupEvents+i].operation=='W');
        for(unsigned i=4;i<8;++i) assert(events[startupEvents+i].operation=='M');
        for(uint8_t pin=8;pin<=11;++pin) {
            feed(arm);
            const auto start=clockMs;
            feed("TEST " + std::to_string(pin) + "\r\n");
            assert(pulsing && !armed && levels[pin]==active);
            for(uint8_t other=8;other<=11;++other) if(other!=pin) assert(levels[other]!=active);
            feed("TEST 9\n" + arm); // neither concurrent pulse nor queued arm is accepted
            assert(pulsing && !armed && pulsePin==pin);
            clockMs=start+999; loop(); assert(pulsing);
            clockMs=start+1000; loop(); assert(!pulsing && !armed); assertInactive(active);
            feed("TEST 8\n"); assert(!pulsing); // each pulse requires fresh arm
        }
        feed(arm); feed("TEST 10\nSTOP\n"); assert(!pulsing && !armed); assertInactive(active);
        feed(arm); clockMs+=30000; feed("TEST 8\n"); assert(!pulsing && !armed);
        feed(arm); feed("TEST 8garbage\n"); assert(!armed && !pulsing);
        feed(arm); feed(std::string(80,'x') + "TEST 8\n"); assert(!armed && !pulsing);
        feed(arm); feed("TEST 7\n"); assert(!armed && !pulsing);
        feed(arm); feed(active==HIGH ? "ARM ACTIVE_LOW\n" : "ARM ACTIVE_HIGH\n");
        assert(!armed && activeLevel==active); assertInactive(active);
        clockMs=std::numeric_limits<uint32_t>::max()-100;
        feed(arm); feed("TEST 11\n"); clockMs+=1000; loop();
        assert(!pulsing && !armed); assertInactive(active);
        clockMs=std::numeric_limits<uint32_t>::max()-100;
        feed(arm); clockMs+=30000; loop(); assert(!armed);
        feed(arm); feed("TEST 8\n");
        events.clear(); setup(); // reset returns to unconfigured inputs, not an OFF guarantee
        assert(!configured && !armed && !pulsing);
        for(const auto &e:events) assert(e.operation=='M' && e.value==INPUT);
        for(const auto &e:events) assert(e.pin>=4 && e.pin<=11);
    }
    std::cout << "Manual relay host checks passed\n";
}
