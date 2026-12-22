# Design

## Context

See [proposal.md](file:///Users/ffosilva/repos/ffosilva/bc-awake/openspec/changes/standby-wifi-portal/proposal.md) and [2026-12-22-standby-wifi-portal-design.md](file:///Users/ffosilva/repos/ffosilva/bc-awake/docs/superpowers/specs/2026-12-22-standby-wifi-portal-design.md) for motivation and requirements.

Currently, `portalServerBegin()` is called only inside `portalBegin()` (Setup Mode SoftAP), while `networkWakeLoop()` operates strictly headless in `STATE_OFF`. When the BC250 powers on (`STATE_BOOTING` or `STATE_ON`), `setState()` tears down both Bluetooth (`wakeStop()`) and Wi-Fi (`networkWakeStop()`). `ESPAsyncWebServer` runs callbacks on the AsyncTCP background task while `normalLoop()` runs on Arduino's `loopTask`.

## Goals / Non-Goals

**Goals:**
- Expose the full portal on port 80 over Wi-Fi STA IP in `STATE_OFF` when both `wolEnabled` and opt-in `standbyPortal` are true.
- Guarantee clean server teardown before Wi-Fi powers off or disconnects, with zero radio or TCP server activity during `STATE_BOOTING` and `STATE_ON`.
- Make shared state between AsyncTCP callbacks and `loopTask` thread-safe (`g_portalMutex`, `g_otaMutex`).
- Protect OTA firmware updates against accidental wake or button power-on, with automatic stall recovery.
- Gate sensitive `GET /api/status` fields behind authentication (`X-Auth-Token`).
- Apply standby Network tab changes live (~800 ms after HTTP 200) without interrupting Bluetooth.

**Non-Goals:**
- mDNS advertisement, HTTPS/TLS, portal access while BC250 is ON, Wi-Fi without Wake-on-LAN, or remote power control actions.

## Decisions

### 1. Persistent Setting & NVS Key (`standbyPortal`)
- Add `bool standbyPortal = false` to `Config`, stored under key `"standbyPortal"` (13 characters <= 15 char NVS limit) in namespace `"bc250"`.
- Default is `false` so existing installations keep headless Wake-on-LAN until opted in.

### 2. Managed Standby Web Server Lifecycle (`portalServerBegin()` / `portalServerStop()`)
- In `networkWakeLoop()`, when `WiFi.status() == WL_CONNECTED` in normal mode `STATE_OFF`: if `config.standbyPortal` is true, call `portalServerBegin()`; when Wi-Fi disconnects, call `portalServerStop()`.
- In `networkWakeStop()` (called on `STATE_OFF -> STATE_BOOTING`/`STATE_ON` and live network teardown): call `portalServerStop()` *before* `stopUdpListeners()` / `WiFi.disconnect(true)` / `WiFi.mode(WIFI_OFF)`.
- `portalServerStop()` stops pairing (`portalPairingStop()`), aborts any in-flight `Update` under `g_otaMutex`, clears `g_token` and any pending deferred network action under `g_portalMutex`, and calls `server.end()` if `g_serverStarted` is true.
- *Alternative considered:* Leaving `server` permanently bound across Wi-Fi power cycles (pre-v2.0.0 behavior). Rejected to avoid stale LwIP listening PCBs and lingering server state while the BC250 is running.

### 3. Live Deferred Network Reconfiguration (`handleNetwork()` + `portalCheckRestart()`)
- `POST /api/network` validates `wolEnabled`, `standbyPortal` (must be boolean if provided), `bc250Mac`, and `hostname` *before* writing anything to NVS.
- When `!g_portalSetupMode`, `handleNetwork()` compares old vs. new values and schedules a ~800 ms deferred action (`NET_ACTION_STOP_WIFI`, `NET_ACTION_RECONNECT_WIFI`, or `NET_ACTION_STOP_PORTAL`) executed on `loopTask` inside `portalCheckRestart()`, allowing the HTTP 200 response to flush cleanly before tearing down or reconnecting Wi-Fi/port 80 without touching Bluetooth.
- *Alternative considered:* Rebooting the ESP32 on any standby Network edit. Rejected to avoid interrupting Bluetooth wake.

### 4. Thread-Safe OTA Wake Inhibition & 30s Stall Timeout
- `g_otaMutex` guards `Update.*` operations, `g_otaActive`, `g_otaRebootPending`, and `g_otaLastChunkAt`.
- `portalIsOtaActive()` is checked by `normalLoop()` in `src/main.cpp` to inhibit Bluetooth wake, WOL wake, and short power-button taps while `STATE_OFF`.
- If `!g_otaRebootPending` and `(millis() - g_otaLastChunkAt) >= 30000`, `portalIsOtaActive()` aborts `Update`, clears `g_otaActive`, and restores wake (`wakeSetConnectable(true)` in standby or `wakeSetDiscovery(true)` in setup mode) so a dropped upload never strands the board.
- Concurrent uploads starting at `index == 0` while `g_otaActive` is true are ignored without corrupting the active session.

### 5. Status Privacy & Standby Bluetooth Adaptations
- `handleStatus()` reads `authed(req)` under `g_portalMutex` and always emits minimal boot/login fields plus `authenticated: bool`; all saved credentials, MACs, controllers, wake history, and blocklist are emitted only when `authenticated` is true.
- On Classic BT targets, `wakeSetHostAddr()` only enables `btSetDiscovery(true)` when `isPortalSetupMode()` is true, keeping standby mode free of continuous inquiry scans.
- On BLE targets (`esp32-c3-devkitm-1`), `WakeScanCallbacks::onResult()` also calls `recordBleDevice()` (protected by `devsMux`) so `/api/devices` is populated during standby without changing scan duty cycle; `devs` is cleared in `wakeBegin()`/`wakeStop()`.

## Risks / Trade-offs

- **Plain HTTP on LAN:** Traffic (including login/OTA) is unencrypted HTTP on the local network. → Mitigation: opt-in checkbox off by default, minimal unauthenticated `/api/status` surface, single-session token cleared on Wi-Fi disconnect/power-on.
- **Router IP assignment under `bc250Mac`:** In `STATE_OFF`, Wi-Fi STA adopts `bc250Mac` for WOL magic packets, so DHCP leases follow `bc250Mac` rather than the ESP32 factory MAC. → Mitigation: documented clearly in UI help text; no mDNS needed.
- **AsyncTCP callback vs `loopTask` races:** `handleUpdateUpload`, `handleNetwork`, `authed`, and `portalServerStop` run across two tasks. → Mitigation: `g_portalMutex` and `g_otaMutex` protect shared state and `Update` lifecycle, with deferred Wi-Fi/server teardown running on `loopTask`.
