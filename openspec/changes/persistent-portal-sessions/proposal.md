# Proposal

## Why

Users currently lose their portal session on tab refresh or close, BC250 power-on, Wi-Fi disconnect, or ESP32 reboot, forcing them to re-enter the password on every visit. Adding an opt-in 30-day "Keep me logged in" cookie lets users reopen the portal—especially the bookmarked standby Wi-Fi portal—straight into their controls while supporting multiple independent devices (such as a phone and a PC) and immediate per-device revocation.

## What Changes

- Persist up to 5 independent SHA-256 session hashes in NVS under key `sessions` (8 characters <= 15-char ESP-IDF NVS limit) in FIFO order (oldest evicted on 6th login), cleared on factory reset and rotated/revoked on password change.
- Add an optional `remember` boolean field to `POST /api/login` and first-time `POST /api/password`; when `true`, generate a 128-bit random token, persist its SHA-256 hash in NVS, issue `Set-Cookie: bc_awake_sess=<token>; Path=/; Max-Age=2592000; HttpOnly; SameSite=Lax`, leave temporary in-memory `g_token` untouched, and return `{"ok":true,"remembered":true}`.
- Preserve existing temporary in-memory `X-Auth-Token` session behavior when `remember` is `false` or omitted (returning `{"token":"<token>","remembered":false}` and clearing any stale `bc_awake_sess` cookie).
- Authenticate protected endpoints and `GET /api/status` via either a valid `X-Auth-Token` header or a valid `bc_awake_sess` cookie; clear invalid/revoked `bc_awake_sess` cookies on `GET /api/status` and include `remembered` and `otherSessions` in authenticated `GET /api/status` responses.
- Add `POST /api/logout` (revokes current cookie session in NVS or clears `g_token`, always clears `bc_awake_sess`) and `POST /api/logout-all` (authenticated; revokes all other persistent and temporary sessions).
- Update authenticated `POST /api/password` (password change) to revoke all other temporary and persistent sessions and issue one fresh session matching the caller's auth mode (cookie rotation vs new `X-Auth-Token`), and update `POST /api/reset` to clear NVS `sessions` and clear the `bc_awake_sess` cookie.
- Keep `portalServerStop()` clearing temporary `g_token` on BC250 power-on or Wi-Fi disconnect while preserving NVS persistent `sessions` across power cycles and reboots.
- Reconcile the `Tabbed Portal Layout` spec's Power tab description (`live power state telemetry and motherboard power button settings`) by removing stale ATX power supply control wording left behind by an earlier change.
- Update `app/index.html` with a `"Keep me logged in for 30 days"` checkbox (unchecked by default) on both unlock and first-time password creation, automatic unlock on boot when `authenticated: true`, background revocation polling for both cookie and temporary sessions, and a **Session** card in the **System** tab with **Log out** and **Log out all other devices**.
- **Out of Scope**: Server-side NTP/RTC calendar 30-day enforcement, per-device session naming/listing UI, cross-origin cookie sharing between Setup Mode (`192.168.4.1`) and standby Wi-Fi IP, and HTTPS/TLS.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `configuration-storage`: Add `sessionHashes` persistence (`sessions` NVS key, up to 5 SHA-256 hex digests), FIFO eviction, single-session removal, bulk revocation, password+session update with rollback, and clearing on factory reset.
- `network-wake`: Clarify that Wi-Fi disconnect and power-on teardown clear only the temporary in-memory session token while preserving persistent NVS session hashes.
- `setup-portal`: Support dual temporary `X-Auth-Token` and 30-day `HttpOnly` `bc_awake_sess` cookie authentication across protected endpoints, `remember` parameter on login/password setup, `POST /api/logout` and `POST /api/logout-all`, password-change session revocation/rotation, `remembered`/`otherSessions` status reporting, and portal UI checkbox, auto-unlock, and System tab Session card.

## Impact

- Configuration storage: `include/config.h`, `src/config.cpp`
- Portal backend & auth: `src/portal.cpp`
- Portal web UI & generated asset: `app/index.html`, `include/portal_html.h`
- Backward compatibility: Unchecked logins and existing `X-Auth-Token` API clients preserve existing behavior; absent `sessions` NVS key initializes to empty with zero impact on existing configurations.
