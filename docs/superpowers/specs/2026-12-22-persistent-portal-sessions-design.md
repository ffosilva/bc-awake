# Persistent Portal Sessions ("Keep Me Logged In") Design

- **Date:** 2026-12-22
- **Status:** Proposed (awaiting approval)

## Intent & Why

Allow users to check **"Keep me logged in for 30 days"** on the BC Awake portal password screen so they can reopen the portal—especially the bookmarked standby Wi-Fi portal after PC power cycles, page refreshes, or device reboots—without having to re-enter the password every time, while supporting multiple independent devices (such as a phone and a PC) and immediate per-device revocation.

## Goals

- Add a **"Keep me logged in for 30 days"** checkbox (unchecked by default) on the password screen for both unlocking and first-time password creation.
- Issue an `HttpOnly`, `SameSite=Lax` browser cookie (`bc_awake_sess`, `Max-Age=2592000`) when checked, and persist up to 5 independent session hashes (SHA-256) in NVS so remembered logins survive tab closes, BC250 power cycles, Wi-Fi disconnects, and ESP32 reboots.
- Preserve today's temporary in-memory `X-Auth-Token` session behavior when the checkbox is left unchecked (and for scripted API clients).
- Automatically skip the password screen on page load when the browser presents a valid remembered session cookie.
- Provide a **Session** card in the **System** tab with **Log out** (revokes the current browser's session on the device and clears its cookie) and **Log out all other devices** (revokes all other saved sessions on the device).
- Automatically revoke all other saved sessions on password change (preserving only the current browser's login mode) and wipe all sessions on factory reset.

## Non-Goals

- Server-side calendar/wall-clock 30-day enforcement (no NTP or RTC requirement; the browser cookie enforces `Max-Age=2592000` while the device enforces revocation).
- Displaying a per-device session list with custom browser/device names or IP addresses.
- Sharing a single login cookie across different origins (Setup Mode `192.168.4.1` and the standby Wi-Fi IP remain separate browser origins).
- HTTPS/TLS or changing the portal's plain-HTTP transport.

## Anti-Goals

- Storing raw session tokens in plain text in NVS flash (store SHA-256 hashes only).
- Exposing remembered session tokens to page JavaScript (`HttpOnly` must be set).
- Letting a second remembered browser kick out an already-logged-in browser (until the 5-device cap is exceeded, where only the oldest session is evicted).
- Keeping temporary (unchecked) sessions alive across PC power cycles or server restarts.

## Constraints

- All NVS keys under namespace `bc250` must be 15 characters or fewer (`sessions` is 8 characters).
- Persistent session list is capped at 5 entries (`MAX_PERSISTENT_SESSIONS = 5`), keeping NVS payload small (~340 bytes JSON).
- Must compile cleanly across all 4 PlatformIO targets (`esp32dev`, `esp32cam`, `esp32cam-carrier`, `esp32-c3-devkitm-1`).
- Portal UI must adhere to the BC Awake dark palette (`#16171c` / `#1f222a` / `#0e92f6` / `#38e1ed`) and use no browser-native dialogs (`alert`/`confirm`/`prompt`).
- Existing `X-Auth-Token` header authentication for temporary sessions and API clients must remain backward-compatible.

## Approaches Considered

1. **Stateless signed HMAC cookie (dropped):** Stores only a single signing secret on the device, which cannot revoke one browser on the device without invalidating all other logged-in devices.
2. **Option 1 — `HttpOnly` browser cookie + hashed NVS session list (selected):** Device stores SHA-256 hashes of up to 5 active sessions in NVS and sets a 30-day `HttpOnly; SameSite=Lax` cookie when remembered, while keeping `X-Auth-Token` for unchecked temporary sessions. Chosen for standard browser cookie lifecycle, script isolation (`HttpOnly`), `SameSite=Lax` CSRF protection, and clean per-device revocation.
3. **Option 2 — Browser `localStorage` + existing `X-Auth-Token` header + hashed NVS session list:** Reuses the single auth header with zero server-side cookie parsing, traded off against exposing the long-lived token to page JavaScript and non-cookie expiry/clearing semantics.

## Decided Behavior

- **Password screen checkbox:** Shown on both unlock and first-time password creation, labeled `"Keep me logged in for 30 days"`, unchecked by default.
- **Remembered login (`remember: true`):**
  - `POST /api/login` and first-time `POST /api/password` accept optional boolean `remember` (default `false`).
  - When `remember` is `true`, the server generates a 128-bit random token, appends its SHA-256 hex digest to the NVS `sessions` array (evicting the oldest entry if already at 5), sets `Set-Cookie: bc_awake_sess=<token>; Path=/; Max-Age=2592000; HttpOnly; SameSite=Lax`, does not disturb the temporary in-memory `g_token`, and returns `{"ok": true, "remembered": true}`.
- **Temporary login (`remember: false` or omitted):**
  - Preserves today's in-memory `g_token` behavior, returns `{"token": "<token>", "remembered": false}`, and clears any stale `bc_awake_sess` cookie (`Max-Age=0`).
  - `portalServerStop()` continues to clear `g_token` on PC power-on or Wi-Fi disconnect while preserving NVS `sessions`.
- **Request authentication & auto-unlock:**
  - Protected endpoints accept either a valid `X-Auth-Token` matching `g_token` or a `bc_awake_sess` cookie whose SHA-256 hash is in `config.sessionHashes`.
  - `GET /api/status` checks both auth methods; if an invalid/revoked `bc_awake_sess` cookie was sent, the response clears it with `Max-Age=0` and returns `authenticated: false`. When authenticated, `GET /api/status` also reports `remembered` (boolean) and `otherSessions` (integer count of other active persistent sessions).
  - On page load, if `GET /api/status` returns `authenticated: true`, the UI skips the password screen and enters the tabbed portal immediately. Background status polling continues to detect remote revocation (`authenticated: false`) and returns to the unlock screen.
- **Revocation endpoints & UI:**
  - `POST /api/logout`: If authenticated via cookie, deletes that session hash from NVS; if via `X-Auth-Token`, clears `g_token`. Always clears `bc_awake_sess` (`Max-Age=0`) and returns `200 {"ok": true}`.
  - `POST /api/logout-all`: Requires authentication (`401` otherwise). Deletes all persistent session hashes in NVS except the caller's own cookie hash (and clears `g_token` if the caller authenticated via cookie). Returns `200 {"ok": true, "revoked": <count>}`.
  - **System tab Session card:** Placed below **Change portal password**. Shows whether this browser is remembered or temporary, a **Log out** button, and a **Log out all other devices** button with inline status confirmation.
- **Password change & factory reset:**
  - Authenticated `POST /api/password` wipes all persistent sessions and clears `g_token`, then issues a single fresh session matching how the caller was logged in (a new persistent cookie session if authenticated via cookie, or a new temporary `g_token` if authenticated via header).
  - `POST /api/reset` wipes all NVS keys including `sessions` and clears the cookie.
- **Specs:** Update OpenSpec specs (`setup-portal`, `configuration-storage`) during implementation.

## Left to the Builder

- Exact C++ helper signatures in `config.h`/`config.cpp` and cookie parsing helper in `portal.cpp`.
- Exact inline status copy in the System tab Session card.
- Exact verification steps and builds across all 4 PlatformIO targets.
