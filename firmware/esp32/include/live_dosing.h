#pragma once
#include <climits>
#include <memory>
#include "dose_journal_nvs.h"
#include "pump_preflight_io.h"

namespace hydro {
/// Called only by the control loop. Each I2C reply wait returns to the loop.
class LiveDosing {
public:
    LiveDosing() { journal_.limitsMl.fill(UINT_MAX); }
    // Repeat the latest correction and sweep older records after Wi-Fi outages.
    void historyReport(char (&wire)[40], uint32_t now) const {
        if (!healthy_ || journal_.history.empty()) return;
        const size_t count = journal_.history.size();
        const uint32_t slot = now / 2000;
        const auto &event = journal_.history[count - 1 - (slot % 2 ? (slot / 2) % count : 0)];
        if (event.confirmedMask)
            snprintf(wire, sizeof wire, "%u,%u,%u,%u", static_cast<unsigned>(event.sequence),
                     static_cast<unsigned>(event.startedLocal), event.confirmedMask, correctionMl);
    }
    bool idle() const { return stage_ == Stage::Idle; }
    bool canChangeRules() const { return idle(); }
    const char *stopReason() const { return stopReason_; }
    bool armed() const { return armed_; }
    bool waitingForEc() const { return armed_ && waitingForEc_; }
    bool busy() const { return armed_ || stage_ != Stage::Idle; }
    void begin(uint32_t now) {
        healthy_ = store_.load(journal_);
        if (!healthy_) return;
        plan_.reset(new DosingSimulation(journal_, now));
        if (plan_->phase() == DosePhase::Review) stopReserved();
    }

    void initialize(uint32_t now) {
        if (busy()) return;
        if (store_.initializeEmpty() == JournalInit::Initialized) {
            begin(now);
            Serial.println(healthy_ ? "Dose journal initialized; dosing disarmed" : "Dose journal load failed");
        } else {
            Serial.println("Dose journal already exists or cannot be initialized");
        }
    }

    bool canArm(bool safe) const {
        return safe && !busy() && healthy_ && plan_->phase() != DosePhase::Review;
    }

    bool reviewRequired() const { return healthy_ && plan_->phase() == DosePhase::Review; }

    bool arm(bool safe, uint32_t now) {
        if (!canArm(safe)) {
            Serial.println("Dose arm rejected; verify journal, fresh readings, and active outlet automation");
            return false;
        }
        checkedAt_ = now;
        stopReason_ = nullptr;
        armed_ = true;
        Serial.println("Dosing armed; keep water circulating and probes submerged");
        Serial.println("First fresh correction check in five minutes");
        return true;
    }

    void review(bool busReady) {
        if (!busReady || busy() || !healthy_ || plan_->phase() != DosePhase::Review) {
            Serial.println("Dose review unavailable");
            return;
        }
        check_.start();
        stage_ = Stage::ReviewCheck;
    }

    void status(bool safe) const {
        Serial.printf("Dosing armed=%u journal=%u ready=%u; %s\n",
            armed_, healthy_, safe, healthy_ ? plan_->status() : "journal unavailable");
        if (waitingForEc()) Serial.println("Waiting for EC");
        if (reviewRequired() && !journal_.history.empty()) {
            const auto &event = journal_.history.back();
            Serial.printf("Dose review reserved mask=%u confirmed mask=%u (A=1 B=2 pH Down=4)\n",
                planMask(event.reserved), event.confirmedMask);
        }
    }

    void disarm(uint32_t now, const char *reason = "manual-stop") {
        if (armed_) stopReason_ = reason;
        armed_ = false;
        waitingForEc_ = false;
        if (healthy_ && plan_->phase() == DosePhase::Dispensing) {
            stopReserved();
            plan_->report(0, true, now);
            save();
            Serial.println("Dose stopped with uncertain delivery; inspect before DOSE REVIEW");
        }
        stage_ = Stage::Idle;
        check_ = PumpPreflight{};
    }

    void service(const WaterReadings &water, const DosingPolicy &policy, bool safe, uint32_t now, const char *fault = "operating-condition", uint32_t localEpoch = 0) {
        if (stage_ == Stage::ReviewCheck) {
            check_.service(bus_, now);
            if (check_.busy()) return;
            stage_ = Stage::Idle;
            if (!pumpsReady()) {
                Serial.println("Dose review rejected; all pumps must report idle");
                return;
            }
            plan_->acknowledgeReview(now);
            if (save()) Serial.println("Dose review recorded; dosing disarmed");
            return;
        }
        if (!armed_) return;
        if (!safe || !healthy_) {
            disarm(now, healthy_ ? fault : "journal");
            Serial.println("Dosing disarmed: operating condition lost");
            return;
        }
        const auto preview = evaluateDosing(water, now, policy);
        const bool ecUnavailable = preview.ecQuality != Quality::Valid &&
            preview.phQuality == Quality::Valid && preview.temperatureQuality == Quality::Valid;
        if (ecUnavailable) waitingForEc_ = true;
        if (stage_ == Stage::Idle) {
            const uint32_t elapsed = now - checkedAt_;
            if (elapsed < doseIntervalMs ||
                now - water.ph.sampledAtMs > elapsed - doseIntervalMs ||
                now - water.ec.sampledAtMs > elapsed - doseIntervalMs ||
                now - water.temperature.sampledAtMs > elapsed - doseIntervalMs) return;
            if (!readingsValid(preview)) return;
            waitingForEc_ = false;
            checkedAt_ = now;
            if (preview.phReason == DecisionReason::LowPhAttention ||
                (!preview.nutrients && preview.ph != PhSuggestion::Lower)) return;
            check_.start();
            stage_ = Stage::Preflight;
            return;
        }
        if (stage_ == Stage::Preflight) {
            check_.service(bus_, now);
            if (check_.busy()) return;
            if (!pumpsReady()) {
                disarm(now, "pump-preflight");
                Serial.println("Dosing disarmed: pump preflight failed");
                return;
            }
            stage_ = Stage::Idle;
            if (waitingForEc_ || !readingsValid(preview) || preview.phReason == DecisionReason::LowPhAttention) return;
            const auto selected = preview.nutrients ?
                plan_->requestNutrients(water, policy, now, nutrientPairMask, UINT_MAX) :
                plan_->requestPhDown(water, policy, now, phDownMask, UINT_MAX);
            mask_ = planMask(selected);
            if (!mask_) return;
            journal_.history.back().startedLocal = localEpoch;
            // The journal is a bounded history, with no daily volume cap.
            if (journal_.history.size() > DoseJournalStore::maxEntries) journal_.history.erase(journal_.history.begin());
            if (!save()) { disarm(now, "journal"); return; }
            startedAt_ = now;
            pendingStarts_ = mask_;
            blockRemainingStarts_ = false;
            startNext(now);
            return;
        }
        if (now - startedAt_ >= 15000) {
            Serial.println("Dosing stopped: delivery timeout");
            disarm(now, "delivery-timeout");
            return;
        }
        if (ecUnavailable) {
            if (!blockRemainingStarts_)
                Serial.println("EC unavailable during delivery; checking pumps already commanded");
            blockRemainingStarts_ = true;
        } else if (!readingsValid(preview)) {
            Serial.printf("Dosing stopped: water reading unavailable during delivery; pH=%s EC=%s water-temperature=%s\n",
                qualityName(preview.phQuality), qualityName(preview.ecQuality),
                qualityName(preview.temperatureQuality));
            disarm(now, "water-reading");
            return;
        }
        if (now - readAt_ < replyDelayMs_) return;
        char text[32]{};
        const int reply = bus_.readReply(address(), text);
        if (reply == PumpPreflightWire::processing && now - commandAt_ < pumpReplyTimeoutMs) {
            // Poll the existing reply. Never retransmit a dispense command.
            readAt_ = now;
            replyDelayMs_ = pumpReplyRetryMs;
            return;
        }
        if (reply != PumpPreflightWire::accepted) {
            Serial.printf("Dosing pump 0x%02X %s reply code %d\n",
                static_cast<unsigned>(address()), stage_ == Stage::StartReply ? "dispense" : "status", reply);
            disarm(now, "pump-reply");
            return;
        }
        if (stage_ == Stage::StartReply) {
            if (pendingStarts_ && !blockRemainingStarts_) startNext(now);
            else queryNext(now);
        } else {
            const auto state = pumpStatus(text);
            if (state == PumpStatus::Unknown || strtod(text + 3, nullptr) != correctionMl) {
                Serial.printf("Dosing pump 0x%02X unexpected status: %s\n", static_cast<unsigned>(address()), text);
                disarm(now, "pump-status");
                return;
            }
            if (state == PumpStatus::Idle) {
                plan_->report(dosePumpBit(pump_), false, now);
                if (!save()) {
                    stopReserved();
                    disarm(now, "journal");
                    return;
                }
                if (plan_->phase() == DosePhase::Mixing) {
                    checkedAt_ = now;
                    stage_ = Stage::Idle;
                    Serial.println("Pump reports complete; five-minute mixing wait started");
                    return;
                }
            }
            queryNext(now);
        }
    }

private:
    static constexpr uint32_t pumpReplyRetryMs = 100, pumpReplyTimeoutMs = 2000;
    enum class Stage { Idle, ReviewCheck, Preflight, StartReply, StatusReply };
    static bool readingsValid(const DosingPreview &r) {
        return r.phQuality == Quality::Valid && r.ecQuality == Quality::Valid &&
               r.temperatureQuality == Quality::Valid;
    }
    bool pumpsReady() const {
        for (unsigned i = 0; i < dosePumpAddresses.size(); ++i)
            if (check_.result(i) != PumpCheck::Ready) return false;
        return true;
    }
    bool save() {
        healthy_ = store_.save(journal_);
        if (!healthy_) Serial.println("Dose journal write failed");
        return healthy_;
    }
    void stopReserved() {
        if (journal_.history.empty()) return;
        const unsigned mask = planMask(journal_.history.back().reserved);
        for (unsigned i = 0; i < dosePumpAddresses.size(); ++i)
            if (mask & dosePumpBit(i)) bus_.send(dosePumpAddresses[i], "X");
    }
    uint8_t address() const { return dosePumpAddresses[pump_]; }
    void startNext(uint32_t now) {
        for (pump_ = 0; !(pendingStarts_ & dosePumpBit(pump_)); ++pump_) {}
        pendingStarts_ &= ~dosePumpBit(pump_);
        sendPumpCommand("D,1", Stage::StartReply, now);
    }
    void queryNext(uint32_t now) {
        const unsigned pending = plan_->pendingMask() & ~pendingStarts_;
        for (unsigned offset = 1; offset <= dosePumpAddresses.size(); ++offset) {
            const unsigned candidate = (pump_ + offset) % dosePumpAddresses.size();
            if (!(pending & dosePumpBit(candidate))) continue;
            pump_ = candidate;
            sendPumpCommand("D,?", Stage::StatusReply, now);
            return;
        }
        if (pendingStarts_) Serial.println("Nutrient pair incomplete: EC unavailable before second pump start");
        disarm(now, pendingStarts_ ? "partial-pair" : "pump-status");
    }

    void sendPumpCommand(const char *command, Stage replyStage, uint32_t now) {
        if (!bus_.send(address(), command)) {
            Serial.printf("Dosing pump 0x%02X command write failed: %s\n", static_cast<unsigned>(address()), command);
            disarm(now, "pump-write");
            return;
        }
        commandAt_ = readAt_ = now;
        replyDelayMs_ = PumpPreflight::responseMs;
        stage_ = replyStage;
    }

    NvsDoseJournalBlob blob_;
    DoseJournalStore store_{blob_};
    DoseJournal journal_;
    std::unique_ptr<DosingSimulation> plan_;
    PumpPreflightWire bus_;
    PumpPreflight check_;
    Stage stage_ = Stage::Idle;
    bool armed_ = false, healthy_ = false;
    bool waitingForEc_ = false, blockRemainingStarts_ = false;
    const char *stopReason_ = "startup";
    unsigned mask_ = 0, pump_ = 0, pendingStarts_ = 0;
    uint32_t checkedAt_ = 0, commandAt_ = 0, startedAt_ = 0;
    uint32_t readAt_ = 0, replyDelayMs_ = 0;
};
} // namespace hydro
