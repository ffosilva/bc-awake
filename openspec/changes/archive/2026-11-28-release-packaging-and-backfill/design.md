# Design

## Context

See `proposal.md` for motivation and scope. All four firmware targets (`esp32dev`, `esp32cam`, `esp32cam-carrier`, `esp32-c3-devkitm-1`) are defined in `platformio.ini`, with the active semantic version compiled from `FW_VERSION` in `include/version.h`. Hardware fabrication outputs (`esp32cam-carrier.pdf` and `esp32cam-carrier-bom.csv`) live under `hardware/kicad/esp32cam-carrier/` and have been unchanged since `v2.1.0`. Releases have been built locally with PlatformIO and published via `gh`, without CI automation or a repository-level `AGENTS.md`.

## Goals / Non-Goals

**Goals:**
- Provide a single, deterministic local packaging entrypoint (`scripts/package_release.py`) that produces all 6 canonical release assets and verifies their integrity before upload.
- Support cleanly building historical tagged commits (`v2.2.0` at `2412c97`, `v2.3.0` at `a098b84`) without mutating the `main` working tree.
- Place operational release rules in root `AGENTS.md` where every agent session reads them automatically.
- Backfill `v2.2.0` and `v2.3.0` on GitHub with complete assets and structured release notes matching `v2.1.0`.

**Non-Goals:**
- Setting up GitHub Actions CI release workflows.
- Re-uploading or altering `v2.1.0` or earlier releases.
- Changing firmware source code, `platformio.ini` target definitions, or `openspec/config.yaml`.

## Decisions

### 1. Root `AGENTS.md` over `openspec/config.yaml`
- **Decision**: Document build targets, release steps, asset checklist, release-note structure, and post-publish verification in a new root `AGENTS.md`, leaving `openspec/config.yaml` dedicated to OpenSpec artifact constraints.
- **Alternatives considered**: Adding release rules to `openspec/config.yaml` (only read during OpenSpec workflows, missing direct tag/release turns) or duplicating rules in both files (drift risk).

### 2. Local Python 3 Packaging Script (`scripts/package_release.py`)
- **Decision**: Implement `scripts/package_release.py` using only the Python 3 standard library, consistent with `scripts/build_html.py` and `scripts/generate_carrier_pcb.py`, staging outputs to `dist/vX.Y.Z/` (with `dist/` added to `.gitignore`).
- **Alternatives considered**: Documentation-only checklist (prone to missed targets or typos such as `esp32-c3-devkitm-1` vs `esp32c3`) or a GitHub Actions workflow (slower iteration, CI maintenance for pioarduino dependencies).

### 3. Isolated `git worktree` for `--ref` Builds
- **Decision**: When `--ref <git-ref>` is passed, create a temporary detached `git worktree` (e.g., via `tempfile.TemporaryDirectory`), run `pio run` inside it, copy the staged assets out to the main repo's `dist/vX.Y.Z/` (or `--out-dir`), and always tear down the worktree with `git worktree remove --force` in a `finally` block.
- **Rationale**: Leaves `main` and its `.pio/` state untouched while reusing PlatformIO's global `~/.platformio` packages/toolchains. Note that each fresh worktree resolves per-project `.pio/libdeps`, which requires network/cache access during the build.

### 4. Drop Legacy `bc250-switch-*` Duplicate Binaries
- **Decision**: Publish only the four `bc-awake-<alias>-vX.Y.Z.bin` binaries (`esp32dev`, `esp32cam`, `esp32cam-carrier`, `esp32c3`) alongside `esp32cam-carrier.pdf` and `esp32cam-carrier-bom.csv`.
- **Rationale**: Keeps the release asset list aligned with the BC Awake project identity and avoids uploading four identical duplicate binaries.

## Risks / Trade-offs

- **Worktree cleanup on failure** → Wrap temporary worktree creation in `try ... finally` calling `git worktree remove --force` so aborted builds do not leave stale worktrees registered in `.git/worktrees/`.
- **Offline `libdeps` resolution in fresh worktrees** → Worktree builds download PlatformIO `lib_deps` if not cached globally; acceptable because `gh release upload` already requires network access.
- **Replacing release bodies on `v2.2.0` and `v2.3.0`** → Existing bodies on those two tags contain only the auto-generated GitHub compare link; preserve the compare link inside the updated structured notes.

## Migration / Backfill Plan

1. Implement `scripts/package_release.py` and add `dist/` to `.gitignore`.
2. Add root `AGENTS.md` with the release checklist and verification steps.
3. Run `python3 scripts/package_release.py --ref v2.2.0`, upload all 6 staged files to `v2.2.0` (`--clobber`), and update its release title and notes (covering the ESP32-CAM GPIO33 onboard red status LED from `3e00fd0`).
4. Run `python3 scripts/package_release.py --ref v2.3.0`, upload all 6 staged files to `v2.3.0` (`--clobber`), and update its release title and notes (covering Dual-Mode BR/EDR + BLE passive scanning from `0db0716` and BLE passive scan re-arm after `ADV_DIRECT_IND` from `630448c`).
5. Verify both releases via `gh release view` and remove temporary `dist/` outputs when done.
