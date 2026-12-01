/** @file scan_guard_test.cpp
 * @brief Host-only scan bound tests; fake outcomes cannot prove electrical health.
 */
#include <cassert>
#include "scan_guard.h"
int main() {
  diagnostic::ScanGuard missing;
  for (int i = 0; i < 120; ++i) assert(!missing.observe(2, 30));
  diagnostic::ScanGuard timedOut;
  assert(!timedOut.observe(5, 1000));
  assert(timedOut.observe(5, 2000));
  diagnostic::ScanGuard recovered;
  assert(!recovered.observe(5, 100));
  assert(!recovered.observe(2, 200));
  assert(!recovered.observe(5, 300));
  diagnostic::ScanGuard slowNack;
  assert(!slowNack.observe(2, 3999));
  assert(slowNack.observe(2, 4000));
}
