#include "dosing_executor.h"
#include <cassert>
#include <iostream>
#include <algorithm>

using namespace hydro;

namespace {
constexpr uint8_t addressA = 0x04;
constexpr uint8_t addressB = 0x03;

struct PowerCut {};

class FakeFlash final : public DoseJournalBlob {
public:
    bool failCommit = false;
    bool cutAfterCommit = false;
    std::vector<uint8_t> stored;

    JournalRead read(uint8_t *bytes, size_t size) override {
        if (stored.empty()) return JournalRead::Missing;
        if (stored.size() != size) return JournalRead::Error;
        std::copy(stored.begin(), stored.end(), bytes);
        return JournalRead::Loaded;
    }
    bool commit(const uint8_t *bytes, size_t size) override {
        if (failCommit) return false;
        stored.assign(bytes, bytes + size);
        if (cutAfterCommit) throw PowerCut{};
        return true;
    }
};

class FakePumps final : public FakePumpPort {
public:
    struct Pump {
        FakePumpStart startReply = FakePumpStart::Accepted;
        FakePumpDelivery deliveryReply = FakePumpDelivery::Pending;
        bool running = false;
        bool ignoreStop = false;
    };
    struct Start { uint8_t address; unsigned ml; uint32_t at; };
    explicit FakePumps(DoseJournalStore &store) : store_(store) {}

    Pump a, b;
    std::vector<Start> starts;
    std::vector<uint8_t> stops;
    bool cutAfterAStarts = false;

    bool idle(uint8_t address) const override { return !pump(address).running; }
    FakePumpStart start(uint8_t address, unsigned ml, uint32_t now) override {
        DoseJournal durable;
        assert(store_.load(durable) && !durable.history.empty());
        const auto &reservation = durable.history.back().reserved.ml;
        assert(reservation[nutrientA] == 1 && reservation[nutrientB] == 1);
        assert(reservation[phDownPump] == 0);
        auto &selected = pump(address);
        starts.push_back({address, ml, now});
        // A pump can start even when the caller never receives its reply.
        selected.running = selected.startReply != FakePumpStart::Rejected;
        selected.deliveryReply = FakePumpDelivery::Pending;
        if (address == addressA && cutAfterAStarts) throw PowerCut{};
        return selected.startReply;
    }

    FakePumpDelivery delivery(uint8_t address) const override { return pump(address).deliveryReply; }
    void stop(uint8_t address) override {
        stops.push_back(address);
        auto &selected = pump(address);
        if (!selected.ignoreStop) selected.running = false;
    }
    void finish(uint8_t address) {
        auto &selected = pump(address);
        assert(selected.running);
        selected.running = false;
        selected.deliveryReply = FakePumpDelivery::CompleteIdle;
    }

private:
    Pump &pump(uint8_t address) {
        assert(address == addressA || address == addressB);
        return address == addressA ? a : b;
    }
    const Pump &pump(uint8_t address) const {
        assert(address == addressA || address == addressB);
        return address == addressA ? a : b;
    }
    DoseJournalStore &store_;
};

struct Bench {
    // Even a nonzero example allowance on pump 3 cannot dispatch a pH dose.
    DoseJournal journal{{}, {2, 2, 1}};
    FakeFlash flash;
    DoseJournalStore store{flash};
    FakePumps pumps{store};
    DosingPolicy policy;

    Bench() {
        policy.ecUnitsConfirmed = true;
        assert(store.save(journal)); // Explicitly provision an empty snapshot for the test.
    }

    DoseRequestResult request(DosingExecutor &executor, uint32_t now, uint32_t sampledAt) {
        const WaterReadings low{{5, ReadStatus::Ready, sampledAt},
                                {900, ReadStatus::Ready, sampledAt},
                                {21, ReadStatus::Ready, sampledAt}};
        return executor.requestNutrients(low, policy, now, 2);
    }
};

void pairedDoseAndMixing() {
    Bench bench;
    DosingExecutor executor(bench.journal, bench.store, bench.pumps, 0);
    assert(bench.request(executor, 10, 10) == DoseRequestResult::Started);
    const auto &starts = bench.pumps.starts;
    assert(starts.size() == 2);
    assert(starts[0].address == addressA && starts[1].address == addressB);
    assert(starts[0].ml == 1 && starts[1].ml == 1);
    assert(starts[0].at == 10 && starts[1].at == 10);
    assert(bench.pumps.a.running && bench.pumps.b.running);
    assert(bench.request(executor, 11, 11) == DoseRequestResult::Blocked);
    bench.pumps.finish(addressA);
    executor.service(100);
    assert(executor.phase() == DosePhase::Dispensing);
    assert(bench.journal.history.back().confirmedMask == dosePumpBit(nutrientA));
    bench.pumps.finish(addressB);
    executor.service(200);
    assert(executor.phase() == DosePhase::Mixing);
    assert(bench.journal.history.back().confirmedMask == nutrientPairMask);
    const auto end = 200 + DosingSimulation::mixMs;
    assert(bench.request(executor, end - 1, end - 1) == DoseRequestResult::Blocked);
    assert(bench.request(executor, end, end - 1) == DoseRequestResult::Blocked);
    assert(starts.size() == 2);
    assert(bench.request(executor, end, end) == DoseRequestResult::Started);
    assert(starts.size() == 4 && bench.pumps.stops.empty());
}

void failedOrLostBStart(FakePumpStart reply) {
    Bench bench;
    bench.pumps.b.startReply = reply;
    bench.pumps.b.ignoreStop = reply == FakePumpStart::ReplyLost;
    DosingExecutor executor(bench.journal, bench.store, bench.pumps, 0);
    assert(bench.request(executor, 10, 10) == DoseRequestResult::ReviewRequired);
    assert(bench.pumps.starts.size() == 2);
    assert((bench.pumps.stops == std::vector<uint8_t>{addressA, addressB}));
    assert(!bench.pumps.a.running);
    assert(executor.phase() == DosePhase::Review);
    assert(bench.journal.history.back().confirmedMask == 0);
    assert(bench.journal.reservedMl(nutrientA) == 1 && bench.journal.reservedMl(nutrientB) == 1);
    assert(bench.request(executor, 20, 20) == DoseRequestResult::Blocked);
    if (reply == FakePumpStart::ReplyLost) {
        assert(bench.pumps.b.running && !executor.acknowledgeReview(20));
        bench.pumps.finish(addressB);
    }
    assert(executor.acknowledgeReview(30));
    assert(bench.request(executor, 30 + DosingSimulation::mixMs - 1,
                         30 + DosingSimulation::mixMs - 1) == DoseRequestResult::Blocked);
    assert(bench.pumps.starts.size() == 2);
}

void lostCompletionAndTimeout() {
    for (const auto failure : {FakePumpDelivery::ReplyLost, FakePumpDelivery::Pending}) {
        Bench bench;
        DosingExecutor executor(bench.journal, bench.store, bench.pumps, 0);
        assert(bench.request(executor, 10, 10) == DoseRequestResult::Started);
        bench.pumps.finish(addressA);
        bench.pumps.b.deliveryReply = failure;
        executor.service(20);
        if (failure == FakePumpDelivery::Pending) {
            assert(executor.phase() == DosePhase::Dispensing);
            executor.service(10 + DosingExecutor::completionTimeoutMs);
        }
        assert(executor.phase() == DosePhase::Review);
        assert(bench.journal.history.back().confirmedMask == dosePumpBit(nutrientA));
        assert(!bench.pumps.b.running && bench.pumps.starts.size() == 2);
    }
}

enum class CutPoint { BeforeStart, AfterAStarts, AfterAFinishes };

void restartFromFlash(CutPoint point, size_t expectedStarts, unsigned expectedConfirmed) {
    Bench bench;
    bool cut = false;
    try {
        DosingExecutor executor(bench.journal, bench.store, bench.pumps, 0);
        bench.flash.cutAfterCommit = point == CutPoint::BeforeStart;
        bench.pumps.cutAfterAStarts = point == CutPoint::AfterAStarts;
        assert(bench.request(executor, 10, 10) == DoseRequestResult::Started);
        assert(point == CutPoint::AfterAFinishes);
        bench.pumps.finish(addressA);
        bench.flash.cutAfterCommit = true;
        executor.service(20);
    } catch (const PowerCut &) {
        cut = true;
    }
    assert(cut && bench.pumps.starts.size() == expectedStarts);
    assert(bench.pumps.stops.empty()); // A power cut prevents orderly shutdown.
    bench.flash.cutAfterCommit = bench.pumps.cutAfterAStarts = false;
    // Recreate the journal and executor from durable bytes, as on a cold boot.
    DoseJournal restored{{}, bench.journal.limitsMl};
    DoseJournalStore bootStore(bench.flash);
    DosingExecutor restarted(restored, bootStore, bench.pumps, 0);
    assert(restarted.phase() == DosePhase::Review);
    assert(!bench.pumps.a.running && !bench.pumps.b.running && bench.pumps.starts.size() == expectedStarts);
    assert((bench.pumps.stops == std::vector<uint8_t>{addressA, addressB}));
    assert(restored.history.size() == 1 && restored.history.back().confirmedMask == expectedConfirmed);
    assert(restored.reservedMl(nutrientA) == 1 && restored.reservedMl(nutrientB) == 1);
    assert(bench.request(restarted, 30, 30) == DoseRequestResult::Blocked);
    assert(restarted.acknowledgeReview(40));
    DoseJournal reviewedSnapshot;
    assert(bootStore.load(reviewedSnapshot) && reviewedSnapshot.history.back().reviewed);
    const auto end = 40 + DosingSimulation::mixMs;
    assert(bench.request(restarted, end - 1, end - 1) == DoseRequestResult::Blocked);
    assert(bench.request(restarted, end, end - 1) == DoseRequestResult::Blocked);
    assert(bench.request(restarted, end, end) == DoseRequestResult::Started);
    assert(bench.pumps.starts.size() == expectedStarts + 2);
}

void storageFaultsBlockDosing() {
    Bench bench;
    DosingExecutor executor(bench.journal, bench.store, bench.pumps, 0);
    bench.flash.failCommit = true;
    assert(bench.request(executor, 10, 10) == DoseRequestResult::StorageFault);
    assert(bench.pumps.starts.empty() && executor.phase() == DosePhase::StorageFault);
    bench.flash.failCommit = false;
    assert(bench.request(executor, 20, 20) == DoseRequestResult::StorageFault);

    DoseJournal restored{{}, bench.journal.limitsMl};
    assert(bench.store.load(restored) && restored.history.empty());
    bench.flash.stored.back() ^= 1;
    DosingExecutor corrupted(restored, bench.store, bench.pumps, 0);
    assert(bench.request(corrupted, 10, 10) == DoseRequestResult::StorageFault);
    bench.flash.stored.clear();
    DosingExecutor missing(restored, bench.store, bench.pumps, 0);
    assert(bench.request(missing, 10, 10) == DoseRequestResult::StorageFault);
    assert(bench.pumps.starts.empty());
}

void failedCompletionCommitKeepsOriginalReservation() {
    Bench bench;
    DosingExecutor executor(bench.journal, bench.store, bench.pumps, 0);
    assert(bench.request(executor, 10, 10) == DoseRequestResult::Started);
    bench.pumps.finish(addressA);
    bench.flash.failCommit = true;
    executor.service(20);
    assert(executor.phase() == DosePhase::StorageFault);
    assert(!bench.pumps.b.running && !executor.acknowledgeReview(30));

    DoseJournal restored{{}, bench.journal.limitsMl};
    DosingExecutor restarted(restored, bench.store, bench.pumps, 0);
    assert(restarted.phase() == DosePhase::Review);
    assert(restored.history.back().confirmedMask == 0);
    assert(restored.reservedMl(nutrientA) == 1 && restored.reservedMl(nutrientB) == 1);
    assert(!restarted.acknowledgeReview(40)); // A failed review write cannot clear the lock.
    assert(restarted.phase() == DosePhase::StorageFault);
    assert(bench.pumps.starts.size() == 2);
}
}

int main() {
    FakeFlash flash;
    flash.stored = {'D','J',2,2,3,48}; // v2 confirmed A+B, then pH Down
    flash.stored.resize(68);
    for (unsigned i = 0; i < 4; ++i) flash.stored.push_back(static_cast<uint8_t>(0x9b3f6a76u >> (8*i)));
    DoseJournalStore store(flash);
    DoseJournal old;
    assert(store.load(old) && old.history.size() == 2);
    assert(old.history[0].sequence == 1 && old.history[0].confirmedMask == 3);
    assert(old.history[1].sequence == 2 && old.history[1].confirmedMask == 4 && !old.history[1].startedLocal);
    old.history[1].startedLocal = 1796120000;
    assert(store.save(old));
    DoseJournal restored;
    assert(store.load(restored) && restored.history[1].startedLocal == 1796120000 && restored.history[1].sequence == 2);
    pairedDoseAndMixing();
    failedOrLostBStart(FakePumpStart::Rejected);
    failedOrLostBStart(FakePumpStart::ReplyLost);
    lostCompletionAndTimeout();
    restartFromFlash(CutPoint::BeforeStart, 0, 0);
    restartFromFlash(CutPoint::AfterAStarts, 1, 0);
    restartFromFlash(CutPoint::AfterAFinishes, 2, dosePumpBit(nutrientA));
    storageFaultsBlockDosing();
    failedCompletionCommitKeepsOriginalReservation();
    std::cout << "Fake pump executor: paired doses, mixing, lost replies, durable power-loss recovery PASS\n";
}
