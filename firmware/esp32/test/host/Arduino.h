/** @brief Host stubs for the manual pump console. */
#pragma once
#include <cstdint>
#include <deque>
#include <initializer_list>
constexpr int INPUT = 0;
inline void pinMode(uint8_t, int) {}
uint32_t millis();
void delay(uint32_t ms);
struct FakePumpSerial {
    std::deque<int> input;
    void begin(int) {}
    void println(const char *) {}
    bool available() const { return !input.empty(); }
    int read() { const int c = input.front(); input.pop_front(); return c; }
};
extern FakePumpSerial Serial;
