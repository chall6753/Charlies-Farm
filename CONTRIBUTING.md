# Contributing

Start with [development setup](documentation/DEVELOPMENT.md) and
[architecture](documentation/ARCHITECTURE.md). Use a short-lived branch and a PR
against `main`. Explain behavior, validation, configuration changes, and rollback
impact. Commit API type generation with schema changes. Exclude local credentials,
camera captures, build artifacts, and dependency directories.

CI must pass before merge. Firmware/protocol changes need host tests and compile
checks; identify physical behavior still needing a bench test. Build success does
not authorize deployment or upload. Record hardware observations separately from
simulated results. See [security reporting](SECURITY.md) and
[release criteria](documentation/DELIVERY-PLAN.md).

## Code documentation conventions

The goal is that a returning maintainer can understand a module without needing
the chat history. Use the following conventions for all project-owned code.

## What belongs where

- **File header:** purpose, role in the system, hardware dependencies, important
  side effects, and which build selects it. C++ uses Doxygen-style `@file` and
  `@brief`; PHP uses docblocks; PowerShell uses comment-based help. Small JS/CSS
  files need only a short purpose note. No documentation generator is required.
- **Function contract:** document inputs, units, return values, ownership or
  lifetime assumptions, errors, and side effects where these are not obvious.
  Use `@param` and `@return` for interfaces with meaningful contracts, not for
  every self-explanatory helper. Public pure functions explicitly say they do
  not perform hardware access.
- **Inline comments:** explain *why* a choice exists, an invariant, or an unusual
  boundary. Examples: why outlet 2 is inverted; why a failed read replaces a
  prior sample; why unsigned subtraction handles timer rollover.
- **Architecture/operating instructions:** keep workflows and cross-file data
  flow in `documentation/CODE-GUIDE.txt` and the relevant subsystem reference.
- **Tests:** explain the scenario and observable requirement, then assert it.
  Describe what the fake environment cannot prove. Test data must distinguish
  simulated configuration from confirmed hardware settings.

## Writing rules

Use descriptive names and short functions first. Do not comment every assignment
or narrate syntax. Name units (`Ms`, degrees C, pH, raw/configured EC units) and
state whether an ID is a physical outlet, GPIO number, or zero-based array index.
Separate commanded state, intended outcome, and measured physical feedback.
Document defaults and inhibit conditions near the policy they govern.

Describe actual behavior, including limitations; do not claim a check is safe,
calibrated, deployed or fail-safe when it is not. TODOs should identify a concrete
missing behavior and consequence; link an issue when one exists. Avoid vague
"fix later" notes, author signatures, and change-log comments; Git records history.
Keep historical-source labels explicit. Never annotate generated `.pio` output,
third-party libraries or frozen source-reference snapshots as maintained code.

## Review checklist

1. Can a reader identify the entry point and follow inputs through decisions to outputs?
2. Are units, polarity, timebase, failure paths and side effects explicit?
3. Does each comment still match the implementation and tests after this change?
4. Are important changes reflected in the code guide or command reference?
5. Are unverified assumptions distinguished from observed behavior?

Comment-only changes should preserve executable tokens. Functional changes need
the relevant host tests and build checks. Building does not authorize an upload;
never connect hardware, upload firmware or push merely to validate comments.
