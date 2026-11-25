#include "telemetry_report.h"
#include <cassert>
#include <cstring>
using namespace hydro;
int main() {
    static_assert(!dosingEnabled, "telemetry is observation only");
    const uint32_t now = 12;
    WaterReadings water{{6.25f, ReadStatus::Ready, UINT32_MAX}, {}, {20, ReadStatus::Ready, now}};
    TelemetryJob job{};
    assert(encodeTelemetry(job, water, {21, ReadStatus::Ready, now}, {110, ReadStatus::Ready, now}, now));
    assert(job.oldestSampleAtMs == UINT32_MAX);
    assert(std::strcmp(job.body, "{\"source\":\"esp32\",\"readings\":{\"ph\":6.250,\"ec\":null,\"water\":20.000,\"air\":21.000,\"humidity\":null}}") == 0);
    assert(encodeTelemetry(job, water, {}, {}, now + 11000));
    assert(std::strstr(job.body, "\"ph\":null") && std::strstr(job.body, "\"water\":null"));
}
