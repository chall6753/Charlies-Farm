#pragma once
#include "dose_journal_store.h"

namespace hydro {
enum class FakePumpStart { Accepted, Rejected, ReplyLost };
enum class FakePumpDelivery { Pending, CompleteIdle, ReplyLost };
enum class DoseRequestResult { Blocked, Started, ReviewRequired, StorageFault };

// Host simulation port. Fake pumps preserve their state across controller boots.
class FakePumpPort {
public:
    virtual ~FakePumpPort() = default;
    virtual bool idle(uint8_t address) const = 0;
    virtual FakePumpStart start(uint8_t address, unsigned ml, uint32_t now) = 0;
    virtual FakePumpDelivery delivery(uint8_t address) const = 0;
    virtual void stop(uint8_t address) = 0;
};

// Drives the host model with simulated time. The scheduled ESP32 application
// does not instantiate this executor or provide a pump port.
class DosingExecutor {
public:
    static constexpr uint32_t completionTimeoutMs = 10000; // Fake-pump test budget.
    DosingExecutor(DoseJournal &journal, DoseJournalStore &store, FakePumpPort &pumps, uint32_t bootMs)
        : journal_(journal), store_(store), storageHealthy_(store.load(journal)),
          simulation_(journal, bootMs), pumps_(pumps) {
        static_assert(!dosingEnabled, "Automatic dosing must remain disabled");
        if (phase() == DosePhase::Review || phase() == DosePhase::StorageFault) stopLastPlan();
    }

    DosePhase phase() const { return storageHealthy_ ? simulation_.phase() : DosePhase::StorageFault; }

    // The reservation is recorded before either start. Both requests use the
    // same simulated tick, with each reply checked before proceeding.
    DoseRequestResult requestNutrients(const WaterReadings &water, const DosingPolicy &policy,
                                       uint32_t now, unsigned remainingBudgetMl) {
        if (!storageHealthy_) return DoseRequestResult::StorageFault;
        if (phase() == DosePhase::Review || phase() == DosePhase::Dispensing) return DoseRequestResult::Blocked;
        if (journal_.history.size() >= DoseJournalStore::maxEntries) return DoseRequestResult::Blocked;
        const unsigned ready = pumpsIdle(nutrientPairMask) ? nutrientPairMask : 0;
        const auto plan = simulation_.requestNutrients(water, policy, now, ready, remainingBudgetMl);
        return startReserved(plan, now);
    }

    DoseRequestResult requestPhDown(const WaterReadings &water, const DosingPolicy &policy,
                                   uint32_t now, unsigned remainingBudgetMl) {
        if (!storageHealthy_) return DoseRequestResult::StorageFault;
        if (phase() == DosePhase::Review || phase() == DosePhase::Dispensing ||
            journal_.history.size() >= DoseJournalStore::maxEntries) return DoseRequestResult::Blocked;
        const unsigned ready = pumpsIdle(phDownMask) ? phDownMask : 0;
        return startReserved(simulation_.requestPhDown(water, policy, now, ready, remainingBudgetMl), now);
    }

    // Poll only unconfirmed pumps. Preserve any completed delivery observed in
    // the same tick as a lost reply from its partner.
    void service(uint32_t now) {
        if (phase() != DosePhase::Dispensing) return;
        if (now - startedAt_ >= completionTimeoutMs) {
            fail(0, now);
            return;
        }
        unsigned completed = 0;
        bool replyLost = false;
        for (unsigned pump = 0; pump < dosePumpAddresses.size(); ++pump) {
            if (!(simulation_.pendingMask() & dosePumpBit(pump))) continue;
            const auto result = pumps_.delivery(dosePumpAddresses[pump]);
            if (result == FakePumpDelivery::CompleteIdle) completed |= dosePumpBit(pump);
            if (result == FakePumpDelivery::ReplyLost) replyLost = true;
        }
        if (replyLost) {
            fail(completed, now);
            return;
        }
        if (completed) {
            simulation_.report(completed, false, now);
            if (!saveJournal()) stopLastPlan();
        }
    }

    // A stop request alone does not establish idle. The reserved pumps must report
    // idle before operator review can begin a fresh mixing interval.
    bool acknowledgeReview(uint32_t now) {
        if (phase() != DosePhase::Review || !pumpsIdle(lastPlanMask())) return false;
        simulation_.acknowledgeReview(now);
        return saveJournal();
    }

private:
    DoseRequestResult startReserved(const DosePlan &plan, uint32_t now) {
        const auto mask = planMask(plan);
        if (!mask) return DoseRequestResult::Blocked;
        // The entire correction is durable before any pump receives a start.
        if (!saveJournal()) return DoseRequestResult::StorageFault;
        startedAt_ = now;
        for (unsigned pump = 0; pump < plan.ml.size(); ++pump) {
            if (!(mask & dosePumpBit(pump))) continue;
            if (pumps_.start(dosePumpAddresses[pump], plan.ml[pump], now) != FakePumpStart::Accepted) {
                fail(0, now);
                return storageHealthy_ ? DoseRequestResult::ReviewRequired : DoseRequestResult::StorageFault;
            }
        }
        return DoseRequestResult::Started;
    }

    unsigned lastPlanMask() const {
        return journal_.history.empty() ? nutrientPairMask : planMask(journal_.history.back().reserved);
    }

    bool pumpsIdle(unsigned mask) const {
        for (unsigned pump = 0; pump < dosePumpAddresses.size(); ++pump)
            if ((mask & dosePumpBit(pump)) && !pumps_.idle(dosePumpAddresses[pump])) return false;
        return mask != 0;
    }

    void stopLastPlan() {
        const auto mask = lastPlanMask();
        for (unsigned pump = 0; pump < dosePumpAddresses.size(); ++pump)
            if (mask & dosePumpBit(pump)) pumps_.stop(dosePumpAddresses[pump]);
    }

    void fail(unsigned completed, uint32_t now) {
        simulation_.report(completed, true, now);
        stopLastPlan();
        saveJournal();
    }

    bool saveJournal() {
        storageHealthy_ = store_.save(journal_);
        return storageHealthy_;
    }

    DoseJournal &journal_;
    DoseJournalStore &store_;
    bool storageHealthy_;
    DosingSimulation simulation_;
    FakePumpPort &pumps_;
    uint32_t startedAt_ = 0;
};
}
