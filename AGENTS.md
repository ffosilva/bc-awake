# Repository Guidelines for AI Agents

## Project Overview

**BC Awake** is an ESP32-based smart ATX PSU switch for the AMD BC250 with Bluetooth controller wake, Wake-on-LAN over Wi-Fi, optional `PWR_BTN#` graceful shutdown, and a captive setup/OTA web portal. Firmware is built with PlatformIO (`pioarduino`).

- OpenSpec project constraints and artifact rules live in [`openspec/config.yaml`](openspec/config.yaml).
- Durable system specifications live in [`openspec/specs/`](openspec/specs/).
- Hardware target definitions and partition layout live in [`platformio.ini`](platformio.ini) and [`partitions.csv`](partitions.csv).

## Build Targets

During any PlatformIO build, [`scripts/build_html.py`](scripts/build_html.py) automatically gzips [`app/index.html`](app/index.html) into [`include/portal_html.h`](include/portal_html.h).

| PlatformIO Env | Release Alias | Wake Mode | Build Command |
|---|---|---|---|
| `esp32dev` | `esp32dev` | Dual-mode Classic BR/EDR + BLE passive scan | `pio run -e esp32dev` |
| `esp32cam` | `esp32cam` | Dual-mode Classic BR/EDR + BLE passive scan | `pio run -e esp32cam` |
| `esp32cam-carrier` | `esp32cam-carrier` | Dual-mode Classic BR/EDR + BLE passive scan | `pio run -e esp32cam-carrier` |
| `esp32-c3-devkitm-1` | `esp32c3` | BLE advertisement wake (`NimBLE-Arduino`) | `pio run -e esp32-c3-devkitm-1` |

## Release Checklist (Required for Every Release)

Every GitHub release (`vX.Y.Z`) on `ffosilva/bc-awake` **MUST** include all four compiled firmware binaries, the carrier PCB fabrication assets, structured release notes, and post-publish verification.

1. **Bump version and tag**:
   - Update `FW_VERSION` in [`include/version.h`](include/version.h) to `"X.Y.Z"`.
   - Commit (`chore(release): bump version to X.Y.Z`), create annotated/lightweight tag `vX.Y.Z`, and push the commit and tag.

2. **Build and stage all 6 canonical assets**:
   - Run the packaging script from the repo root (or pass `--ref vX.Y.Z` to build an existing tag in an isolated git worktree):
     ```bash
     python3 scripts/package_release.py --tag vX.Y.Z
     # or for an existing tag:
     python3 scripts/package_release.py --ref vX.Y.Z --tag vX.Y.Z
     ```
   - Verify [`scripts/package_release.py`](scripts/package_release.py) reports all 6 non-empty files in `dist/vX.Y.Z/`:

     | Canonical Asset Filename | Source |
     |---|---|
     | `bc-awake-esp32dev-vX.Y.Z.bin` | `.pio/build/esp32dev/firmware.bin` |
     | `bc-awake-esp32cam-vX.Y.Z.bin` | `.pio/build/esp32cam/firmware.bin` |
     | `bc-awake-esp32cam-carrier-vX.Y.Z.bin` | `.pio/build/esp32cam-carrier/firmware.bin` |
     | `bc-awake-esp32c3-vX.Y.Z.bin` | `.pio/build/esp32-c3-devkitm-1/firmware.bin` |
     | `esp32cam-carrier.pdf` | [`hardware/kicad/esp32cam-carrier/esp32cam-carrier.pdf`](hardware/kicad/esp32cam-carrier/esp32cam-carrier.pdf) |
     | `esp32cam-carrier-bom.csv` | [`hardware/kicad/esp32cam-carrier/esp32cam-carrier-bom.csv`](hardware/kicad/esp32cam-carrier/esp32cam-carrier-bom.csv) |

   - **Note**: Legacy `bc250-switch-*` duplicate binaries are **no longer published**.

3. **Write structured release notes**:
   - Use a descriptive title: `Release vX.Y.Z: <Short Summary>`.
   - Include:
     - Summary of changes in this release
     - `### Included Firmware Binaries` listing all 4 `bc-awake-<target>-vX.Y.Z.bin` files and their target boards
     - `### Carrier Board Hardware Assets` listing `esp32cam-carrier.pdf` and `esp32cam-carrier-bom.csv`
     - **OTA Upgrade Note** (dual-bank OTA compatibility via Setup Mode → System tab)
     - `Full Changelog: https://github.com/ffosilva/bc-awake/compare/v<PREV>...vX.Y.Z`

4. **Publish (or backfill) the GitHub release**:
   - New release:
     ```bash
     gh release create vX.Y.Z dist/vX.Y.Z/* -R ffosilva/bc-awake \
       --title "Release vX.Y.Z: <Short Summary>" \
       --notes-file <notes.md>
     ```
   - Backfilling an existing release:
     ```bash
     gh release upload vX.Y.Z dist/vX.Y.Z/* -R ffosilva/bc-awake --clobber
     gh release edit vX.Y.Z -R ffosilva/bc-awake \
       --title "Release vX.Y.Z: <Short Summary>" \
       --notes-file <notes.md>
     ```

5. **Mandatory post-publish verification**:
   - Confirm the release title and that **all 6 assets** are attached on GitHub:
     ```bash
     gh release view vX.Y.Z -R ffosilva/bc-awake --json name,assets --jq '{name, count: (.assets | length), assets: [.assets[].name]}'
     ```
   - Do not consider a release complete until `count == 6` and every canonical filename is listed.

6. **Clean up local staging directory**:
   - Remove `dist/` once the release verification passes (`rm -rf dist`).
