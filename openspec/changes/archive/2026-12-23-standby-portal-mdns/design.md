# Design

## Context

See [proposal.md](file:///Users/ffosilva/repos/ffosilva/bc-awake/openspec/changes/standby-portal-mdns/proposal.md) for motivation and [specs/network-wake/spec.md](file:///Users/ffosilva/repos/ffosilva/bc-awake/openspec/changes/standby-portal-mdns/specs/network-wake/spec.md) / [specs/setup-portal/spec.md](file:///Users/ffosilva/repos/ffosilva/bc-awake/openspec/changes/standby-portal-mdns/specs/setup-portal/spec.md) for behavior requirements.

Currently:
- `src/network_wake.cpp` configures `WiFi.setHostname(host)` using `config.hostname` (default `"bc-awake"`), binds WOL UDP listeners on ports 7 and 9, and calls `portalServerBegin()` on Wi-Fi Station connect when `!isPortalSetupMode() && isStandbyPortalEnabled()`.
- `ESPmDNS` was previously removed in `2026-10-19-isolate-setup-and-radios` (alongside continuous running-state Wi-Fi and port 25025 UDP discovery) and kept out of scope in `standby-wifi-portal`.
- `src/portal.cpp` (`portalCheckRestart()`) runs on Arduino's `loopTask` and executes deferred live network actions (`NET_ACTION_STOP_PORTAL`, `NET_ACTION_STOP_WIFI`, `NET_ACTION_RECONNECT_WIFI`) 800 ms after `POST /api/network` replies HTTP 200.
- `networkWakeStop()` is called on `STATE_OFF -> STATE_BOOTING`/`STATE_ON` transitions in `src/main.cpp` as well as on `NET_ACTION_STOP_WIFI` and `NET_ACTION_RECONNECT_WIFI`.

## Goals / Non-Goals

**Goals:**
- Advertise `<hostname>.local` and `_http._tcp` (port 80) via `ESPmDNS` automatically whenever the standby portal is active over Wi-Fi Station in `STATE_OFF`.
- Reuse existing `config.hostname` and `config.standbyPortal` with zero NVS schema changes.
- Ensure idempotent, leak-free `MDNS.end()` teardown before Wi-Fi disconnect/power-off and when `standbyPortal` is disabled live.
- Preserve uninterrupted Wake-on-LAN UDP listening (ports 7 and 9) and IP-based portal access even if mDNS initialization fails.

**Non-Goals:**
- mDNS over Setup SoftAP (`192.168.4.1`), in headless WOL-only mode (`standbyPortal == false`), or during `STATE_BOOTING` / `STATE_ON`.
- Adding a separate `mdnsEnabled` configuration flag or NVS key.
- Reintroducing UDP port 25025 broadcast discovery or HTTPS/TLS.

## Decisions

### 1. Gate mDNS Strictly on Standby Portal Lifecycle (No New NVS Setting)
- In `networkWakeLoop()` (`src/network_wake.cpp`), start mDNS inside the `connected && !g_wasConnected` branch only when `!isPortalSetupMode() && isStandbyPortalEnabled()`, right after starting the standby HTTP server.
- *Alternative considered:* Adding a separate `mdnsEnabled` boolean toggle and NVS key under `bc250`. Rejected to avoid extra UI/NVS complexity and because mDNS only exists to locate the standby HTTP portal on port 80; headless WOL-only nodes do not expose an HTTP endpoint.

### 2. Encapsulated Idempotent `startMdns()` / `stopMdns()` Helpers
- Include `<ESPmDNS.h>` in `src/network_wake.cpp` (bundled in the configured `pioarduino` Arduino-ESP32 platform `53.03.13` for all 4 targets: `esp32dev`, `esp32cam`, `esp32cam-carrier`, `esp32-c3-devkitm-1`; no `platformio.ini` dependency changes required).
- Track `static bool g_mdnsStarted = false;` in `src/network_wake.cpp` and expose `void networkWakeStopMdns();` in `include/network_wake.h`:
  - `startMdns()`: Reads `Config cfg = getConfigSnapshot()`, resolves `const char *host = cfg.hostname.isEmpty() ? "bc-awake" : cfg.hostname.c_str()`, calls `stopMdns()` first if `g_mdnsStarted` is true, calls `MDNS.begin(host)`, calls `MDNS.addService("http", "tcp", 80)`, sets `g_mdnsStarted = true`, and logs `[MDNS] Responding at http://%s.local`. If `MDNS.begin(host)` returns `false`, call `MDNS.end()` to clean up any partial ESP-IDF `mdns_init()` state, log a warning, keep `g_mdnsStarted = false`, and continue running WOL UDP listeners and the IP-accessible HTTP portal normally.
  - `stopMdns()` (wrapped by `networkWakeStopMdns()`): Returns immediately if `!g_mdnsStarted`; otherwise calls `MDNS.end()`, clears `g_mdnsStarted = false`, and logs `[MDNS] Responder stopped`.
- *Alternative considered:* Starting/stopping `MDNS` directly inside `portalServerBegin()` / `portalServerStop()`. Rejected because `portalServerBegin()` also serves Setup Mode SoftAP (`192.168.4.1`), whereas mDNS should only bind to the Wi-Fi Station lifecycle managed by `network_wake.cpp`.

### 3. Complete Teardown Ordering Across All 4 Lifecycle Paths
- **Host power-on / live Wi-Fi stop / reconnect (`networkWakeStop()`)**: Call `stopMdns()` *before* `portalServerStop()`, `stopUdpListeners()`, `WiFi.disconnect(true)`, and `WiFi.mode(WIFI_OFF)`.
- **Wi-Fi link loss (`networkWakeLoop()` `!connected && g_wasConnected` branch)**: Call `stopMdns()` alongside `portalServerStop()` and `stopUdpListeners()` so a subsequent reconnect cleanly re-registers mDNS.
- **Live `standbyPortal` uncheck (`portalCheckRestart()` in `src/portal.cpp`)**: In the `NET_ACTION_STOP_PORTAL` branch, call `networkWakeStopMdns()` and `portalServerStop()` so disabling only the standby portal immediately tears down mDNS and port 80 while keeping Wi-Fi Station and WOL UDP ports 7/9 active.
- **Live hostname edit (`handleNetwork()` in `src/portal.cpp`)**: Already schedules `NET_ACTION_RECONNECT_WIFI` whenever `host != oldHost`, which invokes `networkWakeStop()` (stopping old mDNS + portal + Wi-Fi) followed by `networkWakeBegin(true)` (setting `WiFi.setHostname(host)` and reconnecting; on connect, `networkWakeLoop()` starts the portal and mDNS under the new hostname).

### 4. Wake-on-LAN & Multi-Task Safety
- mDNS operates over UDP multicast port `5353` (`224.0.0.251`) and is independent of WOL UDP listeners on ports `7` and `9` and `esp_wifi_set_mac(WIFI_IF_STA, bc250Mac)`.
- Both `networkWakeLoop()` and `portalCheckRestart()` run synchronously on Arduino's `loopTask`, while `setState()` in `src/main.cpp` also executes `networkWakeStop()` on `loopTask`, eliminating cross-task races between `AsyncTCP` HTTP handlers and `ESPmDNS` lifecycle calls.

### 5. Web UI Help Text Update
- Update the Device Hostname and Standby Portal descriptions in `app/index.html` (replacing `"no mDNS"` with `http://<hostname>.local` mDNS access while off, IP fallback, and router DHCP `bc250Mac` lease behavior) and regenerate `include/portal_html.h` via PlatformIO's `scripts/build_html.py`. Keep `include/config.h`'s `hostname` comment consistent.

## Risks / Trade-offs

- **Shared DHCP IP / brief client mDNS cache after BC250 boots** → Because `networkWakeBegin(true)` adopts `bc250Mac` in `STATE_OFF`, the router typically assigns the same IP to the ESP32 while off and to the BC250 while on, so clients may briefly cache `<hostname>.local -> <IP>` for the mDNS record TTL (~120 s) after power-on. Mitigation: call `MDNS.end()` cleanly before `WiFi.mode(WIFI_OFF)` on boot and keep ESP32's default hostname (`bc-awake`) distinct from the BC250 OS hostname.
- **Client or router multicast filtering** → Some Android devices or router configurations (client isolation / IGMP filtering) block `.local` multicast resolution. Mitigation: preserve station IP-address portal access as an always-available fallback and note both options in UI help text.
- **Repeated `OFF -> ON -> OFF` ESP-IDF mDNS re-initialization** → Repeated radio shutdown/startup cycles could fail if ESP-IDF mDNS state is left active across `WiFi.mode(WIFI_OFF)`. Mitigation: guard all start/stop transitions with `g_mdnsStarted` and always invoke `MDNS.end()` before `WiFi.disconnect(true)` and `WiFi.mode(WIFI_OFF)`.
