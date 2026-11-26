#include "dose_journal_nvs.h"
#include <nvs.h>

namespace hydro {
namespace {
constexpr char snapshotKey[] = "journal";
}

NvsDoseJournalBlob::NvsDoseJournalBlob(DoseJournalArea area)
    : namespaceName_(area == DoseJournalArea::Diagnostic ? "hydro-dose-lab" : "hydro-dose") {}

JournalRead NvsDoseJournalBlob::read(uint8_t *bytes, size_t size) {
    nvs_handle_t handle;
    const auto opened = nvs_open(namespaceName_, NVS_READONLY, &handle);
    if (opened == ESP_ERR_NVS_NOT_FOUND) return JournalRead::Missing;
    if (opened != ESP_OK) return JournalRead::Error;

    size_t length = size;
    const auto result = nvs_get_blob(handle, snapshotKey, bytes, &length);
    nvs_close(handle);
    if (result == ESP_ERR_NVS_NOT_FOUND) return JournalRead::Missing;
    return result == ESP_OK && length == size ? JournalRead::Loaded : JournalRead::Error;
}

bool NvsDoseJournalBlob::commit(const uint8_t *bytes, size_t size) {
    nvs_handle_t handle;
    if (nvs_open(namespaceName_, NVS_READWRITE, &handle) != ESP_OK) return false;
    const bool committed = nvs_set_blob(handle, snapshotKey, bytes, size) == ESP_OK &&
                           nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return committed;
}
}
