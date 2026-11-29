#include <cassert>
#include "outlet_receiver.h"
#include "wifi_outlet_run.h"

struct Bench {
    farm::OutletClient esp;
    farm::OutletReceiver uno;
    hydro::WifiOutletRun run;
    uint32_t now = 20;

    // Exercise the portable ESP32 and Uno policies over an in-memory link.
    void step(bool deliver = true) {
        esp.tick(now);
        run.service(now, esp);
        uno.tick(now);
        farm::Frame frame;
        if (esp.takeTx(frame) && deliver) esp.receive(uno.receive(frame, now), now);
    }
    void start() {
        run.offer({42, '4', now}, now, 71, esp);
        step();
        ++now;
        step();
        ++now;
        step();
        assert(run.status().state == 'a' && uno.mask() == 8);
    }
};

int main() {
    {
        Bench bench;
        bench.start();
        // Regular grants keep permission fresh. They never extend the pulse.
        for (unsigned elapsed = 1; elapsed < 3100; ++elapsed) {
            ++bench.now;
            if (elapsed % 240 == 0) bench.run.offer({42, 'k', bench.now}, bench.now, 0, bench.esp);
            bench.step();
        }
        assert(bench.run.status().state == 'd' && bench.uno.mask() == 0);
        bench.run.offer({42, '4', bench.now}, bench.now, 72, bench.esp);
        bench.step();
        assert(bench.uno.mask() == 0);
    }
    {
        Bench bench;
        bench.start();
        // Wi-Fi disappears. The ESP32 stops even if UART is still healthy.
        for (unsigned elapsed = 1; elapsed < 1800; ++elapsed) {
            ++bench.now;
            bench.step();
        }
        assert(bench.run.status().state == 'f' && bench.uno.mask() == 0);
        bench.run.offer({42, 'k', bench.now}, bench.now, 0, bench.esp);
        bench.step();
        assert(bench.uno.mask() == 0);
    }
    {
        Bench bench;
        bench.start();
        // Dashboard STOP returns a signed no-grant response.
        bench.run.offer({0, '0', bench.now}, bench.now, 0, bench.esp);
        bench.step();
        assert(bench.run.status().state == 'f' && bench.uno.mask() == 0);
    }
    {
        Bench bench;
        bench.run.offer({42, '2', bench.now}, bench.now, 71, bench.esp);
        bench.run.offer({42, 'k', bench.now}, bench.now, 71, bench.esp);
        bench.now += hydro::WifiOutletRun::leaseMs;
        bench.run.offer({42, '4', bench.now - hydro::WifiOutletRun::leaseMs}, bench.now, 71, bench.esp);
        bench.step();
        assert(bench.run.status().state == 'i' && bench.uno.mask() == 0);
    }
    {
        Bench bench;
        bench.start();
        // A parallel UART loss still ends the Uno pulse via its own lease.
        for (unsigned elapsed = 1; elapsed < 1800; ++elapsed) {
            ++bench.now;
            if (elapsed % 240 == 0) bench.run.offer({42, 'k', bench.now}, bench.now, 0, bench.esp);
            bench.step(false);
        }
        assert(bench.run.status().state == 'f' && bench.uno.mask() == 0);
    }
}
