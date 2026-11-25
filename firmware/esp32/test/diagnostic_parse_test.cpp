/**
 * @file diagnostic_parse_test.cpp
 * @brief Host-only regression checks for diagnostic parse.
 *
 * Run on the development computer; no board or serial port is opened.
 * Assertions encode expected behavior using simulated readings, time or GPIO.
 * They do not validate physical wiring, sensor calibration or actual relay state.
 */
#include "diagnostic_parse.h"
#include <cassert>
#include <iostream>
// Exercise exactly the classifier used after the diagnostic's I2C receive step.
static void testEcSettingsReplies() {
  using namespace diagnostic;
  const auto k = EcQuery::ProbeConstant;
  const auto outputs = EcQuery::Outputs;
  const auto check = [](EcQuery query, const char* reply, EcReplyStatus status, const char* text) {
    const auto result = classifyEcReply(query, reply);
    assert(result.status == status);
    if (text) assert(result.text && std::strcmp(result.text, text) == 0);
    else assert(result.text == nullptr);
  };
  check(k, "?K,1.0", EcReplyStatus::Available, "1.0");
  check(outputs, "?O,EC", EcReplyStatus::Available, "EC");
  check(outputs, "?O,EC,TDS,S,SG", EcReplyStatus::Available, "EC,TDS,S,SG");
  for (const auto query : {k, outputs}) {
    check(query, nullptr, EcReplyStatus::Missing, nullptr);
    check(query, "", EcReplyStatus::Unexpected, "");
    check(query, "34060.000", EcReplyStatus::Unexpected, "34060.000");
  }
  check(k, "?K,", EcReplyStatus::Unexpected, "?K,");
  check(outputs, "?O,", EcReplyStatus::Unexpected, "?O,");
  check(k, "?O,EC", EcReplyStatus::Unexpected, "?O,EC");
  check(outputs, "?K,1.0", EcReplyStatus::Unexpected, "?K,1.0");
}

int main() {
  testEcSettingsReplies();
  using namespace diagnostic;
  assert(matchesIdentity("?I,pH,2.15", "pH"));
  assert(matchesIdentity("?I,EC,2.0", "EC"));
  assert(!matchesIdentity("?I,PMP,1.0", "pH"));
  assert(!matchesIdentity("?I,pH-PMP,1.0", "pH"));
  assert(!matchesIdentity("?I,p", "pH"));
  assert(!matchesIdentity("", "RTD"));
  float value = 42;
  for (const char* invalid : {"", "nan", "inf", "1e999", "6.1junk", "1200,600", "-1", "14.1"}) {
    assert(!parseReading(invalid, 0, 14, value));
    assert(value == 42); // Failure must not replace output with misleading zero/stale data.
  }
  assert(parseReading("5.5", 0, 14, value) && value == 5.5f);
  assert(parseReading("0", 0, 14, value) && value == 0);
  assert(parseReading("14", 0, 14, value) && value == 14);
  assert(parseReading("-10.25", -200, 850, value) && value == -10.25f);
  std::cout << "Diagnostic parser checks passed\n";
}
