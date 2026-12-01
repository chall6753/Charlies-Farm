# Development and validation

## Supported baseline

CI uses Ubuntu 24.04, Go 1.26.4, Node.js 24.14.0, Python 3.12,
PlatformIO Core 6.1.18, and a C++17 compiler. Operator launchers and installed
farm services are Windows-oriented. Simulator development and host tests also run
on Linux. PowerShell 7 is required for cross-platform helper scripts.

Dashboard dependencies are pinned in `dashboard/package-lock.json`. PlatformIO
platform/library versions are pinned in each `platformio.ini`. These pins do not
promise bit-for-bit reproducibility of every transitive tool dependency.

The dashboard uses the TypeScript 7 compiler. API generation runs in the
`dashboard/tools/api-types` npm workspace with TypeScript 5.9.3 because
`openapi-typescript` 7.13.0 requires the TypeScript 5 compiler API. A single
`npm ci` in `dashboard` installs both; `npm run api:types` selects the generator
workspace. Keep its TypeScript version compatible with the generator when
updating dependencies. Do not use `--force` or `--legacy-peer-deps` to bypass
that compatibility requirement.

## Backend, dashboard, and hosting checks

From the repository root:

```sh
go -C backend test ./...
go -C backend vet ./...
node --test hosting/cloudflare/*.test.mjs
cd dashboard
npm ci
npm run api:types
git diff --exit-code -- src/api-schema.d.ts
npm run build
npx playwright install chromium
```

Run browser tests with `PLAYWRIGHT_CHANNEL=chromium npm test` on Linux/macOS,
or `$env:PLAYWRIGHT_CHANNEL='chromium'; npm.cmd test` in PowerShell. On Linux,
`npx playwright install --with-deps chromium` also installs system libraries.
Windows defaults to installed Edge when the variable is unset. The browser suite
starts its own simulator on loopback ports 18080/18081; these must be free.
It does not contact farm equipment.

Use `go -C backend test -race ./...` with a working C toolchain. CI runs this on
Linux. `./scripts/test-simulator.ps1 -Browser` combines backend checks, generation,
dashboard build, and browser tests. Commit regenerated API types with their schema
change; CI rejects stale generated types.

## Firmware tools

Install Python 3.12 and create a virtual environment from the repository root:

```sh
python -m venv .venv
```

Activate it (`.venv\Scripts\Activate.ps1` on Windows or
`source .venv/bin/activate` on Linux), then:

```sh
python -m pip install platformio==6.1.18
pio run -d firmware/esp32 -e diagnostic
pio run -d firmware/arduino-uno -e diagnostic
```

Initial installation needs internet access. The PowerShell build helper accepts
`-PythonExecutable <path>` and otherwise discovers `pio` on PATH, the repository's
`.venv`, or the existing Windows `../.tools/pio-venv` environment. Only that last
compatibility path selects the existing `../.tools/platformio` cache.

`./scripts/build-firmware.ps1 -Controller all` builds all 13 current environments
without uploading. CI discovers `[env:*]` sections and builds each one without
private headers. An image with blank credentials is not a deployment artifact.
Do not publish locally compiled binaries that embed secrets.

Run host-only behavioral tests with a C++17 `g++` on PATH:

```powershell
./scripts/test-esp32-logic.ps1
./scripts/test-outlet-link.ps1
```

Both accept `-Compiler <path>`. No hardware or serial port is involved.

## Local configuration

Copy `telemetry_config.example.h` and `wifi_outlet_config.example.h` to their
matching ignored local header names only when configuring a device build.
The optional `dosing_config.h` is also ignored; review the definitions in
`firmware/esp32/src/main.cpp` and commissioning instructions before enabling dosing.
Never copy credential-bearing headers into a pull request.

Keep passwords, device tokens, camera/tunnel secrets, certificates, and runtime
data under `.local/` or in process environment variables. `.env` files,
`.wrangler/`, private key files, build output, and dependency caches are ignored.
Use a `*.local.jsonc` copy of Cloudflare configuration for actual account bindings
and select it with Wrangler's `--config` option. Tracked IDs are placeholders;
CI does not deploy anything.

## Secret scanning

Use Gitleaks 8.30.1 with the repository configuration:

```sh
gitleaks git . --redact --log-opts="--all"
gitleaks dir . --redact --max-archive-depth 3
```

For directory scans, use a clean checkout containing only publishable source;
developer checkouts contain ignored private runtime files by design. The one
allowlist entry matches an exact public browser-storage key, not a directory,
rule, or family of credentials. Review findings before adding exceptions.
