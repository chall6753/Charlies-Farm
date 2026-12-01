/**
 * @file outlet_protocol.h
 * @brief Fixed-size UART frames and bounded parser shared by ESP32, Uno and tests.
 * No allocation, Arduino, serial I/O or actuation. CRC detects accidental damage;
 * it does not authenticate a sender. See documentation/OUTLET-LINK.txt.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "outlet_map.h"
namespace farm {
constexpr size_t frameBytes = 37;
constexpr uint32_t partialTimeoutMs = 200;
constexpr uint32_t linkTimeoutMs = 1500;
constexpr uint32_t ackTimeoutMs = 500;
constexpr uint32_t heartbeatMs = 500;
constexpr uint16_t maxRunMs = 30000;
constexpr uint8_t climateOutlets = 0x09; // heater on 1, fan on 4
constexpr uint8_t automaticOutlets = 0x0d; // heater on 1, light on 3, fan on 4
constexpr uint16_t automationLeaseMs = 2500;
struct Frame {
    char kind = 'X'; // H=hello, R=manual, C=climate test, T=automation, K=heartbeat, X=stop, A=ack, E=error
    uint32_t session = 0;
    uint32_t sequence = 0;
    uint8_t mask = 0;
    uint16_t durationMs = 0; // run duration; ACK uses remaining run time
};
inline bool sameFrame(const Frame &a, const Frame &b) {
    return a.kind == b.kind && a.session == b.session && a.sequence == b.sequence &&
           a.mask == b.mask && a.durationMs == b.durationMs;
}
/// CRC-16, polynomial 0x1021, initial 0xFFFF, no reflection/final XOR.
inline uint16_t checksum(const char *bytes, size_t count) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < count; ++i) {
        crc ^= static_cast<uint16_t>(static_cast<uint8_t>(bytes[i])) << 8;
        for (uint8_t bit = 0; bit < 8; ++bit)
            crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
    }
    return crc;
}
inline char hexDigit(uint8_t value) { return "0123456789ABCDEF"[value & 15]; }
inline void putHex(char *to, uint32_t value, uint8_t digits) {
    for (uint8_t i = digits; i; --i) { to[i - 1] = hexDigit(value); value >>= 4; }
}
inline bool getHex(const char *from, uint8_t digits, uint32_t &value) {
    value = 0;
    for (uint8_t i = 0; i < digits; ++i) {
        const char c = from[i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return false;
        value = (value << 4) | static_cast<uint8_t>(c <= '9' ? c - '0' : c - 'A' + 10);
    }
    return true;
}
/// Encode exactly 37 bytes including LF, with no trailing NUL; caller owns buffer.
inline void encode(const Frame &frame, char (&out)[frameBytes]) {
    out[0] = 'C'; out[1] = 'F'; out[2] = '1'; out[3] = '|';
    out[4] = frame.kind; out[5] = '|';
    putHex(out + 6, frame.session, 8); out[14] = '|';
    putHex(out + 15, frame.sequence, 8); out[23] = '|';
    out[24] = hexDigit(frame.mask); out[25] = '|';
    uint16_t duration = frame.durationMs;
    for (uint8_t i = 31; i > 26; --i) { out[i - 1] = '0' + duration % 10; duration /= 10; }
    out[31] = '|'; putHex(out + 32, checksum(out, 32), 4); out[36] = '\n';
}
/// Validate syntax/CRC only; receiver/client separately enforce command semantics.
inline bool decode(const char *bytes, size_t count, Frame &result) {
    if (count != frameBytes || bytes[0] != 'C' || bytes[1] != 'F' || bytes[2] != '1' || bytes[36] != '\n') return false;
    const uint8_t separators[] = {3, 5, 14, 23, 25, 31};
    for (uint8_t i : separators) if (bytes[i] != '|') return false;
    const char kind = bytes[4];
    if (kind != 'H' && kind != 'R' && kind != 'C' && kind != 'T' && kind != 'K' && kind != 'X' && kind != 'A' && kind != 'E') return false;
    Frame parsed;
    uint32_t mask, crc;
    if (!getHex(bytes + 6, 8, parsed.session) || !getHex(bytes + 15, 8, parsed.sequence) ||
        !getHex(bytes + 24, 1, mask) || !getHex(bytes + 32, 4, crc) || crc != checksum(bytes, 32)) return false;
    uint32_t duration = 0;
    for (uint8_t i = 26; i < 31; ++i) {
        if (bytes[i] < '0' || bytes[i] > '9') return false;
        duration = duration * 10 + static_cast<uint8_t>(bytes[i] - '0');
    }
    if (duration > 65535) return false;
    parsed.kind = kind; parsed.mask = static_cast<uint8_t>(mask); parsed.durationMs = static_cast<uint16_t>(duration);
    result = parsed; return true;
}
enum class ParseResult { None, Complete, Invalid };
class FrameParser {
public:
    /// Timeout is measured from first byte; a slow trickle cannot hold a partial frame forever.
    bool expire(uint32_t now) {
        if (used_ && static_cast<uint32_t>(now - started_) >= partialTimeoutMs) {
            used_ = 0; discard_ = true; return true;
        }
        return false;
    }
    ParseResult push(char c, uint32_t now, Frame &result) {
        if (discard_) { if (c == '\n') discard_ = false; return ParseResult::None; }
        if (!used_) started_ = now;
        if (used_ >= frameBytes || (c != '\n' && (c < 32 || c > 126))) {
            used_ = 0; discard_ = c != '\n'; return ParseResult::Invalid;
        }
        buffer_[used_++] = c;
        if (c != '\n') return ParseResult::None;
        const bool valid = decode(buffer_, used_, result);
        used_ = 0;
        return valid ? ParseResult::Complete : ParseResult::Invalid;
    }
private:
    char buffer_[frameBytes] = {};
    uint8_t used_ = 0;
    uint32_t started_ = 0;
    bool discard_ = false;
};
} // namespace farm
