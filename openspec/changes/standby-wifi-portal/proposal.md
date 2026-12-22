# Proposal

## Why

The web portal is currently restricted to Setup Mode over SoftAP (`192.168.4.1`), requiring users to physically hold the case power button for 8 seconds and switch Wi-Fi networks whenever they want to manage controllers, inspect wake history/blocklists, adjust settings, or install OTA firmware updates. Allowing opt-in access to the portal by IP address while the BC250 is turned off (`STATE_OFF`) and connected to Wi-Fi for Wake-on-LAN avoids that friction while keeping Wi-Fi and Bluetooth completely disabled whenever the BC250 is booting or running.

## What Changes

- Add an opt-in `standbyPortal` setting (disabled by default, NVS key `standbyPortal`, 13 chars) inside the Network tab's Wake-on-LAN section to run the full web portal on port 80 over Wi-Fi Station IP while the host is in `STATE_OFF` and Wi-Fi is connected.
- Keep Wi-Fi and Bluetooth completely powered off during `STATE_BOOTING` and `STATE_ON`, cleanly stopping the web server (`server.end()`), aborting any active pairing/OTA session, and clearing the session token before Wi-Fi powers down or disconnects.
- Restrict unauthenticated `GET /api/status` responses to minimal public boot/login fields (`version`, `target`, `passwordSet`, `configured`, `setupMode`, `mode`, `needsHost`, `boardState`, `authenticated: false`), returning saved SSID, MACs, controllers, wake history, and blocklist only when authenticated.
- Protect OTA firmware uploads in standby by inhibiting Bluetooth wake, Wake-on-LAN, and short power-button taps during active uploads, with a 30-second stall timeout that aborts stalled uploads and restores wake.
- Apply Network tab edits saved from standby Wi-Fi live (~800 ms after replying HTTP 200) by stopping the portal server, stopping Wi-Fi, or reconnecting Wi-Fi without rebooting Bluetooth.
- Adapt Bluetooth discovery/pairing for standby mode: update the Classic BT pairing modal lock notice for standby, avoid starting continuous Classic inquiry discovery on `hostAddr` updates outside Setup Mode, and populate the BLE discovered device list passively from the standby wake scan on ESP32-C3.
- **Out of Scope**: Exposing the web portal or wireless radios while `STATE_BOOTING` or `STATE_ON`, mDNS (`bc-awake.local`) advertisement, HTTPS/TLS, connecting to Wi-Fi when Wake-on-LAN is disabled, and remote power-on/power-off/shutdown endpoints.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `configuration-storage`: Add `standbyPortal` boolean persistence (`standbyPortal`, default `false`) and reset it to `false` on factory reset.
- `network-wake`: Manage the standby web server lifecycle on Wi-Fi connect, disconnect, and power-state transitions in `STATE_OFF` (IP access only, no mDNS), and apply standby Network edits live without interrupting Bluetooth.
- `power-control`: Inhibit short power-button taps while `STATE_OFF` during an active OTA firmware update.
- `setup-portal`: Allow opt-in standby Wi-Fi portal operation in `STATE_OFF`, gate sensitive `GET /api/status` fields behind authentication, support `standbyPortal` in `POST /api/network` and Network UI, protect OTA uploads with wake inhibition and a 30-second stall timeout, and adapt Bluetooth discovery and pairing UI for standby mode.

## Impact

- Configuration: `include/config.h`, `src/config.cpp`
- Portal & OTA lifecycle: `include/portal.h`, `src/portal.cpp`, `app/index.html` (and generated `include/portal_html.h`)
- Network wake & main loop: `src/network_wake.cpp`, `src/main.cpp`
- Bluetooth wake targets: `src/wake_classic.cpp`, `src/wake_ble.cpp`
- Backward compatibility: absent `standbyPortal` NVS key defaults to `false`, preserving current headless Wake-on-LAN behavior until opted in.
