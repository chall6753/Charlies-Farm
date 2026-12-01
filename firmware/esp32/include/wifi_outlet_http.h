#pragma once
#include <Arduino.h>
#include <HTTPClient.h>
#include <mbedtls/md.h>
#include "clock_holdover.h"
#include "wifi_outlet_run.h"

namespace hydro {
inline void outletHex(char *out, const uint8_t *bytes, size_t count) {
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < count; ++i) {
        out[2 * i] = digits[bytes[i] >> 4];
        out[2 * i + 1] = digits[bytes[i] & 15];
    }
    out[2 * count] = '\0';
}

// Sign the exact bytes used by the Go broker. Separate prefixes prevent a
// signed poll from being accepted as a grant. The key stays off the network.
inline bool outletMAC(char *out, const char *key, const char *purpose, const char *payload) {
    char bytes[64];
    const auto length = snprintf(bytes, sizeof bytes, "%s:%s", purpose, payload);
    if (length < 0 || static_cast<size_t>(length) >= sizeof bytes) return false;
    uint8_t digest[32];
    const auto *sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (mbedtls_md_hmac(sha256, reinterpret_cast<const uint8_t *>(key), strlen(key),
                       reinterpret_cast<const uint8_t *>(bytes), length, digest) != 0) return false;
    outletHex(out, digest, sizeof digest);
    return true;
}

inline bool outletMACMatches(const char *expected, const char *actual) {
    uint8_t different = 0;
    for (size_t i = 0; i < 64; ++i) different |= expected[i] ^ actual[i];
    return !different;
}

inline ClockSync signedClock(const String &header, const char *nonce, const char *key, uint32_t receivedAt) {
    constexpr size_t payloadBytes = 43;
    if (header.length() != payloadBytes + 1 + 64 ||
        memcmp(header.c_str(), nonce, 32) != 0 || header[32] != '|' || header[payloadBytes] != '|') return {};
    char payload[payloadBytes + 1], expected[65];
    memcpy(payload, header.c_str(), payloadBytes);
    payload[payloadBytes] = '\0';
    if (!outletMAC(expected, key, "clock", payload) ||
        !outletMACMatches(expected, header.c_str() + payloadBytes + 1)) return {};
    return {parseClockEpoch(payload + 33), receivedAt};
}

inline bool pollWifiOutlet(const char *url, const char *key, WifiOutletStatus status, WifiOutletGrant &grant,
                           ClockSync *clock = nullptr) {
    constexpr size_t payloadBytes = 51;
    constexpr size_t messageBytes = 116;
    const uint32_t requestedAt = millis();
    uint8_t nonceBytes[16];
    esp_fill_random(nonceBytes, sizeof nonceBytes);
    char nonce[33], payload[payloadBytes + 1], mac[65], body[messageBytes + 1];
    outletHex(nonce, nonceBytes, sizeof nonceBytes);
    snprintf(payload, sizeof payload, "%s|%016llx|%c", nonce,
             static_cast<unsigned long long>(status.id), status.state);
    if (!outletMAC(mac, key, "poll", payload)) return false;
    snprintf(body, sizeof body, "%s|%s", payload, mac);

    HTTPClient http;
    http.setConnectTimeout(650);
    http.setTimeout(650);
    http.setReuse(false);
    if (!http.begin(url)) return false;
    static const char *clockHeader[] = {"X-Farm-Clock"};
    if (clock) http.collectHeaders(clockHeader, 1);
    http.addHeader("Content-Type", "text/plain");
    const int code = http.POST(String(body));
    // The broker sends a fixed Content-Length. Bound the wait and the response
    // buffer even when this request reaches the wrong server.
    char reply[messageBytes + 1] = {};
    size_t received = 0;
    if (code == 200 && http.getSize() == static_cast<int>(messageBytes)) {
        auto &stream = http.getStream();
        while (received < messageBytes && millis() - requestedAt < 1200) {
            if (stream.available() > 0) {
                const int byte = stream.read();
                if (byte >= 0) reply[received++] = static_cast<char>(byte);
            } else {
                delay(1);
            }
        }
    }
    if (clock && code == 200 && millis() - requestedAt < 1500)
        *clock = signedClock(http.header(clockHeader[0]), nonce, key, millis());
    http.end();
    if (received != messageBytes || reply[32] != '|' || reply[49] != '|' ||
        reply[payloadBytes] != '|' || memcmp(reply, nonce, 32) != 0) return false;
    reply[payloadBytes] = '\0';
    if (!outletMAC(mac, key, "grant", reply)) return false;
    if (!outletMACMatches(mac, reply + payloadBytes + 1)) return false;

    uint64_t id = 0;
    for (size_t i = 33; i < 49; ++i) {
        const char c = reply[i];
        if (c >= '0' && c <= '9') id = (id << 4) | (c - '0');
        else if (c >= 'a' && c <= 'f') id = (id << 4) | (c - 'a' + 10);
        else return false;
    }
    const char action = reply[50];
    if (action == '\0' || !strchr("0134567k", action) || (id == 0) != (action == '0')) return false;
    grant = {id, action, requestedAt};
    return true;
}
} // namespace hydro
