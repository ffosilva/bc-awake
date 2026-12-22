# Tasks

## 1. Shared Device Identification

- [x] 1.1 Create `include/bt_identify.h` and `src/bt_identify.cpp` implementing `btLookupManufacturer()`, `btCodCategory()`, `btIsLocallyAdministeredMac()`, and `btIdentifyDevice()` with the curated ~70–80 OUI manufacturer table (controllers, audio, peripherals, phones, computers) and full Classic CoD category decoding; verify all 4 PlatformIO environments compile this shared module without target exclusions.
- [x] 1.2 Refactor `btResolveHeuristicName()` in `src/bt_classic.cpp` to delegate to `btIdentifyDevice()` so pairing listener labels and wake history labels share a single lookup table; verify pairing listener naming still distinguishes Gamepad, Joystick, and known controller brands.

## 2. Configuration & NVS Storage

- [x] 2.1 Add `WakeHistoryEntry`, `BlockedDevice`, `MAX_WAKE_HISTORY = 5`, `MAX_BLOCKLIST = 16`, and `wakeHistory` / `blocklist` fields to `Config` in `include/config.h`, and declare `recordWakeHistory()`, `isMacBlocked()`, `addBlockedDevice()`, and `removeBlockedDevice()`; verify all `Config` initializer lists in `src/config.cpp` stay in sync.
- [x] 2.2 Implement NVS load/save for `"wakeHist"` (8 chars) and `"blocklist"` (9 chars) in `src/config.cpp` using compact keys (`mac`, `name`, `tr`, `cod`), deduplicating 5-slot newest-first wake history, enforcing the 16-entry blocklist cap, clearing both lists in `resetConfig()`, and verifying every NVS key length is `<= 15` chars.
- [x] 2.3 Enforce mutual exclusivity between bound controllers and blocklist in `src/config.cpp`: `addBlockedDevice()` removes matching MACs from `config.controllers` (updating `wakeAddr` mirroring and saving NVS), and `addController()` removes matching MACs from `config.blocklist`; verify both lists persist immediately on change.

## 3. Bluetooth Wake Capture & Blocklist Enforcement

- [x] 3.1 Add `struct WakeSource` to `include/wake.h` and extend `wakeSeen(unsigned long *lastSeenMs, WakeSource *source = nullptr)`; declare `btSetBlocklist()` and extend `btWakeSeen()` in `include/bt_classic.h` with matching `WakeSource` capture.
- [x] 3.2 Update `src/bt_classic.cpp` to store `blocklistAddrs` and `lastWakeSource` under `stMux`, check the blocklist first in `EVT_CONN_REQUEST` and `handleBleAdv()` (while keeping `OP_REJECT_CONN_REQ`, `BLE_DIRECT_REARM_MS` re-arming, and interactive listener detection active), record `lastWakeSource` on wake match, and reset `wakeSeenEver` and `lastWakeSource` in `btEnd()`.
- [x] 3.3 Update `src/wake_classic.cpp` to push `config.blocklist` via `btSetBlocklist()` inside `wakeUpdateControllers()` and forward `WakeSource` from `wakeSeen()`; verify runtime updates take effect without rebooting.
- [x] 3.4 Update `src/wake_ble.cpp` to store `bleBlocklistAddrs` and `bleWakeSource` under `bleWakeMux`, check the blocklist before `bleWakeAddrs` in `WakeScanCallbacks::onResult()`, capture `advName` and MAC on match, sync blocklist inside `wakeUpdateControllers()`, and clear `bleWakeSource` in `wakeStop()`.
- [x] 3.5 Update `src/main.cpp` so that when `state == STATE_OFF && wakePresent && !wakeInhibited` triggers Bluetooth power-on, it resolves the label (saved bound controller name if bound, else `btIdentifyDevice()`), calls `recordWakeHistory()`, logs the source MAC and label over Serial, and calls `powerOn()`; verify button wakes, WOL wakes, cooldown hits, pairing mode, and setup mode never write to `wakeHist`.

## 4. Setup Portal API

- [x] 4.1 Extend `handleStatus()` in `src/portal.cpp` to return `wakeHistory` (with `mac`, `name`, `transport`, `cod`, `blocked`) and `blocklist` (with `mac`, `name`, `transport`, `cod`); verify both arrays appear on Classic and BLE-only targets.
- [x] 4.2 Add authenticated `POST /api/bt/blocklist/add` and `POST /api/bt/blocklist/remove` handlers in `src/portal.cpp` (registered via `AsyncCallbackJsonWebHandler`) returning `401` when unauthenticated, `400` on invalid MAC or capacity `> 16`, `404` when removing an absent MAC, updating NVS and calling `wakeUpdateControllers()` immediately, and returning `200 {"ok":true}`.

## 5. Setup Portal UI

- [x] 5.1 Add the **Recent Bluetooth wakes** (`#card-wake-history`) and **Blocked devices** (`#card-blocklist`) cards inside `#panel-bt` in `app/index.html` using the BC Awake palette, visible on both Classic and BLE-only targets, including a short note about rotating BLE random addresses.
- [x] 5.2 Wire `#card-wake-history` and `#card-blocklist` in `app/index.html` to render from `GET /api/status`, show **Block** buttons (or **Blocked** badge) on recent wake rows, **Unblock** buttons on blocked rows, and manual MAC entry with inline `.msg` feedback; verify all actions refresh status/warnings inline and use zero browser-native dialogs (`window.alert`/`confirm`/`prompt`).

## 6. Build & Verification

- [x] 6.1 Build all four PlatformIO environments (`pio run -e esp32dev`, `pio run -e esp32cam`, `pio run -e esp32cam-carrier`, `pio run -e esp32-c3-devkitm-1`) and verify `scripts/build_html.py` regenerates `include/portal_html.h` and every target links cleanly.
- [x] 6.2 Inspect `git diff` to confirm all changes stay within scope and verify NVS keys `"wakeHist"` (8 chars) and `"blocklist"` (9 chars) are strictly `<= 15` characters.
- [ ] 6.3 Hardware verification checklist: (a) wake with 2+ unique Bluetooth devices and confirm Setup Mode lists them newest-first with labels and transport tags; (b) wake repeatedly with the first device and confirm it moves to index 0 without duplicating; (c) wake with 6 distinct devices and confirm only the last 5 unique MACs remain; (d) block a waking device and verify it no longer wakes the board while non-blocked devices still wake (including repeated BLE `ADV_DIRECT_IND`); (e) block a bound controller and verify it is removed from Bound Controllers, then re-bind it via pairing listener or manual add and verify it is removed from Blocklist; (f) verify `POST /api/bt/blocklist/add` and `/remove` enforce 401/400/404 and work on both Classic and `esp32-c3-devkitm-1`; (g) verify factory reset clears both `wakeHistory` and `blocklist`.

## 7. Review Fixes

- [x] 7.1 Parse wake and blocklist MAC addresses outside `stMux` spinlock critical sections in `src/bt_classic.cpp` using zero-allocation `parseMacLe()`; verify no `String` or `substring()` calls occur inside `btSetWakeAddrs()`/`btSetBlocklist()` critical sections.
- [x] 7.2 Generate `include/bt_oui_table.h` from the IEEE MA-L OUI registry via `scripts/gen_oui_table.py` (8,616 entries across 44 vendor rules) and rewrite `src/bt_identify.cpp` + `include/bt_identify.h` with binary search, `gamingOnly` controller promotion, random-MAC OUI suppression, and BLE vendor-only formatting; verify sample OUIs match IEEE assignments (`98B6E9` -> Nintendo, `B4CD27` -> Huawei, `C42AD0` -> Apple).
- [x] 7.3 Propagate BLE `Address_Type` (`isRandomAddr = (addrType & 0x01) != 0`) across `include/wake.h`, `include/bt_classic.h`, `src/bt_classic.cpp`, `src/wake_ble.cpp`, `src/portal.cpp`, and `src/main.cpp`; verify BLE RPA / random addresses classify as `"Random BLE Device"`.
- [x] 7.4 Guard controller wake detection and history recording in `src/main.cpp` with `wakeCooldownArmed` and `(int32_t)(wakeLast - wakeInhibitUntil) >= 0` so sightings arriving during the 15,000 ms cooldown cannot trigger power-on or write to `wakeHist` after cooldown expires.
- [x] 7.5 Harden NVS config storage in `include/config.h` and `src/config.cpp` with `g_cfgMutex` (`std::recursive_mutex`), `sanitizeName()` (32-byte UTF-8-safe cap), `normalizeTransport()`, 24-bit `cod` masking, `putString` verification (`remove()` when clearing `wakeAddr`), single-session `saveControllersAndBlocklistNvs()` with rollback on failure, `isGenericControllerName()`, and boot reconciliation.
- [x] 7.6 Update `src/portal.cpp` to validate `transport`, default empty `transport` to `"ble"` on BLE-only targets, inherit `wakeHistory` metadata regardless of custom `name`, preserve stored labels on re-block, ignore generic controller placeholders, pass optional `name` in `/api/select`, and return `500` on NVS persistence failures.
- [x] 7.7 Update `src/main.cpp` to ignore generic bound controller placeholders (`isGenericControllerName()`) when resolving wake history labels so `advName` and IEEE OUI/CoD identification run on ESP32-C3 BLE targets.
- [x] 7.8 Fix Portal UI in `app/index.html` with flex-truncated `.ctrl-title` / `.ctrl-name` rows so transport tags never clip on mobile, clear `#subtitle` and BLE selection when unbound, emit BLE `"No controller selected"` warning, pass selected BLE device name on save, clear `editingMac` on block/unblock, and eliminate all remaining `alert()` calls.
