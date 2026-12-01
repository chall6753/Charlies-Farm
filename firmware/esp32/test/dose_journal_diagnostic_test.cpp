#include <algorithm>
#include <cassert>
#include <iostream>
#include <map>
#include "../src/dose_journal_nvs.cpp"
#include "../src/dose_journal_diagnostic.cpp"

FakePumpSerial Serial;
void delay(uint32_t) {}

namespace {
const std::string lab = "hydro-dose-lab", operational = "hydro-dose";
std::map<std::string, std::vector<uint8_t>> flash;
std::string active;
std::vector<uint8_t> pending;
bool readOnly = false, failCommit = false;
unsigned commits = 0;

void sendLine(const std::string &line) {
    Serial.output.clear();
    Serial.input.insert(Serial.input.end(), line.begin(), line.end());
    const std::string ending = "\r\n";
    Serial.input.insert(Serial.input.end(), ending.begin(), ending.end());
    while (Serial.available()) loop();
    assert(active.empty());
}

bool printed(const char *message) { return Serial.output.find(message) != std::string::npos; }
}

// Separate staged writes from the durable blobs. Closing after a failed commit
// drops the staged data, while the next controller boot sees committed bytes.
esp_err_t nvs_open(const char *name, nvs_open_mode_t mode, nvs_handle_t *handle) {
    assert(active.empty() && (name == lab || name == operational));
    if (mode == NVS_READONLY && !flash.count(name)) return ESP_ERR_NVS_NOT_FOUND;
    active = name;
    readOnly = mode == NVS_READONLY;
    *handle = 1;
    return ESP_OK;
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *bytes, size_t *size) {
    assert(handle == 1 && readOnly && std::string(key) == "journal");
    const auto &saved = flash.at(active);
    if (saved.size() > *size) return ESP_ERR_NVS_INVALID_LENGTH;
    std::copy(saved.begin(), saved.end(), static_cast<uint8_t *>(bytes));
    *size = saved.size();
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *bytes, size_t size) {
    assert(handle == 1 && !readOnly && std::string(key) == "journal");
    const auto *begin = static_cast<const uint8_t *>(bytes);
    pending.assign(begin, begin + size);
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle) {
    assert(handle == 1 && !readOnly && !pending.empty());
    if (failCommit) return ESP_FAIL;
    flash[active] = pending;
    ++commits;
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle) {
    assert(handle == 1 && !active.empty());
    active.clear();
    pending.clear();
}

int main() {
    hydro::NvsDoseJournalBlob liveBlob;
    hydro::DoseJournalStore liveStore(liveBlob);
    assert(liveStore.initializeEmpty() == hydro::JournalInit::Initialized);
    const auto liveBytes = flash.at(operational);
    const auto liveCommits = commits;
    setup();
    assert(printed("Automatic dosing disabled") && !flash.count(lab));
    sendLine("STATUS");
    assert(printed("missing or unreadable") && commits == liveCommits);
    sendLine("SIMULATE");
    assert(printed("missing or unreadable") && commits == liveCommits);

    failCommit = true;
    sendLine("INIT");
    assert(printed("initialization failed") && !flash.count(lab));
    failCommit = false;
    sendLine("INIT");
    assert(printed("Empty diagnostic journal committed."));
    sendLine("STATUS");
    assert(printed("Entries=0 | Reserved A=0 mL B=0 mL"));
    assert(commits == liveCommits + 1);
    sendLine("RECOVER");
    assert(printed("Idle") && commits == liveCommits + 1);

    failCommit = true;
    sendLine("SIMULATE");
    assert(printed("commit failed") && commits == liveCommits + 1);
    sendLine("STATUS");
    assert(printed("Entries=0"));
    failCommit = false;
    sendLine("SIMULATE");
    assert(printed("Simulated interrupted pair committed."));
    const auto simulatedBytes = flash.at(lab);
    const auto simulatedCommits = commits;
    setup(); // Only the committed fake flash survives conceptually.
    sendLine("STATUS");
    assert(printed("Entries=1 | Reserved A=1 mL B=1 mL"));
    assert(printed("A=yes B=no | Reviewed=no"));
    sendLine("RECOVER");
    assert(printed("Delivery uncertain - review required"));
    sendLine("INIT");
    assert(printed("already exists"));
    sendLine("SIMULATE");
    assert(printed("requires an empty"));
    sendLine("ARM 4");
    assert(printed("Commands:"));
    sendLine(std::string(32, 'X') + "INIT");
    assert(printed("Invalid command line."));
    assert(commits == simulatedCommits && flash.at(lab) == simulatedBytes);
    assert(flash.at(operational) == liveBytes);

    flash.at(lab).back() ^= 1;
    sendLine("RECOVER");
    assert(printed("missing or unreadable"));
    sendLine("INIT");
    assert(printed("already exists") && commits == simulatedCommits);
    flash.at(lab).resize(2);
    sendLine("INIT");
    assert(printed("initialization failed") && commits == simulatedCommits);
    std::cout << "USB journal diagnostic: initialization, cold recovery, and namespace isolation PASS\n";
}
