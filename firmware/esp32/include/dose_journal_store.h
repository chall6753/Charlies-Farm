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

// One versioned snapshot. Each entry represents both 1 mL reservations;
// its byte tracks confirmations and review. Limits come from boot configuration.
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
        const auto result = blob_.read(bytes.data(), bytes.size());
        // A missing snapshot could be erased flash. Only an explicitly saved
        // empty snapshot establishes a fresh journal.
        if (result != JournalRead::Loaded || bytes[0] != 'D' || bytes[1] != 'J' ||
            bytes[2] != 1 || bytes[3] > maxEntries || !checksumMatches(bytes)) return false;
        std::vector<DoseEvent> restored;
        const size_t count = bytes[3];
        for (size_t i = 0; i < count; ++i) {
            const uint8_t flags = bytes[headerSize + i];
            if (!validFlags(flags, i + 1 == count)) return false;
            DoseEvent event{};
            event.reserved.ml[nutrientA] = 1;
            event.reserved.ml[nutrientB] = 1;
            event.confirmedMask = flags & nutrientPairMask;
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
        Snapshot bytes{'D', 'J', 1, static_cast<uint8_t>(count)};
        for (size_t i = 0; i < count; ++i) {
            const auto &event = journal.history[i];
            if (event.reserved.ml[nutrientA] != 1 || event.reserved.ml[nutrientB] != 1 ||
                event.reserved.ml[unassignedPH] != 0 || (event.confirmedMask & ~nutrientPairMask)) return false;
            const auto flags = static_cast<uint8_t>(event.confirmedMask |
                (event.reviewRequired ? needsReview : 0) | (event.reviewed ? reviewed : 0));
            if (!validFlags(flags, i + 1 == count)) return false;
            bytes[headerSize + i] = flags;
        }
        const auto crc = checksum(bytes);
        for (unsigned i = 0; i < 4; ++i)
            bytes[checksumOffset + i] = static_cast<uint8_t>(crc >> (8 * i));
        return blob_.commit(bytes.data(), bytes.size());
    }

private:
    static constexpr uint8_t needsReview = 1u << 2, reviewed = 1u << 3;
    static constexpr size_t headerSize = 4, checksumOffset = headerSize + maxEntries;
    using Snapshot = std::array<uint8_t, checksumOffset + 4>;

    static bool validFlags(uint8_t flags, bool last) {
        if (flags & ~(nutrientPairMask | needsReview | reviewed)) return false;
        const bool complete = (flags & nutrientPairMask) == nutrientPairMask;
        const bool hasReview = (flags & needsReview) != 0;
        const bool wasReviewed = (flags & reviewed) != 0;
        if (wasReviewed && !hasReview) return false;
        return last || wasReviewed || (complete && !hasReview);
    }

    // CRC-32/ISO-HDLC over the version, count, records and reserved padding.
    static uint32_t checksum(const Snapshot &bytes) {
        uint32_t crc = 0xFFFFFFFFu;
        for (size_t i = 0; i < checksumOffset; ++i) {
            crc ^= bytes[i];
            for (unsigned bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
        }
        return ~crc;
    }

    static bool checksumMatches(const Snapshot &bytes) {
        uint32_t stored = 0;
        for (unsigned i = 0; i < 4; ++i)
            stored |= static_cast<uint32_t>(bytes[checksumOffset + i]) << (8 * i);
        return stored == checksum(bytes);
    }

    DoseJournalBlob &blob_;
};
}
