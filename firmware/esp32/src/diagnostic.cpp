/**
 * @file diagnostic.cpp
 * @brief Sensor-only ESP32 entry point selected by default.
 *
 * Each cycle checks identities, reads sensors, then queries matched EC settings.
 * All device-response waits use millis() so the loop stays responsive.
 * Only matched sensor identities receive read commands; pump addresses get ACK
 * probes without payload. No relay writes, dosing, Wi-Fi or serial commands.
 * INPUT pins do not establish physical OFF; diagnostics cannot stop another board.
 */
// Sensor/wiring diagnostics only. No pump commands, relay drive or networking.
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_HTU21DF.h>
#include <RTClib.h>
#include "diagnostic_parse.h"
#include "scan_guard.h"

namespace {
constexpr uint8_t SDA_PIN = 21;
constexpr uint8_t SCL_PIN = 22;
constexpr uint32_t PERIOD_MS = 5000;
constexpr uint32_t RESPONSE_MS = 1000;
constexpr uint8_t RELAY_PINS[] = {12, 14, 26, 27};
struct Instrument {
  uint8_t address;
  const char* type;
  const char* unit;
  float minimum;
  float maximum;
  bool pending;
  bool identified;
};
enum InstrumentIndex { Ph, Rtd, Ec, InstrumentCount };
Instrument instruments[InstrumentCount] = {
    {50, "pH", "pH", 0, 14, false, false},
    {102, "RTD", "C", -200, 850, false, false},
    {60, "EC", "configured circuit units", 0, 1000000000, false, false}};
Adafruit_HTU21DF air;
bool busReady = false;
bool airReady = false;
enum class Stage { Idle, Identity, Reading, EcProbeConstant, EcOutputs };
Stage stage = Stage::Idle;
uint32_t stageStarted = 0;
uint32_t cycleStarted = 0;
bool firstCycle = true;

// An address-only probe never sends a command payload. Return the Wire error so
// a missing address (NACK=2) cannot be confused with a bus timeout (5).
uint8_t probe(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission();
}

bool ack(uint8_t address) { return probe(address) == 0; }

// The complete sweep is bounded even if the peripheral takes longer than its
// configured 50 ms timeout. A fault skips later I2C reads in this cycle.
bool inventory() {
  const uint32_t started = millis();
  diagnostic::ScanGuard guard;
  Serial.printf("I2C inventory starting; SDA=%d SCL=%d (levels are observations, not voltage measurements)\n",
                digitalRead(SDA_PIN), digitalRead(SCL_PIN));
  for (uint8_t address = 1; address < 120; ++address) {
    if (address >= 5 && address < 8) continue; // Retain pump addresses 1..4.
    const uint32_t before = millis();
    const uint8_t error = probe(address);
    const uint32_t elapsed = uint32_t(millis() - before);
    if (error == 0) Serial.printf("  ACK decimal=%u hex=0x%02X\n", address, address);
    else if (error == 5 || elapsed >= 100)
      Serial.printf("  address=%u error=%u probe=%lu ms\n", address, error,
                    static_cast<unsigned long>(elapsed));
    // Sparse progress makes a slow sweep visible without flooding a healthy bus.
    if (address % 16 == 0)
      Serial.printf("  scanned through %u in %lu ms\n", address,
                    static_cast<unsigned long>(uint32_t(millis() - started)));
    if (guard.observe(error, uint32_t(millis() - started))) {
      Serial.printf("  BUS FAULT: scan stopped at address %u after %lu ms; remaining probes/reads skipped\n",
                    address, static_cast<unsigned long>(uint32_t(millis() - started)));
      return false;
    }
  }
  for (const auto& sensor : instruments)
    Serial.printf("  expected %s @ %u: %s\n", sensor.type, sensor.address,
                  ack(sensor.address) ? "ACK" : "MISSING / BUS ERROR");
  for (uint8_t address = 1; address <= 4; ++address)
    Serial.printf("  pump address %u: %s; no payload sent\n", address,
                  ack(address) ? "ACK" : "MISSING / BUS ERROR");
  Serial.printf("I2C inventory completed in %lu ms\n",
                static_cast<unsigned long>(uint32_t(millis() - started)));
  return true;
}

// Identity is requested before reading; only fixed sensor requests are allowed.
bool sendSensorCommand(Instrument& sensor, const char* request) {
  // Callers supply fixed read-only literals. Serial input is never forwarded.
  Wire.beginTransmission(sensor.address);
  Wire.print(request);
  const uint8_t error = Wire.endTransmission();
  if (error) Serial.printf("%s %s: request failed, I2C error=%u\n", sensor.type, request, error);
  return error == 0;
}

// Drain the bounded reply; reject failed status or missing termination instead of reusing data.
bool receive(Instrument& sensor, char* text, size_t capacity) {
  const size_t count = Wire.requestFrom(sensor.address, static_cast<uint8_t>(32));
  if (count == 0 || !Wire.available()) {
    Serial.printf("%s: NO RESPONSE (no reading reused)\n", sensor.type);
    return false;
  }
  const int status = Wire.read();
  size_t used = 0;
  bool terminated = false;
  bool overflow = false;
  while (Wire.available()) {
    const int c = Wire.read();
    if (c == 0) { terminated = true; continue; }
    if (terminated) continue;
    if (used + 1 < capacity) text[used++] = static_cast<char>(c);
    else overflow = true;
  }
  text[used] = '\0';
  if (status != 1) {
    Serial.printf("%s: response status=%d (2=failed, 254=pending, 255=no data)\n",
                  sensor.type, status);
    return false;
  }
  if (overflow || !terminated) {
    Serial.printf("%s: malformed/truncated response\n", sensor.type);
    return false;
  }
  return true;
}

// Move the register pointer and read bytes; do not modify clock configuration registers.
bool readRegisters(uint8_t address, uint8_t reg, uint8_t* data, uint8_t count) {
  Wire.beginTransmission(address);
  Wire.write(reg); // Register pointer only, no register value written.
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(address, count) != count) return false;
  for (uint8_t i = 0; i < count; ++i) data[i] = Wire.read();
  return true;
}

// DS3231 uses packed decimal; reject impossible nibbles before decoding.
int bcd(uint8_t value) {
  if ((value & 15) > 9 || (value >> 4) > 9) return -1;
  return (value >> 4) * 10 + (value & 15);
}

// Inspect time and oscillator-stop status without setting time or clearing the flag.
void reportClock() {
  uint8_t data[7], status;
  if (!readRegisters(0x68, 0, data, 7) || !readRegisters(0x68, 0x0F, &status, 1)) {
    Serial.println("RTC: missing/read error; clock not changed");
    return;
  }
  const int second = bcd(data[0] & 0x7F), minute = bcd(data[1] & 0x7F);
  int hour = bcd(data[2] & ((data[2] & 0x40) ? 0x1F : 0x3F));
  if (data[2] & 0x40) {
    if (hour < 1 || hour > 12) hour = -1;
    else hour = hour % 12 + ((data[2] & 0x20) ? 12 : 0);
  }
  const int day = bcd(data[4] & 0x3F), month = bcd(data[5] & 0x1F), year = bcd(data[6]);
  if (second < 0 || second > 59 || minute < 0 || minute > 59 || hour < 0 || hour > 23 ||
      day < 1 || day > 31 || month < 1 || month > 12 || year < 0 || (data[5] & 0x80)) {
    Serial.println("RTC: invalid/unsupported date registers; clock not changed");
    return;
  }
  const DateTime now(2000 + year, month, day, hour, minute, second);
  if (!now.isValid()) { Serial.println("RTC: invalid calendar date"); return; }
  Serial.printf("RTC: %04d-%02d-%02d %02d:%02d:%02d %s (timezone unverified)\n",
                year + 2000, month, day, hour, minute, second,
                status & 0x80 ? "UNTRUSTED: oscillator-stop flag" : "check against actual time");
}

// Retry a missing sensor; reject gross failures. The selected driver does not check CRC.
void reportAir() {
  if (!ack(0x40)) { airReady = false; Serial.println("HTU21DF: missing/bus error"); return; }
  if (!airReady) airReady = air.begin(&Wire);
  if (!airReady) { Serial.println("HTU21DF: initialization failed"); return; }
  const float temperature = air.readTemperature(), humidity = air.readHumidity();
  if (!std::isfinite(temperature) || !std::isfinite(humidity) ||
      temperature < -40 || temperature > 125 || humidity < 0 || humidity > 100) {
    Serial.println("HTU21DF: invalid/read error (no previous value reused)");
    airReady = false;
    return;
  }
  Serial.printf("HTU21DF: %.2f C, %.2f %% RH (driver does not verify CRC)\n", temperature, humidity);
}
} // namespace

// Leave relay signals high-impedance and initialize only local diagnostics.
void setup() {
  for (uint8_t pin : RELAY_PINS) pinMode(pin, INPUT);
  Serial.begin(115200);
  Serial.println("\nDIAGNOSTIC ONLY: dosing commands excluded; relay pins INPUT; no Wi-Fi/HTTP");
  Serial.println("Isolate pump motor power and switched loads. INPUT is not a guaranteed physical OFF.");
  Serial.printf("I2C SDA=%u SCL=%u at 100kHz; confirm wiring before use.\n", SDA_PIN, SCL_PIN);
  busReady = Wire.begin(SDA_PIN, SCL_PIN, 100000);
  Wire.setTimeOut(50);
  if (!busReady) Serial.println("I2C initialization failed; restart after checking wiring");
}

// Advance one acquisition stage when its unsigned elapsed-time deadline is reached.
void loop() {
  const uint32_t now = millis();
  if (!busReady) { delay(10); return; }
  if (stage == Stage::Idle && (firstCycle || uint32_t(now - cycleStarted) >= PERIOD_MS)) {
    firstCycle = false;
    cycleStarted = now;
    Serial.printf("\n--- diagnostics uptime=%lu ms; no actuation ---\n", static_cast<unsigned long>(now));
    if (!inventory()) {
      // Prevent a repeated faulty scan from occupying every loop iteration.
      cycleStarted = millis();
      stage = Stage::Idle;
      delay(1);
      return;
    }
    reportClock();
    reportAir();
    for (auto& sensor : instruments) {
      sensor.identified = false;
      sensor.pending = sendSensorCommand(sensor, "i");
    }
    stage = Stage::Identity;
    stageStarted = millis();
  } else if (stage == Stage::Identity && uint32_t(now - stageStarted) >= RESPONSE_MS) {
    for (auto& sensor : instruments) {
      char text[32] = {};
      if (sensor.pending && receive(sensor, text, sizeof(text))) {
        sensor.identified = diagnostic::matchesIdentity(text, sensor.type);
        Serial.printf("%s identity: %s [%s]\n", sensor.type, text,
                      sensor.identified ? "MATCH" : "MISMATCH: reading skipped");
      }
      sensor.pending = sensor.identified && sendSensorCommand(sensor, "r");
    }
    stage = Stage::Reading;
    stageStarted = millis();
  } else if (stage == Stage::Reading && uint32_t(now - stageStarted) >= RESPONSE_MS) {
    for (auto& sensor : instruments) {
      char text[32] = {};
      float value = 0;
      if (!sensor.pending || !receive(sensor, text, sizeof(text))) continue;
      if (diagnostic::parseReading(text, sensor.minimum, sensor.maximum, value))
        Serial.printf("%s: %.3f %s (fresh response; calibration unverified)\n", sensor.type, value, sensor.unit);
      else Serial.printf("%s: invalid/unexpected reading '%s'; check output format\n", sensor.type, text);
    }
    // Finish the ordinary reading before issuing another command to the EC board.
    Instrument& ec = instruments[Ec];
    if (ec.identified) {
      ec.pending = sendSensorCommand(ec, "K,?");
      stage = Stage::EcProbeConstant;
      stageStarted = millis();
    } else {
      stage = Stage::Idle;
    }
  } else if ((stage == Stage::EcProbeConstant || stage == Stage::EcOutputs) &&
             uint32_t(now - stageStarted) >= RESPONSE_MS) {
    Instrument& ec = instruments[Ec];
    const bool probeConstant = stage == Stage::EcProbeConstant;
    const char* label = probeConstant ? "probe constant (K,?)" : "enabled outputs (O,?)";
    const auto query = probeConstant ? diagnostic::EcQuery::ProbeConstant : diagnostic::EcQuery::Outputs;
    char reply[32] = {};
    const bool received = ec.pending && receive(ec, reply, sizeof(reply));
    const auto result = diagnostic::classifyEcReply(query, received ? reply : nullptr);
    if (result.status == diagnostic::EcReplyStatus::Missing) {
      Serial.printf("EC %s: unavailable\n", label);
    } else if (result.status == diagnostic::EcReplyStatus::Available) {
      Serial.printf("EC %s: %s\n", label, result.text);
    } else {
      Serial.printf("EC %s: unexpected reply '%s'\n", label, result.text);
    }
    // The output query is independent, even if the probe constant was unavailable.
    if (probeConstant) {
      ec.pending = sendSensorCommand(ec, "O,?");
      stage = Stage::EcOutputs;
      stageStarted = millis();
    } else {
      stage = Stage::Idle;
    }
  }
  delay(1); // Yield; EZO conversion waits are scheduled, not blocking delays.
}
