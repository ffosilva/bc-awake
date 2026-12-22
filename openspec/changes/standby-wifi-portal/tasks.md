# Tasks

## 1. Configuration Storage

- [x] 1.1 Add `bool standbyPortal` (default `false`) and `setStandbyPortal(bool enable)` to `include/config.h` and `src/config.cpp` using NVS key `"standbyPortal"` (13 chars), and reset it in `resetConfig()`; verify key length <= 15 chars and clean compilation.

## 2. Portal Lifecycle, Auth Privacy, OTA Safety, and Deferred Network Apply

- [x] 2.1 Declare `portalServerStop()` and `portalIsOtaActive()` in `include/portal.h` and add mutex protection (`g_portalMutex`, `g_otaMutex`) in `src/portal.cpp`.
- [x] 2.2 Gate sensitive `GET /api/status` fields behind `authed(req)` and include `authenticated` boolean and `standbyPortal` (when authenticated).
- [x] 2.3 Implement `portalServerStop()` to stop pairing, abort active OTA, clear session token and deferred network actions, and call `server.end()`.
- [x] 2.4 Validate all fields in `POST /api/network` (including boolean `standbyPortal`) before mutating NVS, persist `standbyPortal`, and schedule ~800 ms deferred live network actions (`NET_ACTION_STOP_PORTAL`, `NET_ACTION_STOP_WIFI`, `NET_ACTION_RECONNECT_WIFI`) in `portalCheckRestart()` when in standby mode.
- [x] 2.5 Protect `handleUpdateUpload` / `handleUpdateResponse` with `g_otaMutex`, reject concurrent uploads, add 30 s stall timeout and failure recovery in `portalIsOtaActive()` that restores wake/discovery.

## 3. Network Wake, Main Loop, and Bluetooth Standby Support

- [x] 3.1 Update `src/network_wake.cpp` to start `portalServerBegin()` on Wi-Fi connect when `!isPortalSetupMode() && config.standbyPortal`, and call `portalServerStop()` on Wi-Fi disconnect and inside `networkWakeStop()` before stopping UDP/Wi-Fi.
- [x] 3.2 Update `src/main.cpp` to inhibit Bluetooth wake, WOL wake, and short power-button taps while `portalIsOtaActive()` is true.
- [x] 3.3 Update `src/wake_classic.cpp` (`wakeSetHostAddr` enables `btSetDiscovery(true)` only in setup mode) and `src/wake_ble.cpp` (passively populate `devs` during wake scan and clear `devs` in `wakeBegin`/`wakeStop`).

## 4. Web Interface (`app/index.html`)

- [x] 4.1 Add the opt-in `#standby-portal-enabled` checkbox and explanatory help text in the Network tab (`#wol-options`), and move `#btn-save-wol` + `#wol-msg` outside `#wol-fields` so disabling WOL can always be saved.
- [x] 4.2 Update JS for unauthenticated/authenticated `/api/status` handling, re-login prompt when `token && st.authenticated === false`, standby `standbyPortal` load/save/lock states, and mode-aware pairing modal notice.

## 5. Multi-Target Build Verification

- [x] 5.1 Build all four PlatformIO targets (`esp32dev`, `esp32cam`, `esp32cam-carrier`, `esp32-c3-devkitm-1`), verify `include/portal_html.h` is regenerated and all builds exit 0.
