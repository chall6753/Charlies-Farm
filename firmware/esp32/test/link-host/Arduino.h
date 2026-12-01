/** @file Arduino.h
 * @brief Host-only ESP32 UART/console/time fake; never included in device builds.
 * No real ports, GPIO or random source. Captures bytes and proposed UART settings.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <cstdio>
#include <deque>
#include <string>
constexpr int SERIAL_8N1 = 0;
extern uint32_t clockMs, nextSession;
extern unsigned uartBegins;
inline uint32_t millis() { return clockMs; }
inline uint32_t esp_random() { return nextSession++; }
struct HardwareSerial {
    int id, rx = -1, tx = -1, capacity = 128;
    unsigned baud = 0;
    std::deque<char> input;
    std::string output;
    explicit HardwareSerial(int number = 0) : id(number) {}
    void begin(unsigned value, int = SERIAL_8N1, int receive = -1, int transmit = -1) {
        baud = value; rx = receive; tx = transmit; if (id) ++uartBegins;
    }
    int available() { return static_cast<int>(input.size()); }
    int read() { char c = input.front(); input.pop_front(); return c; }
    int availableForWrite() { return capacity; }
    size_t write(uint8_t c) { output.push_back(static_cast<char>(c)); return 1; }
    size_t write(const uint8_t *bytes, size_t count) {
        output.append(reinterpret_cast<const char *>(bytes), count); return count;
    }
    void println(const char *text) { output += text; output += '\n'; }
    template<class... Args> void printf(const char *format, Args... args) {
        char text[256]; std::snprintf(text, sizeof(text), format, args...); output += text;
    }
};
extern HardwareSerial Serial;
