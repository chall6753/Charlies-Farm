/**
 * @file Wire.h
 * @brief Minimal host-test substitute for Wire.h.
 *
 * Used only via the test compiler include path; never selected by firmware builds.
 * Records calls and supplies controlled inputs. Real timing, bus faults and electrical
 * behavior are not modeled. Missing APIs deliberately expose unexpected dependencies.
 */
#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>
#include <deque>
struct Transmission { uint8_t address; std::vector<uint8_t> bytes; };
struct FakeWire {
    std::vector<Transmission> sent;
    std::vector<uint8_t> requested;
    std::vector<uint8_t> reply;
    std::deque<uint8_t> received;
    Transmission pending;
    bool begin(int, int, uint32_t) { return true; }
    void setTimeOut(uint16_t) {}
    uint8_t error = 0;
    void beginTransmission(uint8_t address) { pending = {address, {}}; }
    size_t write(uint8_t byte) { pending.bytes.push_back(byte); return 1; }
    size_t write(const uint8_t *bytes, size_t count) {
        pending.bytes.insert(pending.bytes.end(), bytes, bytes + count); return count;
    }
    uint8_t endTransmission() { sent.push_back(pending); return error; }
    size_t requestFrom(uint8_t address, uint8_t count) {
        requested.push_back(address); received.clear();
        for (size_t i=0; i<reply.size() && i<count; ++i) received.push_back(reply[i]);
        return received.size();
    }
    int available() { return static_cast<int>(received.size()); }
    int read() { auto c=received.front(); received.pop_front(); return c; }
};
extern FakeWire Wire;
