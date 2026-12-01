/**
 * @file Arduino.h
 * @brief Host-only Uno UART/GPIO/time substitute for outlet-link integration tests.
 * No electrical behavior or real timing is emulated. Zero TX capacity models
 * congestion; recorded output writes are commands, not measured relay contacts.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <deque>
#include <string>
#include <vector>
constexpr uint8_t INPUT = 0, OUTPUT = 1, LOW = 0, HIGH = 1;
struct PinEvent { char operation; uint8_t pin; uint8_t value; };
extern std::vector<PinEvent> events;
extern uint32_t clockMs;
extern uint8_t modes[20], levels[20];
inline uint32_t millis() { return clockMs; }
inline void digitalWrite(uint8_t pin, uint8_t level) { levels[pin] = level; events.push_back({'W', pin, level}); }
inline void pinMode(uint8_t pin, uint8_t mode) { modes[pin] = mode; events.push_back({'M', pin, mode}); }
struct FakeSerial {
    unsigned baud = 0;
    int capacity = 64;
    std::deque<char> input;
    std::string output;
    void begin(unsigned value) { baud = value; }
    int available() { return static_cast<int>(input.size()); }
    int read() { const char value = input.front(); input.pop_front(); return value; }
    int availableForWrite() { return capacity; }
    size_t write(const uint8_t *bytes, size_t count) {
        output.append(reinterpret_cast<const char *>(bytes), count); return count;
    }
};
extern FakeSerial Serial;
