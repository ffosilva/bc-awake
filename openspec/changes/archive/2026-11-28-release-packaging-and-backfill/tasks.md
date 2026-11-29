# Tasks

## 1. Release Packaging Script & Gitignore

- [x] 1.1 Add `dist/` to `.gitignore` and verify `git status` ignores staged release output directories.
- [x] 1.2 Create `scripts/package_release.py` (Python 3 stdlib only) supporting working-tree and `--ref <git-ref>` worktree builds, reading `FW_VERSION` from `include/version.h`, enforcing optional `--version`/`--tag` match, building all four PlatformIO targets (`esp32dev`, `esp32cam`, `esp32cam-carrier`, `esp32-c3-devkitm-1` -> `esp32c3`), copying `esp32cam-carrier.pdf` and `esp32cam-carrier-bom.csv` into `dist/vX.Y.Z/`, verifying non-empty sizes, printing SHA-256 digests, and printing the `gh release` command; verify by running `python3 scripts/package_release.py` on the current tree and confirming all 6 assets exist in `dist/v2.3.0/` and mismatch checks exit non-zero.

## 2. Repository Agent Guidelines

- [x] 2.1 Create root `AGENTS.md` documenting BC Awake build environments, the canonical 6-asset table (explicitly noting that legacy `bc250-switch-*` aliases are dropped), the end-to-end release checklist (`include/version.h` bump, tag, `scripts/package_release.py`, `gh release create`, structured release notes + OTA note), and post-publish verification (`gh release view vX.Y.Z -R ffosilva/bc-awake --json assets`); verify all referenced paths and commands match the repository.

## 3. Backfill GitHub Releases `v2.2.0` and `v2.3.0`

- [x] 3.1 Run `python3 scripts/package_release.py --ref v2.2.0`, upload all 6 staged assets via `gh release upload v2.2.0 ... -R ffosilva/bc-awake --clobber`, and update the `v2.2.0` title and structured release notes (ESP32-CAM GPIO33 onboard red status LED + included binaries + OTA note) via `gh release edit`; verify with `gh release view v2.2.0 -R ffosilva/bc-awake --json name,body,assets` that all 6 assets are attached and `git worktree list` is clean.
- [x] 3.2 Run `python3 scripts/package_release.py --ref v2.3.0`, upload all 6 staged assets via `gh release upload v2.3.0 ... -R ffosilva/bc-awake --clobber`, and update the `v2.3.0` title and structured release notes (Dual-Mode BR/EDR + BLE passive scanning and BLE directed-advertising re-arm fix + included binaries + OTA note) via `gh release edit`; verify with `gh release view v2.3.0 -R ffosilva/bc-awake --json name,body,assets` that all 6 assets are attached and `git worktree list` is clean.
- [x] 3.3 Remove temporary `dist/` outputs and verify `git status` shows only the intended repository changes (`AGENTS.md`, `scripts/package_release.py`, `.gitignore`, and OpenSpec artifacts).
