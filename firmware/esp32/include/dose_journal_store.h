#pragma once
#include "dosing_simulation.h"
#include <stddef.h>

namespace hydro {
enum class JournalRead { Loaded, Missing, Error };
enum class JournalInit { Initialized, AlreadyPresent, Error };

class DoseJournalBlob {
public:
    virtual ~DoseJournalBlob() = default;
    virtual JournalRead read(uint8_t *bytes, size_t size) = 0;
    // Success means the whole snapshot is committed to durable storage.
    virtual bool commit(const uint8_t *bytes, size_t size) = 0;
};

// One versioned snapshot. Entries reserve either 1 mL per nutrient pump or
// 1 mL pH Down. Limits come from boot configuration.
class DoseJournalStore {
public:
    static_assert(nutrientPairMask == 3, "Journal v1 uses confirmation bits 0 and 1");
    static constexpr size_t maxEntries = 64;
    explicit DoseJournalStore(DoseJournalBlob &blob) : blob_(blob) {}

    // Inspect the key before writing. Unreadable storage cannot be provisioned
    // through this path, even if the caller cannot decode a valid journal.
    JournalInit initializeEmpty() {
        Snapshot bytes{};
        switch (blob_.read(bytes.data(), bytes.size())) {
        case JournalRead::Loaded: return JournalInit::AlreadyPresent;
        case JournalRead::Missing:
            return save(DoseJournal{}) ? JournalInit::Initialized : JournalInit::Error;
        default: return JournalInit::Error;
        }
    }

    bool load(DoseJournal &journal) {
        Snapshot bytes{};
        auto result = blob_.read(bytes.data(), bytes.size());
        const bool legacy = result != JournalRead::Loaded;
        if (legacy) result = blob_.read(bytes.data(), sequenceOffset + 4);
        const size_t end = legacy ? sequenceOffset : checksumOffset;
        // A missing snapshot could be erased flash. Only an explicitly saved
        // empty snapshot establishes a fresh journal.
        if (result != JournalRead::Loaded || bytes[0] != 'D' || bytes[1] != 'J' ||
            (legacy ? (bytes[2] != 1 && bytes[2] != 2) : bytes[2] != 3) || bytes[3] > maxEntries || get32(bytes, end) != checksum(bytes, end)) return false;
        std::vector<DoseEvent> restored;
        const size_t count = bytes[3];
        for (size_t i = 0; i < count; ++i) {
            const uint8_t flags = bytes[headerSize + i];
            if (!validFlags(flags, bytes[2], i + 1 == count)) return false;
            DoseEvent event{};
            event.sequence = (legacy ? 1 : get32(bytes, sequenceOffset)) + i;
            event.startedLocal = legacy ? 0 : get32(bytes, timeOffset + 4*i);
            if (flags & phPlan) {
                event.reserved.ml[phDownPump] = correctionMl;
                if (flags & phConfirmed) event.confirmedMask = phDownMask;
            } else {
                event.reserved.ml[nutrientA] = correctionMl;
                event.reserved.ml[nutrientB] = correctionMl;
                event.confirmedMask = flags & nutrientPairMask;
            }
            event.reviewRequired = (flags & needsReview) != 0;
            event.reviewed = (flags & reviewed) != 0;
            restored.push_back(event);
        }
        journal.history.swap(restored);
        return true;
    }

    bool save(const DoseJournal &journal) {
        const auto count = journal.history.size();
        if (count > maxEntries) return false;
        Snapshot bytes{'D', 'J', 3, static_cast<uint8_t>(count)};
        if (count) put32(bytes, sequenceOffset, journal.history.front().sequence);
        for (size_t i = 0; i < count; ++i) {
            const auto &event = journal.history[i];
            const auto mask = planMask(event.reserved);
            if (!mask || (event.confirmedMask & ~mask)) return false;
            const bool acid = mask == phDownMask;
            put32(bytes, timeOffset + 4*i, event.startedLocal);
            const auto confirmed = acid ? phPlan | (event.confirmedMask ? phConfirmed : 0) : event.confirmedMask;
            const auto flags = static_cast<uint8_t>(confirmed |
                (event.reviewRequired ? needsReview : 0) | (event.reviewed ? reviewed : 0));
            if (!validFlags(flags, bytes[2], i + 1 == count)) return false;
            bytes[headerSize + i] = flags;
        }
        const auto crc = checksum(bytes, checksumOffset);
        for (unsigned i = 0; i < 4; ++i)
            bytes[checksumOffset + i] = static_cast<uint8_t>(crc >> (8 * i));
        return blob_.commit(bytes.data(), bytes.size());
    }

private:
    static constexpr uint8_t needsReview = 1u << 2, reviewed = 1u << 3,
                             phPlan = 1u << 4, phConfirmed = 1u << 5;
    static constexpr size_t headerSize = 4, sequenceOffset = headerSize + maxEntries,
                            timeOffset = sequenceOffset + 4, checksumOffset = timeOffset + maxEntries * 4;
    using Snapshot = std::array<uint8_t, checksumOffset + 4>;

    static bool validFlags(uint8_t flags, uint8_t version, bool last) {
        const bool acid = (flags & phPlan) != 0;
        const unsigned allowed = (acid ? phPlan | phConfirmed : nutrientPairMask) | needsReview | reviewed;
        if ((acid && version < 2) || (flags & ~allowed)) return false;
        const bool complete = acid ? (flags & phConfirmed) != 0 : (flags & nutrientPairMask) == nutrientPairMask;
        const bool hasReview = (flags & needsReview) != 0;
        const bool wasReviewed = (flags & reviewed) != 0;
        if (wasReviewed && !hasReview) return false;
        return last || wasReviewed || (complete && !hasReview);
    }

    // CRC-32/ISO-HDLC over the version, count, records and reserved padding.
    static uint32_t checksum(const Snapshot &bytes, size_t end) {
        uint32_t crc = 0xFFFFFFFFu;
        for (size_t i = 0; i < end; ++i) {
            crc ^= bytes[i];
            for (unsigned bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
        }
        return ~crc;
    }

    static uint32_t get32(const Snapshot &bytes, size_t offset) {
        uint32_t stored = 0;
        for (unsigned i = 0; i < 4; ++i)
            stored |= static_cast<uint32_t>(bytes[offset + i]) << (8 * i);
        return stored;
    }
    static void put32(Snapshot &bytes, size_t offset, uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) bytes[offset+i] = static_cast<uint8_t>(value >> (8*i));
    }

    DoseJournalBlob &blob_;
};
}
