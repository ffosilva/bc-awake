# Proposal

## Why

GitHub releases `v2.2.0` (tag `2412c97`) and `v2.3.0` (tag `a098b84`) were published with zero attached assets and bare auto-generated changelog links, whereas `v2.1.0` shipped compiled firmware binaries for all four hardware targets, ESP32-CAM carrier board fabrication assets, and structured release notes. Because releases are cut manually without a packaging script or repository-level release checklist, it is easy to omit firmware targets, carrier hardware files, or release notes.

## What Changes

- Define a canonical 6-file release asset set per version (`vX.Y.Z`): four `bc-awake-<target>-vX.Y.Z.bin` firmware binaries (`esp32dev`, `esp32cam`, `esp32cam-carrier`, `esp32c3`) plus `esp32cam-carrier.pdf` and `esp32cam-carrier-bom.csv`. Drop the legacy duplicate `bc250-switch-*` binary aliases.
- Add a local Python 3 release packaging script (`scripts/package_release.py`) that builds all four PlatformIO targets (for the working tree or an explicit `--ref` via an isolated git worktree), stages the six canonical assets into a gitignored output directory (`dist/vX.Y.Z/`), verifies non-empty files and SHA-256 digests, and prints the `gh release` command.
- Add `dist/` to `.gitignore`.
- Create a root `AGENTS.md` documenting project build targets, the canonical release checklist, structured release-note conventions, and post-publish GitHub asset verification (keeping `openspec/config.yaml` focused on OpenSpec architectural/spec constraints).
- Backfill GitHub releases `v2.2.0` and `v2.3.0` with all six assets built from their tagged commits and structured titles/release notes matching `v2.1.0`.

## Capabilities

### New Capabilities
- `release-packaging`: Canonical release asset naming and composition, local automated release staging and checksum verification, repository release guidelines, and post-publish verification.

### Modified Capabilities

## Impact

- **Repository files**: New `AGENTS.md`, new `scripts/package_release.py`, and updated `.gitignore`.
- **GitHub releases**: `v2.2.0` and `v2.3.0` on `ffosilva/bc-awake` updated in place with 6 attached assets and structured titles/notes; no firmware source code or git tags are modified.
- **Tooling dependencies**: Relies on existing `pio` (PlatformIO), `git`, `python3` standard library, and `gh` CLI.
