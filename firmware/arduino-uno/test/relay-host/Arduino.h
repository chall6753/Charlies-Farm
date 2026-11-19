/**
 * @file Arduino.h
 * @brief Minimal host-test substitute for Arduino.h.
 *
 * Used only via the test compiler include path; never selected by firmware builds.
 * Records calls and supplies controlled inputs. Real timing, bus faults and electrical
 * behavior are not modeled. Missing APIs deliberately expose unexpected dependencies.
 */
#pragma once
#include <cstdint>
#include <deque>
#include <sstream>
#include <string>
#include <vector>
constexpr uint8_t INPUT=0, OUTPUT=1, LOW=0, HIGH=1;
#define F(value) value
struct PinEvent { char operation; uint8_t pin; uint8_t value; };
extern std::vector<PinEvent> events;
extern uint32_t clockMs;
extern uint8_t modes[20], levels[20];
inline uint32_t millis() { return clockMs; }
inline void pinMode(uint8_t p, uint8_t m) { modes[p]=m; events.push_back({'M',p,m}); }
inline void digitalWrite(uint8_t p, uint8_t v) { levels[p]=v; events.push_back({'W',p,v}); }
// No digitalRead: relay tests must never mirror the ESP32 input pins.
struct FakeSerial {
    unsigned baud=0;
    std::deque<char> input;
    std::ostringstream output;
    void begin(unsigned b) { baud=b; }
    int available() { return static_cast<int>(input.size()); }
    int read() { char c=input.front(); input.pop_front(); return c; }
    void print(uint8_t v) { output << static_cast<unsigned>(v); }
    template<class T> void print(T v) { output << v; }
    void println() { output << '\n'; }
    template<class T> void println(T v) { print(v); println(); }
};
extern FakeSerial Serial;
