# Engineering and DevOps delivery plan

Baseline reviewed November 30, 2026. GitHub `main` was at `2be3d95`; local work
included 52 later commits and uncommitted firmware, gateway, dashboard, and hosting
changes. This bootstrap PR publishes that work and introduces the delivery process.
It is not an operational certification or deployment.

## Milestone 1: Reviewable GitHub baseline

1. Preserve history and work on `codex/github-readiness`.
2. Scan reachable history and publishable source, including archived documents.
   Exclude private runtime state and generated output; resolve findings before push.
3. Commit accumulated firmware and application changes with traceable scope.
4. Provide current setup, architecture, ownership, security guidance, and PR templates.
5. Validate a clean source copy without private configuration.
6. Push the branch, open a PR, and record local/CI results and limitations.

Acceptance: maintained source is accessible in the PR, checks pass or have explicit
actionable blockers, and setup needs no chat history or farm secrets.

## Milestone 2: Enforced integration and development release

After passing checks, review and merge the bootstrap PR. Configure a GitHub ruleset
requiring PRs, resolved conversations, and stable CI checks; block force pushes and
branch deletion. For a single maintainer, do not require impossible self-approval.
Require independent approval when a second maintainer is available. Ruleset
administration is separate from workflow files and is not configured by this PR.

Required checks: Backend and hosting; Dashboard and browser tests; Firmware host
tests; Firmware compile (esp32); Firmware compile (arduino-uno); Secret scan.

Audit provenance and decide the license before calling this open source. Preserve
`stand-alone-app` pending a retirement decision: its one commit removes the old UI
and does not represent the maintained application. OneDrive shopping materials
remain a separate planning workspace until their publication scope is selected.

Create a development tag after merge and clean-checkout verification. Release notes
must identify the commit, checks, supported configurations, limitations, and migration
implications. Do not attach local firmware containing secrets or label the initial
release production-ready.

## Milestone 3: Operational readiness

- Reconcile historical records into revision-specific commissioning evidence:
  board IDs, firmware hashes/build environments, calibration, and outcomes.
- Review operator authentication, sessions, command authorization, camera access,
  and public projection as a dedicated security change.
- Define health/freshness signals, log retention, startup/restart behavior, state
  backups, and a tested restore procedure.
- Document hosting rollback and firmware compatibility/rollback for each board.
- Exercise restart, lost communication, partial dosing, stale sensors, and power loss
  with appropriate isolation and separately authorized bench work.

Acceptance: restore procedures are rehearsed, hardware evidence identifies the
revision, and unsupported operating modes are documented.

## Ongoing change process

Use short-lived branches and small PRs after this one-time bootstrap. Keep generated
API types with schema changes and protocol changes with both controller tests.
Dependabot proposes weekly npm and Actions updates; these need the same checks.
Review firmware platform/library updates deliberately because they can change
timing and hardware behavior. Record deployments independently from merges.
