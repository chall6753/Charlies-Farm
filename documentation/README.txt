Open hydroponics-guide.html in a browser. Keep source-reference.html and technical-documentation.txt beside it so offline links work. The guide includes diagrams, a threshold simulator and print formatting. No live hardware or server connection is made. The original review was read-only; subsequent build and integration work is documented below.

modernization-plan.html contains the firmware-first modernization roadmap.

The historical sections of the guide, technical documentation and numbered
source snapshot describe the initial review, before firmware build fixes. They are
historical evidence, not a live rendering of the current firmware.
See BUILDING.txt and BUILD-RESULT.txt for the successful compilation,
pinned dependencies and two serial-output corrections made afterward.
Hardware behavior and wiring have not yet been tested.

All documentation now lives inside the Charlies-Farm Git repository.

DIAGNOSTICS.txt describes the new default sensor-only firmware build and the
physical isolation required before future testing. Nothing has been uploaded.

Current repository paths after the structure cleanup:
  Original src/main.cpp -> firmware/esp32/src/main.cpp
  Original platformio.ini -> firmware/esp32/platformio.ini
  Original index.php and web src files -> legacy-web/
  Build helper -> scripts/build-firmware.ps1
  Build instructions and results -> documentation/
The numbered source snapshot and its original path labels are unchanged.

November 16 update: the field guide now starts with current controller/build
status and Uno mapping. Sections 01-09 remain the historical source review.
The source-reference.html snapshot, technical-documentation.txt and original
documentation ZIP remain historical artifacts. Use the standalone HTML guide
and BUILDING.txt for current instructions; the old ZIP is not a current bundle.
Uno project: firmware/arduino-uno/; provenance is in its README.md.
