# Tasks

## 1. Configuration & NVS Storage

- [x] 1.1 Add `bool wakeAnyController` (default `false`) to `Config` and declare `void setWakeAnyController(bool enable);` in `include/config.h`; verify `Config` initializer lists in `src/config.cpp` compile with the new field.
- [x] 1.2 Load/persist `wakeAnyController` under NVS key `"wakeAny"` (7 chars, `<= 15`) in `src/config.cpp`, reset it to `false` in `resetConfig()`, and verify key length is `<= 15` chars.
- [x] 1.3 Update `isConfigured()` and `loadConfig()` auto-provisioning in `src/config.cpp` for Classic BT targets (`!defined(WAKE_BLE)`) to accept `passHash`, `hostAddr`, and `(!config.controllers.empty() || config.wakeAnyController)`; verify BLE-only (`WAKE_BLE`) provisioning logic is unchanged.

## 2. Dual-Mode Bluetooth Wake Filtering

- [x] 2.1 Declare `void btSetWakeAny(bool on);` and `bool btIsControllerCod(uint32_t cod);` in `include/bt_classic.h`, and implement `wakeAny` state (guarded by `stMux`) plus `btIsControllerCod()` (`major == 0x05` and `(minor & 0x0F) == 0x01 || (minor & 0x0F) == 0x02 || minor == 0x00`) in `src/bt_classic.cpp`; verify `btResolveHeuristicName()` CoD minor bit checks align with the shifted values (`0x02` Gamepad, `0x01` Joystick).
- [x] 2.2 Update `EVT_CONN_REQUEST` handling in `src/bt_classic.cpp` so that when `!listenerActive` and the sender is not in `wakeAddrs[]`, `wakeAny && btIsControllerCod(cod)` marks `wakeLastSeen` and `wakeSeenEver` while still immediately rejecting the HCI connection request without authentication or remote name request; verify non-controller CoDs (audio, phone, keyboard, mouse, combo) do not set `wakeSeenEver`.
- [x] 2.3 Update `handleBleAdv()` in `src/bt_classic.cpp` so that when `!listenerActive` and the sender is not in `wakeAddrs[]`, `wakeAny && isDirected` marks `wakeLastSeen` and `wakeSeenEver` and leaves `BLE_DIRECT_REARM_MS` re-arming active, while ignoring all undirected advertisements (`!isDirected`) even with gamepad appearance; verify bound MAC matching still works for both directed and undirected advertisements.
- [x] 2.4 Update `wakeBegin()` and `wakeUpdateControllers()` in `src/wake_classic.cpp` to start BT wake when `hostAddr` is set and `(config.wakeAnyController || !config.controllers.empty() || !config.wakeAddr.isEmpty())`, and to call `btSetWakeAny(config.wakeAnyController)` so runtime updates take effect without rebooting; verify `wake_ble.cpp` remains unmodified.

## 3. Setup Portal API

- [x] 3.1 Add `doc["wakeAnyController"] = config.wakeAnyController;` to `handleStatus()` in `src/portal.cpp`; verify the field is present on both Classic and BLE targets.
- [x] 3.2 Add authenticated `POST /api/bt/settings` handler in `src/portal.cpp` (registered via `AsyncCallbackJsonWebHandler`) that returns `401` when unauthenticated, `400` on `WAKE_BLE` targets (`!wakeNeedsHostAddr()`), `400` when `wakeAnyController` is missing or non-boolean, persists via `setWakeAnyController()`, calls `wakeUpdateControllers()`, and returns `200 {"ok":true}`.

## 4. Setup Portal UI

- [x] 4.1 Add the `#card-wake-any` card inside `#panel-bt` in `app/index.html` using the BC Awake palette and checkbox + Save button + inline `.msg` pattern matching the Power tab's `gracefulShutdown` card, explaining that any paired controller targeting the host Bluetooth MAC wakes the board, undirected BLE broadcasts are ignored, and bound controllers remain optional.
- [x] 4.2 Wire `#wake-any-enabled` and `#btn-save-wake-any` in `app/index.html` to load from `GET /api/status`, submit to `POST /api/bt/settings`, hide `#card-wake-any` on BLE-only targets (`!needsHost`), and show inline confirmation/error feedback; verify saving refreshes status and warnings.
- [x] 4.3 Update `renderWarnings()` and controller helper copy in `app/index.html` so that when `mode === "classic"` and `wakeAnyController` is enabled, the "No controllers bound" notice is suppressed while the missing adapter MAC warning and tab badge still appear if `hostAddr` is empty.

## 5. Build & Verification

- [x] 5.1 Build all four PlatformIO targets (`pio run -e esp32dev`, `pio run -e esp32cam`, `pio run -e esp32cam-carrier`, `pio run -e esp32-c3-devkitm-1`) and verify `scripts/build_html.py` regenerates `include/portal_html.h` and every environment links cleanly without errors.
- [x] 5.2 Inspect `git diff` across modified files to confirm no unintended changes outside scope and verify NVS key `"wakeAny"` is `<= 15` chars.
- [x] 5.3 Verify on Dual-Mode hardware (manual checklist): (a) enabling `wakeAnyController` with 0 bound controllers and `hostAddr` set exits setup and wakes on an unbound Classic gamepad/joystick and on a BLE `ADV_DIRECT_IND` directed to `hostAddr`; (b) Classic headphones/phone/keyboard/mouse and ambient undirected BLE advertisements do not wake the board; (c) disabling `wakeAnyController` restores bound-only wake without reboot; (d) 15 s cooldown, pairing listener, and setup mode still inhibit wake; (e) `POST /api/bt/settings` enforces 401/400 validation and is hidden/rejected on `esp32-c3-devkitm-1`.
