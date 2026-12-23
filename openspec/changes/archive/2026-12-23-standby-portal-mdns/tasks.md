# Tasks

## 1. mDNS Lifecycle in Network Wake

- [x] 1.1 Declare `void networkWakeStopMdns();` in `include/network_wake.h` and verify the header matches the public API exposed by `src/network_wake.cpp`.
- [x] 1.2 Include `<ESPmDNS.h>` in `src/network_wake.cpp` and add idempotent `startMdns()` / `stopMdns()` helpers guarded by `static bool g_mdnsStarted = false;` (resolving empty `cfg.hostname` to `"bc-awake"`, calling `MDNS.begin(host)` and `MDNS.addService("http", "tcp", 80)`, logging `[MDNS] Responding at http://%s.local`, and treating `MDNS.begin()` failure as a non-fatal warning while keeping `g_mdnsStarted = false`).
- [x] 1.3 Start mDNS in `networkWakeLoop()` on Wi-Fi connect (`connected && !g_wasConnected`) only when `!isPortalSetupMode() && isStandbyPortalEnabled()`, and call `stopMdns()` on Wi-Fi disconnect (`!connected && g_wasConnected`) and inside `networkWakeStop()` before `portalServerStop()`, `stopUdpListeners()`, `WiFi.disconnect(true)`, and `WiFi.mode(WIFI_OFF)`.

## 2. Live Standby Portal Stop Hook

- [x] 2.1 Update the `NET_ACTION_STOP_PORTAL` branch in `portalCheckRestart()` (`src/portal.cpp`) to call `networkWakeStopMdns()` before/alongside `portalServerStop()`, verifying that unchecking `standbyPortal` live stops both mDNS and port 80 while keeping Wi-Fi Station and WOL UDP ports 7/9 active.

## 3. Web Interface Help Copy

- [x] 3.1 Update the Device Hostname help text and Standby Portal help text in `app/index.html` (replacing `"no mDNS"` with `http://<hostname>.local` mDNS access alongside IP-address fallback and the router DHCP lease note under `bc250Mac`), confirm `include/config.h`'s `hostname` comment remains accurate, and verify the updated help text renders cleanly in the Network tab after `scripts/build_html.py` runs.

## 4. Multi-Target Build & Manual Verification

- [x] 4.1 Build all four PlatformIO targets (`pio run -e esp32dev`, `pio run -e esp32cam`, `pio run -e esp32cam-carrier`, `pio run -e esp32-c3-devkitm-1`), verifying `include/portal_html.h` is regenerated and every environment compiles and links with exit code 0.
- [ ] 4.2 Verify on hardware (and serial monitor at 115200 baud): in `STATE_OFF` with `standbyPortal` enabled, `http://<hostname>.local` resolves and loads the portal while WOL magic packets on ports 7/9 still trigger power-on; `MDNS.end()` runs cleanly before Wi-Fi shutdown across `STATE_OFF -> STATE_BOOTING -> STATE_ON -> STATE_OFF` cycles, Wi-Fi disconnect, live hostname edits, and live unchecking of `standbyPortal`; and mDNS remains inactive in Setup Mode SoftAP and headless WOL mode (`standbyPortal == false`).
