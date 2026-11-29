# Release Packaging Specification

## Purpose

Defines the canonical release artifact set, automated local staging and verification behavior, and repository release checklist for BC Awake releases.

## Requirements

### Requirement: Canonical Release Asset Set
Every BC Awake release for version `vX.Y.Z` SHALL publish a canonical set of six assets consisting of four target firmware binaries and two ESP32-CAM carrier hardware fabrication files, without legacy `bc250-switch-*` duplicate binaries.

#### Scenario: Firmware target-to-filename mapping
- **WHEN** packaging firmware binaries for release version `vX.Y.Z`
- **THEN** the release assets include `bc-awake-esp32dev-vX.Y.Z.bin` from `esp32dev`, `bc-awake-esp32cam-vX.Y.Z.bin` from `esp32cam`, `bc-awake-esp32cam-carrier-vX.Y.Z.bin` from `esp32cam-carrier`, and `bc-awake-esp32c3-vX.Y.Z.bin` from `esp32-c3-devkitm-1`

#### Scenario: Carrier hardware fabrication assets
- **WHEN** packaging release assets for any `vX.Y.Z` release
- **THEN** the release assets include `esp32cam-carrier.pdf` and `esp32cam-carrier-bom.csv` from `hardware/kicad/esp32cam-carrier/`

#### Scenario: Legacy alias binaries omitted
- **WHEN** assembling the canonical release asset set for `v2.2.0` or later
- **THEN** no `bc250-switch-*` alias binaries are staged or uploaded

### Requirement: Automated Local Release Packaging Script
The repository SHALL provide a local packaging script (`scripts/package_release.py`) that builds all four targets, stages all six canonical release assets into a gitignored output directory, and validates version consistency and artifact integrity.

#### Scenario: Packaging from the current working tree
- **WHEN** the packaging script is invoked without a `--ref` override
- **THEN** it reads `FW_VERSION` from `include/version.h`, builds all four PlatformIO environments, stages the six canonical assets into `dist/vX.Y.Z/`, verifies every file exists and is non-empty, prints file sizes and SHA-256 digests, and outputs the `gh release` command

#### Scenario: Version mismatch rejection
- **WHEN** an explicit version or tag argument does not match `FW_VERSION` in the target source tree's `include/version.h`
- **THEN** the packaging script fails with a non-zero exit status before publishing

#### Scenario: Packaging a historical git reference
- **WHEN** the packaging script is invoked with `--ref <git-ref>`
- **THEN** it checks out `<git-ref>` into an isolated temporary git worktree, builds and stages all six canonical assets for that ref's `FW_VERSION`, and removes the temporary worktree on both success and failure without modifying the main working tree

### Requirement: Release Guidelines and Post-Publish Verification
The repository SHALL maintain operational release guidelines at the repository root (`AGENTS.md`) defining the end-to-end release procedure, release-note structure, and post-publish asset verification.

#### Scenario: Release workflow and asset checklist in AGENTS.md
- **WHEN** an agent or maintainer prepares a BC Awake release
- **THEN** `AGENTS.md` specifies the version bump in `include/version.h`, tag creation, execution of `scripts/package_release.py`, `gh release create` usage with structured notes (summary, included firmware binaries, and OTA upgrade note), and post-publish verification via `gh release view` confirming all six assets are present
