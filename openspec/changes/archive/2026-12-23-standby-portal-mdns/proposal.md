# Proposal

## Why

When the opt-in standby Wi-Fi web portal (`standbyPortal`) is enabled in `STATE_OFF`, users currently have to look up the DHCP IP address assigned under `bc250Mac` on their router in order to open the portal. Automatically advertising `<hostname>.local` and `_http._tcp` (port 80) via mDNS whenever the standby portal is active lets users bookmark and open `http://bc-awake.local` (or their configured hostname) directly, without affecting Wake-on-LAN, adding a new configuration setting, or keeping any wireless service running once the BC250 powers on.

## What Changes

- Automatically start `ESPmDNS` (`MDNS.begin(host)` and `MDNS.addService("http", "tcp", 80)`) in `STATE_OFF` when Wi-Fi Station connects in normal operation mode and `standbyPortal` is enabled, reusing the existing `config.hostname` (default `"bc-awake"`).
- Keep mDNS disabled in headless Wake-on-LAN mode (`standbyPortal == false`), in Setup Mode (SoftAP `192.168.4.1`), and whenever the BC250 is in `STATE_BOOTING` or `STATE_ON`.
- Ensure clean `MDNS.end()` teardown before `WiFi.disconnect(true)` and `WiFi.mode(WIFI_OFF)` on host power-on, Wi-Fi disconnect, live Wi-Fi stop/reconnect, and when `standbyPortal` is disabled live (`NET_ACTION_STOP_PORTAL`) while keeping Wi-Fi Station and Wake-on-LAN UDP listeners running.
- Treat `MDNS.begin()` failure as non-fatal (logging a warning while keeping Wake-on-LAN UDP listeners and IP-based HTTP portal access active).
- Update Network tab help text in `app/index.html` (and regenerated `include/portal_html.h`) to document `http://<hostname>.local` mDNS access alongside station IP fallback.
- **Out of Scope**: mDNS over Setup SoftAP (`192.168.4.1`), mDNS in headless Wake-on-LAN mode (`standbyPortal == false`), mDNS while `STATE_BOOTING` or `STATE_ON`, a separate mDNS toggle or NVS setting, UDP port 25025 broadcast discovery, and HTTPS/TLS.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `network-wake`: Manage `ESPmDNS` start/stop lifecycle tied to standby portal state in `STATE_OFF`, with clean `MDNS.end()` teardown before Wi-Fi disconnect/power-off and on live `standbyPortal` disable or hostname change.
- `setup-portal`: Advertise `<hostname>.local` and `_http._tcp` on port 80 via mDNS whenever the standby portal is active in `STATE_OFF`, keep mDNS disabled outside standby portal mode, handle `MDNS.begin()` failure gracefully, and update Network tab help text and live-apply behavior.

## Impact

- Network wake & mDNS lifecycle: `include/network_wake.h`, `src/network_wake.cpp`
- Live standby portal stop hook: `src/portal.cpp` (`portalCheckRestart()` `NET_ACTION_STOP_PORTAL` branch)
- Web UI & generated asset: `app/index.html`, `include/portal_html.h`
- Backward compatibility: Zero NVS schema changes; headless Wake-on-LAN installations (`standbyPortal == false`) see zero runtime change, while installations with `standbyPortal == true` gain `http://<hostname>.local` automatically alongside existing IP access.
