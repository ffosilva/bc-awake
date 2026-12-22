# Standby Wi-Fi Web Portal Design

- **Date:** 2026-12-22
- **Status:** Proposed (awaiting approval)

## Intent & Why

Allow accessing the full BC Awake web portal by IP address over the local Wi-Fi network while the BC250 is turned off (`STATE_OFF`) and connected for Wake-on-LAN, without needing to physically hold the power button for 8 seconds and switch to the SoftAP setup hotspot for day-to-day controller management, blocklist/history checks, settings edits, or OTA updates.

## Goals

- Add an opt-in checkbox (`standbyPortal`, off by default) inside the Network tab's Wake-on-LAN settings to expose the full web portal on port 80 over Wi-Fi STA while the BC250 is in `STATE_OFF` and Wi-Fi is connected.
- Keep Wi-Fi and Bluetooth completely powered off during `STATE_BOOTING` and `STATE_ON` (zero behavior change while the BC250 is running).
- Cleanly tear down the web server (`server.end()`), invalidate the session token, and stop pairing/OTA before disabling Wi-Fi on power-on or Wi-Fi disconnect.
- Protect OTA firmware uploads in standby by inhibiting Bluetooth wake, Wake-on-LAN, and short power-button taps during active uploads (with a 30-second stall timeout).
- Protect LAN privacy by returning only minimal public boot/login fields from unauthenticated `GET /api/status` requests, requiring `X-Auth-Token` for all saved settings, MACs, controllers, wake history, and blocklist.
- Apply Network tab edits live (after replying HTTP 200) without rebooting Bluetooth when editing from standby Wi-Fi.

## Non-Goals

- Exposing the web portal, Wi-Fi, or Bluetooth while the BC250 is booting or running.
- mDNS (`bc-awake.local`) advertisement (access is by IP address only).
- Remote power-on, force power-off, or shutdown buttons/endpoints.
- Connecting to Wi-Fi when Wake-on-LAN is disabled.
- HTTPS/TLS on the ESP32.

## Anti-Goals

- Leaving TCP listeners or background sockets open across Wi-Fi power-down/power-up cycles.
- Allowing a wake trigger or accidental short button press to power on the BC250 mid-OTA flash.
- Enabling LAN portal access by default on existing installations after an upgrade.

## Constraints

- All NVS keys must be 15 characters or fewer (`standbyPortal` is 13 chars under namespace `bc250`).
- Existing TX power caps (`AP_TX_POWER`) and ADC2 detach rules on `BOARD_ESP32CAM_CARRIER` remain untouched.
- Must compile cleanly for all 4 PlatformIO targets (`esp32dev`, `esp32cam`, `esp32cam-carrier`, `esp32-c3-devkitm-1`).
- Portal UI must adhere to the BC Awake dark palette (`#16171c` / `#1f222a` / `#0e92f6` / `#38e1ed`) and use no browser-native dialogs (`alert`/`confirm`/`prompt`).

## Approaches Considered

1. **Leave server permanently bound across Wi-Fi power cycles (dropped):** Pre-v2.0.0 pattern; risks stale LwIP PCBs/sockets and keeps server state alive while the BC250 is running.
2. **Approach A — Managed standby server with live updates (selected):** Start port 80 when Wi-Fi connects in `STATE_OFF`, stop it cleanly before Wi-Fi powers down, and apply Network tab edits live (~800 ms after HTTP 200) by stopping just the server or reconnecting Wi-Fi without rebooting Bluetooth. Chosen for smoother UX and zero Bluetooth wake interruption on Network edits.
3. **Approach B — Managed standby server with reboot on Network edits:** Same start/stop lifecycle, but reboots the ESP32 on any standby Network edit. Simpler teardown, traded off against a ~2-second blink in BT/WOL wake.

## Decided Behavior

- **Checkbox & default:** Inside the Network tab's Wake-on-LAN section, off by default (`standbyPortal = false`), gated on `wolEnabled && !wifiSsid.isEmpty()`. Also ensure the Network tab's Save button remains reachable when unchecking Wake-on-LAN so users can disable WOL cleanly.
- **Server lifecycle:** In normal mode `STATE_OFF`, `networkWakeLoop()` starts the web server when Wi-Fi connects and `config.standbyPortal` is true, and stops it on Wi-Fi disconnect. `networkWakeStop()` (called on transition out of `STATE_OFF`) stops the web server first (closing port 80, stopping pairing, aborting any running OTA, clearing session token) before disconnecting Wi-Fi and setting `WIFI_OFF`.
- **Status API privacy:** Unauthenticated `GET /api/status` returns only `version`, `target`, `passwordSet`, `configured`, `setupMode`, `mode`, `needsHost`, and `boardState`. Authenticated `GET /api/status` returns the full payload including `standbyPortal`.
- **OTA wake inhibition:** Active upload sets an OTA-active flag refreshed on each chunk with a 30-second stall timeout (auto-aborting stalled uploads and restoring wake). While active, Bluetooth wake, WOL wake, and short button power-on taps are inhibited.
- **Live Network edits in standby:** `POST /api/network` accepts `standbyPortal`, persists to NVS, returns `200 OK`, and schedules a ~800 ms deferred action when not in Setup Mode: stop Wi-Fi if WOL disabled or SSID cleared; reconnect Wi-Fi if SSID/password/MAC/hostname changed; stop only the web server if only `standbyPortal` was unchecked.
- **Bluetooth tab in standby:**
  - Classic BT targets: interactive pairing modal updates its notice in standby mode to explain wake is paused while listening (instead of "locked off while in setup mode"). Updating `hostAddr` in standby does not enable continuous Classic BT inquiry discovery (`btSetDiscovery(true)` only in Setup Mode).
  - BLE target (`esp32-c3-devkitm-1`): passive wake scan (`WakeScanCallbacks`) also populates the discovered device table so `/api/devices` works in standby without altering BLE scan duty cycle; failed/stalled OTA re-enables BLE wake scan.
- **Specs:** Update OpenSpec specs (`setup-portal`, `network-wake`, `configuration-storage`, `power-control`) during implementation to reflect the opt-in standby portal and authenticated status fields.

## Left to the Builder

- Exact deferred action state representation in `src/portal.cpp`, exact UI copy wording, and exact verification/build steps across all 4 targets.
