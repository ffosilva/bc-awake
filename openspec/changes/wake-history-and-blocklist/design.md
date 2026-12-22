# Design

## Context

In normal `STATE_OFF` operation, Dual-Mode ESP32 targets (`src/bt_classic.cpp`) impersonate the BC250's Public adapter MAC via raw HCI (`EVT_CONN_REQUEST` + passive BLE scanning) and BLE-only targets (`src/wake_ble.cpp`) passively scan via NimBLE. Once a wake matches, `src/main.cpp` transitions immediately to `STATE_BOOTING`, shutting down Bluetooth/Wi-Fi radios. The HTTP setup portal (`src/portal.cpp`) runs exclusively in Setup Mode (after reboot), so any wake history and blocklist must persist in NVS (`Preferences` namespace `"bc250"`).

Device identification currently exists only as `btResolveHeuristicName(mac, cod)` inside `src/bt_classic.cpp` with ~20 gamepad OUIs and a narrow CoD check, leaving `wake_ble.cpp` and non-gamepad Classic devices unidentified.

See `proposal.md` for motivation and scope.

## Goals / Non-Goals

**Goals:**
- Persist the last 5 unique Bluetooth wake MAC addresses (newest first) across reboots into Setup Mode.
- Provide useful offline device identification (saved name, BLE advertised name, manufacturer OUI, Classic CoD category, and random BLE address detection) shared by firmware logs and the portal UI.
- Enforce a persistent 16-entry Bluetooth MAC blocklist across both Classic+BLE and BLE-only targets without requiring reboots for updates.
- Keep bound controllers and blocklist mutually exclusive so users never face conflicting allow/block states.

**Non-Goals:**
- Recording Wake-on-LAN or physical button power-ons (Bluetooth-only).
- Adding wall-clock timestamps (no offline RTC), online OUI lookups, or wake-time BR/EDR Remote Name Requests.
- Resolving rotating BLE Resolvable Private Addresses (requires host IRKs).

## Decisions

### 1. Approaches Considered for Identification (Chosen: Curated On-Device Lookup)

| Approach | Summary | Trade-off |
|---|---|---|
| **Approach 1: IEEE-derived curated on-device lookup (chosen)** | Generate `include/bt_oui_table.h` from the official IEEE MA-L OUI registry via `scripts/gen_oui_table.py` (8,616 OUI entries across 44 consumer/controller/PC/audio/chipset vendor rules) and use binary search + full Classic CoD table in `bt_identify.cpp`. Firmware resolves and persists the label at wake time. | ~34.5 KB flash (packed `uint32_t` entries), single source of truth shared between portal UI and serial logs, works identically on ESP32 and ESP32-C3. Obscure vendors outside the 44 rules fall back to CoD category / BLE tag. |
| **Approach 2: Compressed OUI table in portal JS** | Firmware stores raw MAC/transport/CoD/advName; `app/index.html` bundles hundreds of vendors and resolves names client-side. | Recognizes more obscure chip vendors offline, but inflates portal bundle size, duplicates identification logic from `bt_classic.cpp`, and omits vendor names from serial logs. |

*Rejected alternatives*: Online OUI API (no internet in Setup Mode SoftAP) and live BR/EDR Remote Name Requests at wake time (adds latency to boot and cannot query BLE `ADV_DIRECT_IND`).

### 2. Shared Identification Module (`include/bt_identify.h`, `src/bt_identify.cpp`, `include/bt_oui_table.h`)

Compiled on all four PlatformIO targets (no target-specific exclusion in `platformio.ini`). `btResolveHeuristicName(mac, cod, isBle, isRandomAddr)` in `src/bt_classic.cpp` delegates directly to `btIdentifyDevice()`.

`scripts/gen_oui_table.py` reads the IEEE MA-L registry CSV (`oui.csv`) offline and generates `include/bt_oui_table.h` containing `kBtOuiVendors[]` (44 rules, each with display name, optional `controllerLabel`, and `gamingOnly` flag) and `kBtOuiTable[]` (8,616 packed `uint32_t` `(oui24 << 8) | vendorIndex` entries sorted ascending for binary search, ~34.5 KB in flash; validated `<= 255` vendors and `<= 20000` entries).

Identification API & rules:
- `const char *btLookupManufacturer(const char *mac);` — binary searches `kBtOuiTable`; returns `nullptr` if `btIsLocallyAdministeredMac(mac)` is true (random/locally administered MACs are not IEEE-assigned OUIs).
- `const char *btCodCategory(uint32_t cod);` — full Classic major/minor decoding:
  - Major `0x05` (Peripheral): `sub == 0x02` → `Gamepad`, `sub == 0x01` → `Joystick`, `minor & 0x30 == 0x30` → `Keyboard/Mouse`, `minor & 0x10` → `Keyboard`, `minor & 0x20` → `Mouse`, else `Peripheral`.
  - Major `0x04` → `Audio`, `0x02` → `Phone`, `0x01` → `Computer`, `0x07` → `Wearable`, `0x00` → unknown.
- `bool btIsLocallyAdministeredMac(const char *mac);` — checks bit 1 (`0x02`) of the first MAC octet as a fallback when HCI `Address_Type` is unavailable.
- `String btIdentifyDevice(const char *mac, uint32_t cod, const char *advName, bool isBle, bool isRandomAddr = false);` — priority chain:
  1. Saved non-generic bound controller name (`!isGenericControllerName(c.name)` — ignores placeholders such as empty, `"Controller"`, `"Wireless Controller"`, or `"Controller N"` so ESP32-C3 BLE wakes fall through to `advName` / OUI).
  2. Trimmed `advName` (when non-empty).
  3. Random-address check (`isRandomAddr` from HCI/NimBLE `Address_Type & 0x01`, or `btIsLocallyAdministeredMac(mac)`): skips OUI vendor lookup; returns `Random BLE Device` if `isBle`, or continues to CoD category for Classic.
  4. Controller label when vendor has `controllerLabel` and either `isControllerCod(cod)` (`cod != 0` Peripheral Gamepad/Joystick/uncategorized) or `cod == 0 && vendor->gamingOnly` (Sony Interactive, Nintendo, Valve, 8BitDo — preventing `cod == 0` Microsoft BLE laptops/mice from being mislabeled as Xbox controllers).
  5. `<Vendor> · <CoD category>` when both vendor and CoD category are known.
  6. `<Vendor>` alone when only vendor is known (BLE labels stay vendor-only because the portal UI displays a separate `BLE` transport tag).
  7. `<CoD category>` alone, or fallback `BLE Device` / `Bluetooth Device`.

### 3. NVS Schema, Validation & Flash Wear

Two new keys under namespace `"bc250"` (both strictly `<= 15` characters):
- `"wakeHist"` (8 chars): JSON array of up to `MAX_WAKE_HISTORY = 5` objects `{ "mac": "...", "name": "...", "tr": "classic"|"ble", "cod": 123 }`.
- `"blocklist"` (9 chars): JSON array of up to `MAX_BLOCKLIST = 16` objects `{ "mac": "...", "name": "...", "tr": "classic"|"ble"|"", "cod": 123 }`.

Input sanitization caps `name` at `MAX_DEVICE_NAME_LEN = 32` bytes (control chars `< 0x20` replaced with space, UTF-8-safe truncation without splitting multi-byte sequences), normalizes `transport` to `"classic"`, `"ble"`, or `""`, and masks `cod` to 24 bits (`cod & 0xFFFFFF`).

Worst-case footprint with 32-byte names is ~541 B for `wakeHist` + ~1,729 B for `blocklist` (~2.3 KB total out of the 20 KB `nvs` partition), keeping each serialized key well under the ~4,000 B ESP-IDF NVS single-string value limit. Every NVS save verifies `putString(key, val) == val.length()` (and for empty `wakeAddr`, removes `"wakeAddr"` via `remove()` since `putString(key, "")` returns `0` in Arduino-ESP32); `addBlockedDevice()`, `removeBlockedDevice()`, `addController()`, `removeController()`, `renameController()`, and `setWakeAddr()` snapshot and roll back in-memory state if NVS persistence fails.

*Flash wear*: `recordWakeHistory()` is called strictly once inside `main.cpp` when an uninhibited Bluetooth wake actually triggers `powerOn()`—never on ignored, inhibited, cooldown, or duplicate-packet events. On `wakeHist` write failure, `recordWakeHistory()` logs a warning without rolling back power-on.

### 4. Mutual Exclusivity, Concurrency & Runtime Synchronization

- Shared `Preferences` access and config vectors in `src/config.cpp` are guarded by `static std::recursive_mutex g_cfgMutex` across `async_tcp` and `loopTask`.
- `saveControllersAndBlocklistNvs()` commits `"blocklist"`, `"controllers"`, and `"wakeAddr"` (in that order) within a single `prefs.begin(NS, false)` / `prefs.end()` session; `addBlockedDevice()`, `addController()`, and `setWakeAddr()` snapshot state and roll back on persistence failure.
- Boot reconciliation in `loadConfig()`: if a MAC appears in both `controllers` and `blocklist`, the blocklist wins—the MAC is removed from `controllers`, `wakeAddr` mirroring is updated, and both keys are persisted.
- `resetConfig()`: clears `config.wakeHistory` and `config.blocklist` in memory alongside `prefs.clear()`.
- `wakeUpdateControllers()` in both `src/wake_classic.cpp` and `src/wake_ble.cpp` pushes bound controllers, `wakeAny` (Classic only), and blocklist MACs into the radio mutex (`stMux` / `bleWakeMux`) so changes take effect immediately without rebooting.

### 5. Wake Source Capture, Parsing & Blocklist Check Order

In `include/wake.h`:
```cpp
struct WakeSource {
  char     mac[18];
  char     advName[33];
  uint32_t cod;
  bool     isBle;
  bool     isRandomAddr;
};
bool wakeSeen(unsigned long *lastSeenMs, WakeSource *source = nullptr);
```

- **Spinlock-safe MAC parsing**: `btSetWakeAddrs()` and `btSetBlocklist()` parse colon-delimited MACs into stack buffers using zero-allocation `parseMacLe()` *before* entering `portENTER_CRITICAL(&stMux)`, performing only `memcpy` inside the critical section.
- **Check order in `EVT_CONN_REQUEST`, `handleBleAdv()`, and `WakeScanCallbacks::onResult()`**:
  1. Skip wake matching when `listenerActive` is true (so interactive pairing listener still captures blocked MACs and `isBle`/`isRandomAddr` for intentional re-binding).
  2. Check `blocklist` **first**. If blocked: do not update `wakeSeenEver` / `wakeLastSeen` / `wakeSource`. On Classic BR/EDR, still enqueue `OP_REJECT_CONN_REQ` immediately. On Dual-Mode BLE, still schedule `BLE_DIRECT_REARM_MS` if `isDirected` so future directed ads from *non-blocked* devices remain detectable.
  3. Check `wakeAddrs[]` (bound controllers), then `wakeAny` (Dual-Mode Classic CoD or BLE `isDirected`).
  4. On match, store `wakeSource` (`mac`, `cod`, `advName`, `isBle`, `isRandomAddr` from HCI `Address_Type & 0x01` or NimBLE `getAddress().getType() & 0x01`) under the same critical section as `wakeLastSeen` and `wakeSeenEver`.
- **Stale state guard**: Clear `wakeSeenEver = false` and zero `wakeLastSource` in `btEnd()` (matching `wake_ble.cpp::wakeStop()`) so a prior wake source can never carry over across radio restarts.
- **Cooldown sighting rule & recording in `main.cpp`**: Track `wakeCooldownArmed` alongside `wakeInhibitUntil`; require `(int32_t)(wakeLast - wakeInhibitUntil) >= 0` whenever a cooldown was armed so packets arriving inside the last 4 s of the 15,000 ms cooldown never trigger `powerOn()` or `recordWakeHistory()` once cooldown expires. When an uninhibited post-cooldown Bluetooth wake occurs, resolve the label (non-generic bound controller name if present, else `btIdentifyDevice(...)`), call `recordWakeHistory(...)`, log `[WAKE]`, and invoke `powerOn("controller present", now)`.

### 6. Portal API & UI

- `GET /api/status`:
  - `wakeHistory`: array of `{ mac, name, transport, cod, blocked }` (with `blocked` computed dynamically against `config.blocklist`).
  - `blocklist`: array of `{ mac, name, transport, cod }`.
- `POST /api/bt/blocklist/add`: auth (`401`), valid MAC (`400`), capacity <= 16 (`400`), optional `name`/`transport`/`cod`; if `name` is omitted, looks up matching `wakeHistory` entry or `btIdentifyDevice()`. Calls `addBlockedDevice()` + `wakeUpdateControllers()`, returns `200 {"ok":true}`.
- `POST /api/bt/blocklist/remove`: auth (`401`), MAC lookup (`404` if not found). Calls `removeBlockedDevice()` + `wakeUpdateControllers()`, returns `200 {"ok":true}`.
- UI (`app/index.html`): Add `#card-wake-history` and `#card-blocklist` inside `#panel-bt` (visible on both Classic and BLE-only targets), styled with BC Awake card surface `#1f222a`, border `#2c323e`, electric blue `#0e92f6`, neon cyan `#38e1ed`, and foreground `#e6edf3`. All actions use inline buttons and inputs with `.msg` feedback—zero browser-native dialogs. Blocking from a wake row or manually refreshes `/api/status` so recent wakes, blocklist, bound controllers, and warning notices stay synchronized.

## Risks / Trade-offs

- **[Risk] BLE Resolvable Private Addresses (RPAs) rotate over time** → Blocking one random MAC only blocks that address until the device rotates it. *Mitigation*: Flag locally administered/random addresses in identification (`Random BLE Device`) and show a short helper note in the Blocked devices card.
- **[Risk] BLE `ADV_DIRECT_IND` carries no CoD or device name** → Identification relies on saved non-generic bound name or IEEE OUI (when not a random address). *Mitigation*: Fall back cleanly to `<Manufacturer>` (with `BLE` transport tag in UI), `BLE Device`, or `Random BLE Device`; restrict `cod == 0` controller-name promotion to gaming-only OUIs so general-purpose vendors (e.g., Microsoft) are not falsely labeled as gamepads.
- **[Risk] Vendors outside the 44 IEEE MA-L brand rules** → Unlisted vendors show no brand prefix. *Mitigation*: Still show Classic CoD category or `BLE` tag plus the full MAC address so the user can recognize and block it.
- **[Risk] NVS fragmentation or space pressure** → *Mitigation*: Hard caps (`MAX_WAKE_HISTORY = 5`, `MAX_BLOCKLIST = 16`), 32-byte name cap, and compact JSON keys keep worst-case total storage around ~2.3 KB out of the 20 KB `nvs` partition, with `putString` verification and rollback on failure.
- **[Risk] Thread safety between HCI/NimBLE task and Arduino loop** → *Mitigation*: Guard `wakeAddrs`, `wakeAny`, `blocklist`, and `wakeSource` under existing `stMux` (Classic) and `bleWakeMux` (BLE) critical sections, copying `wakeSource` out atomically in `btWakeSeen()` / `wakeSeen()`.

## Migration Plan

- Absent `wakeHist` and `blocklist` keys in NVS load as empty vectors; no migration step required.
- Upgrading preserves all existing bound controllers, `wakeAnyController`, Wi-Fi, and password settings.
- Rollback requires no NVS changes; older firmware ignores the two new keys.
