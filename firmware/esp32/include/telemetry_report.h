#pragma once
#include "dosing_decisions.h"
#include <cstdio>

namespace hydro {
struct TelemetryJob {
    char body[256];
    uint32_t oldestSampleAtMs;
};

// Encode one acquisition in the Go receiver's v1 format. The sensor circuit's
// EC units remain unverified. Null means this cycle has no usable value.
inline bool encodeTelemetry(TelemetryJob& job, const WaterReadings& water,
                            const Reading& air, const Reading& humidity, uint32_t now) {
    const DosingPolicy policy;
    const Reading readings[] = {water.ph, water.ec, water.temperature, air, humidity};
    const Range ranges[] = {policy.phRange, policy.ecRange, policy.temperatureRange, {-40,125}, {0,100}};
    char fields[5][24];
    uint32_t oldestAge = 0;
    for (unsigned i = 0; i < 5; ++i) {
        if (validate(readings[i], ranges[i], now, policy.maxAgeMs) == Quality::Valid) {
            std::snprintf(fields[i], sizeof(fields[i]), "%.3f", readings[i].value);
            const uint32_t age = now - readings[i].sampledAtMs;
            if (age > oldestAge) oldestAge = age;
        } else {
            std::snprintf(fields[i], sizeof(fields[i]), "null");
        }
    }
    job.oldestSampleAtMs = now - oldestAge;
    const int size = std::snprintf(job.body, sizeof(job.body),
        "{\"source\":\"esp32\",\"readings\":{\"ph\":%s,\"ec\":%s,\"water\":%s,\"air\":%s,\"humidity\":%s}}",
        fields[0], fields[1], fields[2], fields[3], fields[4]);
    return size > 0 && static_cast<size_t>(size) < sizeof(job.body);
}
} // namespace hydro
