# Proposal

## Why

With "wake on any paired controller" enabled (or when multiple paired controllers and bonded BLE devices exist), unexpected devices can wake the BC250 while the user cannot tell which MAC address triggered power-on after rebooting into Setup Mode. Recording the last 5 unique Bluetooth wake MAC addresses with best-effort offline identification and providing a persistent blocklist lets users diagnose and silence unwanted wake sources without disabling wake-on-any globally.

## What Changes

- Record the last **5 unique Bluetooth MAC addresses** that actually powered the BC250 on (newest first; repeat wakes from an existing MAC move it to the top), covering all Bluetooth wakes (both bound controllers and "wake on any" wakes), persisted in NVS under key `wakeHist` (8 chars).
- Add an on-device curated Bluetooth device identification module (`include/bt_identify.h` / `src/bt_identify.cpp`, compiled on all targets) combining saved bound controller names, BLE advertised names (when present), an expanded ~70–80 OUI manufacturer lookup table (game controllers plus common audio, peripheral, phone, and PC vendors), and full Classic Class of Device (CoD) category decoding (Gamepad, Joystick, Keyboard, Mouse, Keyboard/Mouse, Peripheral, Audio, Phone, Computer, Wearable), plus detection of locally administered/random BLE addresses.
- Add a persistent Bluetooth MAC blocklist (up to **16** entries, NVS key `blocklist`, 9 chars) enforced in both Dual-Mode Classic+BLE (`src/bt_classic.cpp`) and BLE-only (`src/wake_ble.cpp`) wake detection *before* bound-controller and `wakeAny` matching. Blocked devices are still rejected without link authentication on Classic BR/EDR and do not stall BLE `ADV_DIRECT_IND` re-arming.
- Keep Bound Controllers and Blocklist mutually exclusive: blocking a bound controller removes it from Bound Controllers and adds it to Blocklist; explicitly binding a blocked MAC removes it from Blocklist. Interactive pairing listener mode continues to detect blocked MACs so users can re-bind them intentionally.
- Clear both `wakeHistory` and `blocklist` on factory reset (`resetConfig()`).
- Expose `wakeHistory` and `blocklist` in `GET /api/status`, add authenticated `POST /api/bt/blocklist/add` and `POST /api/bt/blocklist/remove` endpoints, and add **Recent Bluetooth wakes** and **Blocked devices** cards to the Setup Portal Bluetooth tab on all targets using the BC Awake visual palette and in-page DOM actions.
- **Out of Scope**: Wake-on-LAN and physical button wake history (Bluetooth-only), wall-clock timestamps (no offline RTC), live internet OUI lookups (Setup Mode AP is offline), live BR/EDR Remote Name Requests at wake time (would delay boot), and tracking/blocking rotating BLE Resolvable Private Addresses (IRK resolution).

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `configuration-storage`: Persist `wakeHistory` (NVS key `wakeHist`, max 5 unique newest-first) and `blocklist` (NVS key `blocklist`, max 16), enforce mutual exclusivity between bound controllers and blocklist, and clear both on factory reset.
- `controller-wake`: Enforce the Bluetooth blocklist prior to bound-controller and wake-on-any matching across Classic and BLE targets (while keeping listener detection active), capture wake source details only on actual uninhibited Bluetooth power-ons, and resolve offline device labels.
- `setup-portal`: Report `wakeHistory` and `blocklist` in `GET /api/status`, add authenticated `POST /api/bt/blocklist/add` and `POST /api/bt/blocklist/remove` endpoints, and render **Recent Bluetooth wakes** and **Blocked devices** cards on the Bluetooth tab across all targets.

## Impact

- Config & storage: `include/config.h`, `src/config.cpp`
- Shared identification: new `include/bt_identify.h`, `src/bt_identify.cpp`
- Wake & power control: `include/wake.h`, `include/bt_classic.h`, `src/bt_classic.cpp`, `src/wake_classic.cpp`, `src/wake_ble.cpp`, `src/main.cpp`
- Portal API & UI: `src/portal.cpp`, `app/index.html` (and generated `include/portal_html.h`)
- Backward compatibility: absent NVS keys default to empty lists; existing behavior is unchanged until a device wakes or is blocked.
