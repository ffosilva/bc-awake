# Proposal

## Why

Whenever a user pairs a new game controller with the BC250 host PC, they currently must also boot BC Awake into Setup Mode and explicitly bind the controller's MAC address before it can wake the board. Adding an opt-in "wake on any paired controller" toggle lets Dual-Mode ESP32 targets wake whenever a controller attempts to connect to the impersonated host Bluetooth MAC address, while filtering out noisy undirected BLE advertisements and non-controller Classic devices.

## What Changes

- Add an opt-in `wakeAnyController` boolean setting (default `false`) persisted in NVS under key `wakeAny` on Dual-Mode Classic+BLE ESP32 targets (`esp32dev`, `esp32cam`, `esp32cam-carrier`).
- When enabled in normal `STATE_OFF` operation, wake the host on:
  - Incoming Classic BR/EDR connection requests (`EVT_CONN_REQUEST`) targeting the impersonated host MAC whose Class of Device (CoD) identifies a controller, joystick, gamepad, or uncategorized HID peripheral (excluding audio/headphones, phones, computers, keyboards, mice, and keyboard/mouse combos).
  - Directed BLE advertisements (`ADV_DIRECT_IND`) targeting the impersonated host Public MAC address.
- Explicitly ignore all undirected BLE advertisements (`ADV_IND`, `ADV_NONCONN_IND`, `ADV_SCAN_IND`, `SCAN_RSP`) for unbound devices when `wakeAnyController` is enabled—even if they carry a gamepad appearance or broadcast frequently—so nearby noisy BLE devices never wake the board.
- Keep the existing Bound Controllers list additive and optional: when `wakeAnyController` is enabled and `hostAddr` is set, wake operates with 0 bound controllers, and any explicitly bound controllers continue to wake as before.
- Preserve all existing wake inhibitors (15 s post-shutdown/post-pairing cooldown, interactive pairing listener mode, and setup mode) and immediate HCI connection rejection without authentication.
- Expose `wakeAnyController` in `GET /api/status` and add authenticated `POST /api/bt/settings` to persist and synchronize it at runtime without rebooting (rejected with HTTP 400 on BLE-only targets).
- Add a checkbox, Save button, and inline status notice to the Setup Portal Bluetooth tab on Classic targets (hidden on BLE-only `esp32-c3-devkitm-1` targets). Suppress the "No controllers bound" warning when `wakeAnyController` is enabled.
- Update Classic BT provisioning evaluation (`isConfigured` and `loadConfig` auto-provisioning) and `wakeBegin()` so that a Classic device with `passHash`, `hostAddr`, and `wakeAnyController` enabled is considered configured and starts Bluetooth wake even with an empty bound controllers list.
- Exclude BLE-only targets (`esp32-c3-devkitm-1` / `WAKE_BLE`) from this feature because they do not impersonate the host adapter MAC address.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `controller-wake`: Extend wake detection and Dual-Mode host impersonation to support opt-in wake from any paired controller targeting the host MAC (filtered by BR/EDR controller CoD and BLE `ADV_DIRECT_IND` only, excluding undirected BLE broadcast traffic), additive with bound controllers, synchronized at runtime, and respecting all existing inhibitors.
- `configuration-storage`: Persist `wakeAnyController` under NVS key `wakeAny` (default `false`), allow Classic BT provisioning with `wakeAnyController` enabled and zero bound controllers, and reset `wakeAnyController` to `false` on factory reset.
- `setup-portal`: Report `wakeAnyController` in `GET /api/status`, add authenticated `POST /api/bt/settings`, add the Bluetooth tab toggle UI on Classic targets (hidden on BLE targets), and suppress the "No controllers bound" warning when `wakeAnyController` is enabled.

## Impact

- Firmware config: `include/config.h`, `src/config.cpp`
- Bluetooth wake layer: `include/bt_classic.h`, `src/bt_classic.cpp`, `src/wake_classic.cpp`
- Portal API: `src/portal.cpp`
- Portal UI: `app/index.html` (and auto-generated `include/portal_html.h` built by `scripts/build_html.py`)
- Unaffected targets: `esp32-c3-devkitm-1` (`WAKE_BLE`) behavior remains unchanged; `POST /api/bt/settings` returns HTTP 400 there and the UI control is hidden.
- Backward compatibility: `wakeAnyController` defaults to `false`, preserving existing behavior for all upgrades until explicitly enabled.
