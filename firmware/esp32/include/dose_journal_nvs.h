#pragma once
#include "dose_journal_store.h"

namespace hydro {
enum class DoseJournalArea { Operational, Diagnostic };

// Uses the Arduino core's initialized default NVS partition. Call from a
// single controller task. This adapter never erases or resets the journal.
class NvsDoseJournalBlob final : public DoseJournalBlob {
public:
    explicit NvsDoseJournalBlob(DoseJournalArea area = DoseJournalArea::Operational);
    JournalRead read(uint8_t *bytes, size_t size) override;
    bool commit(const uint8_t *bytes, size_t size) override;

private:
    const char *const namespaceName_;
};
}
