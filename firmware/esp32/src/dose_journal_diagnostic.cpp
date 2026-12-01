/** @brief USB console for testing the dose journal in a dedicated NVS namespace. */
#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include "dose_journal_nvs.h"

namespace {
using namespace hydro;
static_assert(!dosingEnabled, "Automatic dosing must stay disabled");
NvsDoseJournalBlob diagnosticBlob(DoseJournalArea::Diagnostic);
DoseJournalStore store(diagnosticBlob);

void printSnapshot(const DoseJournal &journal) {
    char line[96];
    snprintf(line, sizeof(line), "Entries=%u | Reserved A=%u mL B=%u mL",
             static_cast<unsigned>(journal.history.size()),
             journal.reservedMl(nutrientA), journal.reservedMl(nutrientB));
    Serial.println(line);
    if (!journal.history.empty()) {
        const auto &last = journal.history.back();
        snprintf(line, sizeof(line), "Last entry confirmed: A=%s B=%s | Reviewed=%s",
                 last.confirmedMask & dosePumpBit(nutrientA) ? "yes" : "no",
                 last.confirmedMask & dosePumpBit(nutrientB) ? "yes" : "no",
                 last.reviewed ? "yes" : "no");
        Serial.println(line);
    }
}

void command(const char *line) {
    if (!strcmp(line, "INIT")) {
        switch (store.initializeEmpty()) {
        case JournalInit::Initialized: Serial.println("Empty diagnostic journal committed."); break;
        case JournalInit::AlreadyPresent: Serial.println("Diagnostic journal already exists."); break;
        case JournalInit::Error: Serial.println("Diagnostic initialization failed."); break;
        }
        return;
    }
    const bool recovery = !strcmp(line, "RECOVER");
    const bool simulate = !strcmp(line, "SIMULATE");
    if (!recovery && !simulate && strcmp(line, "STATUS")) {
        Serial.println("Commands: INIT, STATUS, SIMULATE, RECOVER.");
        return;
    }
    DoseJournal journal;
    if (!store.load(journal)) {
        Serial.println("Diagnostic journal missing or unreadable. INIT only provisions a missing key.");
        return;
    }
    if (simulate) {
        if (!journal.history.empty()) {
            Serial.println("SIMULATE requires an empty diagnostic journal.");
            return;
        }
        // Model the snapshot written after A finished and power was lost
        // before B's completion was recorded. This command only writes bytes.
        DoseEvent interrupted{};
        interrupted.reserved.ml[nutrientA] = 1;
        interrupted.reserved.ml[nutrientB] = 1;
        interrupted.confirmedMask = dosePumpBit(nutrientA);
        journal.history.push_back(interrupted);
        Serial.println(store.save(journal) ? "Simulated interrupted pair committed."
                                           : "Simulated pair commit failed.");
        return;
    }
    printSnapshot(journal);
    if (recovery) {
        // Use the controller's cold-boot recovery rules with a fresh journal.
        // The review flag is inferred in memory. The snapshot stays intact.
        DosingSimulation recovered(journal);
        Serial.println(recovered.status());
    }
}
}

void setup() {
    Serial.begin(115200);
    Serial.println("USB DOSE JOURNAL DIAGNOSTIC | Automatic dosing disabled | hydro-dose-lab");
    Serial.println("Commands: INIT, STATUS, SIMULATE, RECOVER.");
}

void loop() {
    static char line[16];
    static size_t length = 0;
    static bool invalid = false;
    for (unsigned i = 0; i < 32 && Serial.available(); ++i) {
        const int byte = Serial.read();
        if (byte == '\r' || byte == '\n') {
            if (invalid) Serial.println("Invalid command line.");
            else if (length) {
                line[length] = '\0';
                command(line);
            }
            length = 0;
            invalid = false;
        } else if (byte < 32 || byte > 126 || length == sizeof(line) - 1) {
            invalid = true;
        } else if (!invalid) {
            line[length++] = static_cast<char>(byte);
        }
    }
    delay(1);
}
