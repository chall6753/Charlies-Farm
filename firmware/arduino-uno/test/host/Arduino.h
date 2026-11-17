#pragma once
#include <cstdint>
#include <sstream>
#include <string>
constexpr uint8_t INPUT = 0;
constexpr uint8_t LOW = 0;
constexpr uint8_t HIGH = 1;
#define F(value) value
extern uint32_t clockMs;
extern uint8_t pinLevels[20];
extern int pinModes[20];
extern unsigned reads;
inline uint32_t millis() { return clockMs; }
inline void pinMode(uint8_t pin, uint8_t mode) { pinModes[pin] = mode; }
inline int digitalRead(uint8_t pin) { ++reads; return pinLevels[pin]; }
// No output/analog-write API: diagnostics must not call one.
struct FakeSerial {
    unsigned baud = 0;
    std::ostringstream output;
    void begin(unsigned value) { baud = value; }
    void print(uint8_t value) { output << static_cast<unsigned>(value); }
    template<class T> void print(T value) { output << value; }
    void println() { output << '\n'; }
    template<class T> void println(T value) { print(value); println(); }
};
extern FakeSerial Serial;
