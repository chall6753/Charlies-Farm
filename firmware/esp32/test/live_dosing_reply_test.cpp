#include "live_dosing.h"
#include <algorithm>
#include <cassert>
#include <iostream>

FakeWire Wire;
FakePumpSerial Serial;
static std::vector<uint8_t> savedJournal;

namespace hydro {
NvsDoseJournalBlob::NvsDoseJournalBlob(DoseJournalArea) : namespaceName_("fake") {}
JournalRead NvsDoseJournalBlob::read(uint8_t *bytes, size_t size) {
    if (savedJournal.empty()) return JournalRead::Missing;
    assert(savedJournal.size() == size);
    std::copy(savedJournal.begin(), savedJournal.end(), bytes);
    return JournalRead::Loaded;
}
bool NvsDoseJournalBlob::commit(const uint8_t *bytes, size_t size) {
    savedJournal.assign(bytes, bytes + size);
    return true;
}
}

using namespace hydro;

static void reply(uint8_t status, const char *text = "") {
    Wire.reply = {status};
    Wire.reply.insert(Wire.reply.end(), text, text + std::strlen(text) + 1);
}

static void service(LiveDosing &controller, uint32_t now, float ec = 300.f) {
    const WaterReadings water{{5.8f, ReadStatus::Ready, now},
                              {ec, ReadStatus::Ready, now},
                              {20.f, ReadStatus::Ready, now}};
    controller.service(water, nftLettucePolicy(), true, now);
}

static std::string command(size_t index) {
    const auto &bytes = Wire.sent.at(index).bytes;
    return {bytes.begin(), bytes.end()};
}

static uint32_t firstDispense(LiveDosing &controller) {
    savedJournal.clear();
    Wire = FakeWire{};
    Serial.output.clear();
    controller.initialize(0);
    assert(controller.arm(true, 0));
    uint32_t now = doseIntervalMs;
    service(controller, now);
    service(controller, now);
    for (size_t i = 0; i < 9; ++i) {
        const char *const answers[]{"?i,PMP,1.04", "?Dstart,0.00", "?D,0.00,0"};
        now += PumpPreflight::responseMs;
        reply(1, answers[i % 3]);
        service(controller, now);
        if (i < 8) service(controller, now);
    }
    assert(Wire.sent.size() == 10 && Wire.sent.back().address == 4 && command(9) == "D,1");
    return now;
}

int main() {
    LiveDosing completes;
    auto now = firstDispense(completes);
    reply(254);
    now += 400;
    service(completes, now);
    assert(completes.armed() && Wire.sent.size() == 10);
    const auto reads = Wire.requested.size();
    service(completes, now + 99);
    assert(Wire.requested.size() == reads);

    reply(1);
    now += 100;
    service(completes, now);
    assert(Wire.sent.size() == 11 && Wire.sent.back().address == 3 && command(10) == "D,1");
    now += 400;
    service(completes, now);
    assert(Wire.sent.size() == 12 && command(11) == "D,?");
    reply(254);
    now += 400;
    service(completes, now);
    assert(completes.armed() && Wire.sent.size() == 12);
    reply(1, "?D,1.00,0");
    now += 100;
    service(completes, now);
    assert(Wire.sent.size() == 13 && command(12) == "D,?");
    service(completes, now + 400);
    assert(completes.armed() && !completes.reviewRequired());

    LiveDosing timesOut;
    now = firstDispense(timesOut);
    reply(254);
    for (uint32_t elapsed = 400; elapsed < 2000; elapsed += 100) {
        service(timesOut, now + elapsed);
        assert(timesOut.armed() && Wire.sent.size() == 10);
    }
    service(timesOut, now + 2000);
    assert(!timesOut.armed() && timesOut.reviewRequired());
    assert(Wire.sent.size() == 12 && command(10) == "X" && command(11) == "X");
    assert(Serial.output.find("0x04 dispense reply code 254") != std::string::npos);

    LiveDosing rejected;
    now = firstDispense(rejected);
    reply(2);
    service(rejected, now + 400);
    assert(!rejected.armed() && rejected.reviewRequired());
    assert(Serial.output.find("0x04 dispense reply code 2") != std::string::npos);
    LiveDosing ecWait;
    now = firstDispense(ecWait);
    service(ecWait, now + 400);
    assert(Wire.sent.size() == 11 && command(10) == "D,1");
    auto missingEc = [](LiveDosing &controller, uint32_t at) {
        const WaterReadings water{{5.8f, ReadStatus::Ready, at}, {},
                                  {20.f, ReadStatus::Ready, at}};
        controller.service(water, nftLettucePolicy(), true, at);
    };
    missingEc(ecWait, now + 800);
    assert(ecWait.armed() && ecWait.waitingForEc() && command(11) == "D,?");
    reply(1, "?D,1.00,0");
    missingEc(ecWait, now + 1200);
    assert(command(12) == "D,?");
    missingEc(ecWait, now + 1600);
    assert(ecWait.waitingForEc() && !ecWait.reviewRequired() && Wire.sent.size() == 13);
    LiveDosing completedJournal;
    completedJournal.begin(now + 1600);
    assert(!completedJournal.reviewRequired());
    const uint32_t next = now + 1600 + doseIntervalMs;
    service(ecWait, next - 1, 303.f);
    assert(ecWait.waitingForEc() && Wire.sent.size() == 13);
    missingEc(ecWait, next);
    assert(ecWait.waitingForEc() && Wire.sent.size() == 13);
    service(ecWait, next + 1, 303.f);
    service(ecWait, next + 1, 303.f);
    assert(ecWait.armed() && !ecWait.waitingForEc() && Wire.sent.size() == 14);
    assert(command(13) == "i");

    LiveDosing missingResponse;
    now = firstDispense(missingResponse);
    service(missingResponse, now + 400);
    missingEc(missingResponse, now + 800);
    reply(1, "?D,1.00,0");
    missingEc(missingResponse, now + 1200);
    missingEc(missingResponse, now + 1600);
    service(missingResponse, now + 1600 + doseIntervalMs);
    assert(!missingResponse.armed() && !missingResponse.reviewRequired());
    assert(Wire.sent.size() == 13);

    LiveDosing partialPair;
    now = firstDispense(partialPair);
    missingEc(partialPair, now + 1);
    service(partialPair, now + 400);
    assert(Wire.sent.size() == 11 && Wire.sent.back().address == 4 && command(10) == "D,?");
    reply(1, "?D,1.00,0");
    service(partialPair, now + 800);
    assert(!partialPair.armed() && partialPair.reviewRequired());
    assert(Wire.sent.size() == 13 && command(11) == "X" && command(12) == "X");
    LiveDosing partialJournal;
    partialJournal.begin(now + 801);
    partialJournal.status(false);
    assert(partialJournal.reviewRequired());
    assert(Serial.output.find("reserved mask=3 confirmed mask=1") != std::string::npos);

    LiveDosing uncertainPair;
    now = firstDispense(uncertainPair);
    service(uncertainPair, now + 400);
    reply(254);
    missingEc(uncertainPair, now + 800);
    missingEc(uncertainPair, now + 2400);
    assert(!uncertainPair.armed() && uncertainPair.reviewRequired());

    LiveDosing sensorInterrupted;
    now = firstDispense(sensorInterrupted);
    const WaterReadings phMissing{{}, {300.f, ReadStatus::Ready, now},
                                  {20.f, ReadStatus::Ready, now}};
    sensorInterrupted.service(phMissing, nftLettucePolicy(), true, now + 1);
    assert(!sensorInterrupted.armed() && sensorInterrupted.reviewRequired());
    assert(Wire.sent.size() == 12 && command(10) == "X" && command(11) == "X");
    assert(Serial.output.find("pH=missing EC=valid water-temperature=valid") != std::string::npos);
    std::cout << "Live dosing: EC wait, partial delivery review, and pump reply handling PASS\n";
}
