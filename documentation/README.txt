Open hydroponics-guide.html in a browser. Keep source-reference.html and technical-documentation.txt beside it so offline links work. The guide includes diagrams, a threshold simulator and print formatting. No live hardware or server connection is made. The original review was read-only; subsequent build and integration work is documented below.

modernization-plan.html contains the firmware-first modernization roadmap.

The historical sections of the guide, technical documentation and numbered
source snapshot describe the initial review, before firmware build fixes. They are
historical evidence, not a live rendering of the current firmware.
See BUILDING.txt and BUILD-RESULT.txt for the successful compilation,
pinned dependencies and two serial-output corrections made afterward.
See wiring-map.html for subsequent partial wiring checks and isolated Uno output measurements. Full hardware validation remains pending.

All documentation now lives inside the Charlies-Farm Git repository.

DIAGNOSTICS.txt describes the new default sensor-only firmware build and the
physical isolation required before future testing. The sensor/input diagnostic images have not been uploaded; the separate Uno manual relay-test image has since been uploaded.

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

Provisional diagrams: wiring-map.html and diagrams/*.svg. Updated November 16, 2026.
This page records evidence and unknowns; it is not a final electrical schematic.

November 19, 2026: wiring-map.html revision 2 confirms outlets 1=D11, 2=D8,
3=D10, 4=D9. Only outlet 2 is HIGH-on (mechanical NC). New SSR is active-LOW.
Updated control-signals.svg, power-paths.svg; added outlet-loads.svg.
Power drawing distinguishes bench verification from incomplete installed tracing.

SIMULATOR.txt describes the current local Go/React simulation app and HTTP API.
The contract lives in backend/api/openapi.json; generated frontend types are
tracked in dashboard/src/api-schema.d.ts. Historical source exports are unchanged.
