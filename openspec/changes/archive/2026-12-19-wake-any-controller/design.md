# Design

## Context

On Dual-Mode ESP32 targets (`esp32dev`, `esp32cam`, `esp32cam-carrier`), `src/bt_classic.cpp` runs raw-HCI (VHCI) without a Bluedroid host stack, impersonating the BC250's Public Bluetooth MAC (`hostAddr`) while the host is in `STATE_OFF`. It currently receives:

- BR/EDR `EVT_CONN_REQUEST` (0x04), containing the peer `BD_ADDR` and 24-bit Class of Device (`cod`). Requests are always rejected immediately with `OP_REJECT_CONN_REQ` (`0x0F`) before authentication so pairing stays intact.
- BLE `EVT_LE_META` (0x3E) with both `LE_SUBEVT_DIR_ADV_REPORT` (0x0B, filtered by `directAddrType` `0x00`/`0x02` and `directAddrLe == currentHostMacLe`) and `LE_SUBEVT_ADV_REPORT` (0x02, where `evtType == LE_ADV_DIRECT_IND` indicates a directed ad). After any directed ad, `BLE_DIRECT_REARM_MS` (1000 ms) toggles LE scan enable off/on so repeated directed advertisements remain detectable.

In normal mode (`!listenerActive`), both paths currently mark wake presence only when the sender MAC is in `wakeAddrs[]` (loaded from `config.controllers`, max 8 entries). BLE-only targets (`esp32-c3-devkitm-1` / `WAKE_BLE`) use `src/wake_ble.cpp` (NimBLE) and do not impersonate a host adapter MAC.

See `proposal.md` for motivation and scope.

## Goals / Non-Goals

**Goals:**
- Allow Dual-Mode ESP32 targets to wake on any paired game controller attempting to connect to the impersonated host Bluetooth MAC without binding each controller MAC manually.
- Exclude undirected BLE advertisements (high-volume ambient broadcasts) and non-controller Classic BR/EDR devices (audio, phones, computers, keyboards, mice) from wake-on-any triggers.
- Preserve additive compatibility with the existing Bound Controllers list, existing wake inhibitors, and existing setup mode / OTA behavior.
- Match existing configuration (`gracefulShutdown`) and portal UI patterns with zero impact on `WAKE_BLE` targets.

**Non-Goals:**
- Supporting wake-on-any on `esp32-c3-devkitm-1` (`WAKE_BLE`) targets, which cannot impersonate the host adapter MAC.
- Adding BLE GATT connection, bonding, or Bluedroid host stack support.
- Changing how interactive pairing listener mode (`listenerActive`) discovers devices.

## Decisions

### 1. Classic BR/EDR Filtering via Class of Device (`btIsControllerCod`)

When `wakeAny` is enabled and `!listenerActive`, an incoming `EVT_CONN_REQUEST` from an unbound MAC wakes the board only if `btIsControllerCod(cod)` returns `true`.

Per Bluetooth Core Spec Assigned Numbers (Class of Device):
- `major = (cod >> 8) & 0x1F` (bits 12..8)
- `minor = (cod >> 2) & 0x3F` (bits 7..2)

For Major Device Class `0x05` (Peripheral), the Minor Device Class encodes:
- Bits 5..4 (`minor & 0x30`): Keyboard (`0x10`), Pointing device/Mouse (`0x20`), Combo (`0x30`), or neither (`0x00`).
- Bits 3..0 (`minor & 0x0F`): Uncategorized (`0x00`), Joystick (`0x01`), Gamepad (`0x02`), Remote control (`0x03`), etc.

| Device Type | `major` | `minor` | Matches `btIsControllerCod`? |
|---|---|---|---|
| Gamepad (e.g. DualSense, DS4, Xbox BT, 8BitDo) | `0x05` | `0x02` (`minor & 0x0F == 0x02`) | Yes |
| Joystick | `0x05` | `0x01` (`minor & 0x0F == 0x01`) | Yes |
| Uncategorized HID Peripheral | `0x05` | `0x00` | Yes |
| Keyboard | `0x05` | `0x10` | No |
| Mouse / Pointing Device | `0x05` | `0x20` | No |
| Keyboard + Mouse Combo | `0x05` | `0x30` | No |
| Audio/Video (headphones, speakers) | `0x04` | any | No |
| Phone | `0x02` | any | No |
| Computer | `0x01` | any | No |

Rule:
```cpp
bool btIsControllerCod(uint32_t cod) {
  uint8_t major = (cod >> 8) & 0x1F;
  uint8_t minor = (cod >> 2) & 0x3F;
  if (major != 0x05) return false;
  uint8_t sub = minor & 0x0F;
  return (sub == 0x01) || (sub == 0x02) || (minor == 0x00);
}
```

*Note on existing bug*: `btResolveHeuristicName()` in `src/bt_classic.cpp` currently checks `minor & 0x08` and `minor & 0x04` after already shifting `cod >> 2` (which tests bits 5 and 4—actually matching Keyboard/Mouse bits rather than Gamepad/Joystick `0x02`/`0x01`). Sharing `minor & 0x0F` or fixing those two masks prevents inconsistent heuristic labeling during pairing.

*Alternative considered*: Matching all `EVT_CONN_REQUEST` regardless of CoD. Rejected because paired Bluetooth headphones, speakers, or phones trying to auto-reconnect to the PC would wake it unintentionally.

### 2. BLE Filtering Strictly to Directed Advertisements (`ADV_DIRECT_IND`)

In `handleBleAdv()`, when `!listenerActive`:
- Bound MAC matching stays unchanged: any advertisement (directed or undirected) from a MAC in `wakeAddrs[]` sets `isWake = true`.
- `wakeAny` matching triggers **only** when `isDirected == true`:
  - `LE_SUBEVT_DIR_ADV_REPORT` (0x0B): `directedToUs` is already computed as `(directAddrType == 0x00 || directAddrType == 0x02) && memcmp(directAddrLe, currentHostMacLe, 6) == 0`.
  - `LE_SUBEVT_ADV_REPORT` (0x02, fallback): `evtType == LE_ADV_DIRECT_IND` (HCI filters directed advertisements to our Public BD_ADDR when own address type is Public and filter policy is `0x00`).
- Undirected advertisements (`ADV_IND`, `ADV_NONCONN_IND`, `ADV_SCAN_IND`, `SCAN_RSP`) are ignored for `wakeAny` even if `adHasGamepadAppearance()` is true. This prevents ambient BLE devices broadcasting gamepad service data or spamming high-rate advertisements from falsely waking the board.
- Existing `BLE_DIRECT_REARM_MS` re-arming stays active for every `isDirected` packet so repeated wakes work reliably after cooldown expiry.

*Alternative considered*: Matching undirected BLE advertisements carrying HID Gamepad appearance (`0x03C4` / `0x03C3`). Rejected because undirected ads are broadcast to all listeners (not targeted to the host MAC) and noisy nearby devices could spoof or flood those packets.

### 3. Additive Interaction with Bound Controllers List

- `wakeAnyController` does not disable or replace `config.controllers`.
- A device wakes if `matchesBoundList || (wakeAny && eligibleUnboundAttempt)`.
- Users who have a BLE controller that only broadcasts undirected ads (or an unusual Classic controller with a non-Peripheral CoD) can still bind its MAC explicitly while keeping `wakeAnyController` enabled for everything else.

### 4. Configuration Storage & Provisioning

- Add `bool wakeAnyController` (default `false`) to `Config` in `include/config.h` and `setWakeAnyController(bool enable)` in `src/config.cpp`.
- NVS key under namespace `"bc250"`: `"wakeAny"` (7 characters, well within the 15-character ESP-IDF `NVS_KEY_NAME_MAX_SIZE` limit).
- `resetConfig()` resets `wakeAnyController` to `false`.
- On Classic targets (`!defined(WAKE_BLE)`):
  - `isConfigured()` and `loadConfig()` auto-provisioning accept `config.passHash.length() > 0 && config.hostAddr.length() > 0 && (!config.controllers.empty() || config.wakeAnyController)`.
  - `wakeBegin()` in `src/wake_classic.cpp` enables BT wake whenever `hostAddr` is non-empty and `(config.wakeAnyController || !config.controllers.empty() || !config.wakeAddr.isEmpty())`.
  - `wakeUpdateControllers()` also calls `btSetWakeAny(config.wakeAnyController)` so runtime changes apply immediately without rebooting.

### 5. Portal API & UI

- `GET /api/status` adds `doc["wakeAnyController"] = config.wakeAnyController;` (included on all targets; always `false` on `WAKE_BLE`).
- `POST /api/bt/settings` (registered via `AsyncCallbackJsonWebHandler` in `src/portal.cpp`):
  - Checks `authed(req)` → `401 Unauthorized` if missing/invalid.
  - Checks `wakeNeedsHostAddr()` → `400 Bad Request` on `WAKE_BLE` targets.
  - Validates `o["wakeAnyController"].is<bool>()` → `400 Bad Request` if missing/wrong type.
  - Calls `setWakeAnyController(val)` and `wakeUpdateControllers()`, returns `200 {"ok":true}`.
- Portal UI (`app/index.html`):
  - Add a card (`#card-wake-any`, hidden when `!needsHost` / `mode !== "classic"`) in the Bluetooth tab using the BC Awake card surface (`#1f222a`), border (`#2c323e`), and accent (`#0e92f6`), mirroring the Power tab's `gracefulShutdown` checkbox + Save button + inline `.msg` pattern.
  - Copy clearly states that any game controller paired to the host PC targeting its Bluetooth MAC wakes the board without binding it individually, that undirected BLE broadcast packets are ignored, and that the bound controllers list remains optional.
  - In `renderWarnings(st)`: suppress the "No controllers bound" notice when `mode === "classic" && st.wakeAnyController` is true; keep the missing adapter MAC warning and tab badge whenever `hostAddr` is empty.
  - Update `#dev-sub` / `#ctrl-empty` helper copy slightly when `wakeAnyController` is enabled so users know individual bindings are optional.

### 6. Target Gating (`WAKE_BLE` Exclusion)

- `btSetWakeAny(bool on)` is declared in `include/bt_classic.h` and defined in `src/bt_classic.cpp` (only compiled for Dual-Mode targets).
- `src/wake_classic.cpp` invokes `btSetWakeAny(config.wakeAnyController)` inside `wakeUpdateControllers()`.
- `src/wake_ble.cpp` does not implement wake-on-any; `src/portal.cpp` rejects `POST /api/bt/settings` when `!wakeNeedsHostAddr()`.
- `app/index.html` hides `#card-wake-any` on BLE-only targets.

## Risks / Trade-offs

- **[Risk] BLE `ADV_DIRECT_IND` carries no Class of Device or Appearance field** → A non-controller bonded BLE device (e.g., BLE keyboard, mouse, or smartwatch) that sends directed advertisements specifically to the host PC's Public MAC could wake the board when `wakeAnyController` is enabled. *Mitigation*: Clearly document this limitation in the UI copy; users with bonded non-controller BLE peripherals that emit `ADV_DIRECT_IND` to the host MAC can disable `wakeAnyController` and bind controllers explicitly.
- **[Risk] Unusual Classic controllers advertising a non-Peripheral CoD (or non-standard minor bits)** → Those controllers would not match `btIsControllerCod()`. *Mitigation*: Because `wakeAnyController` is additive with the bound controllers list, users can bind any specific controller MAC manually to ensure it wakes.
- **[Risk] `ADV_DIRECT_IND` from a paired controller using a Random/Resolvable Private Address** → Handled naturally because `wakeAny` matches on the destination address (`directAddrLe == currentHostMacLe`), not the sender's address.
- **[Risk] `btLoop()` / HCI controller task race on `wakeAny` flag** → *Mitigation*: Guard reads/writes of `wakeAny` with the existing `stMux` critical section, matching `wakeAddrs` and `wakeAddrCount`.

## Migration Plan

- `wakeAnyController` defaults to `false` when the `wakeAny` NVS key is absent.
- Existing devices upgrading firmware experience zero behavior change until the user explicitly enables the checkbox and saves it in Setup Mode → Bluetooth tab.
- Rollback requires no NVS migration; older firmware ignores the unused `wakeAny` key.
