# Design

## Context

See [proposal.md](file:///Users/ffosilva/repos/ffosilva/bc-awake/openspec/changes/persistent-portal-sessions/proposal.md) and [2026-12-22-persistent-portal-sessions-design.md](file:///Users/ffosilva/repos/ffosilva/bc-awake/docs/superpowers/specs/2026-12-22-persistent-portal-sessions-design.md) for motivation and requirements.

Currently, `src/portal.cpp` tracks a single in-memory `String g_token` protected by `g_portalMutex`, cleared whenever `portalServerStop()` runs (on BC250 power-on, Wi-Fi disconnect, or reboot). All protected endpoints call `authed(req)`, which only checks `X-Auth-Token` against `g_token`.

## Goals / Non-Goals

**Goals:**
- Support up to 5 independent persistent browser sessions via `HttpOnly; SameSite=Lax` cookie (`bc_awake_sess`, `Max-Age=2592000`), backed by SHA-256 hashes persisted in NVS under key `"sessions"`.
- Preserve backward-compatible temporary in-memory `X-Auth-Token` sessions when `remember` is false/omitted.
- Keep cross-task mutex locking deadlock-free (`g_portalMutex` and `g_cfgMutex` are never held simultaneously).
- Provide per-device (`POST /api/logout`), multi-device (`POST /api/logout-all`), password-change, and factory-reset revocation, plus seamless auto-unlock and remote-revocation handling in `app/index.html`.

**Non-Goals:**
- Server-side calendar expiry (no RTC/NTP), per-device custom naming/listing UI, cross-origin cookie sharing between `192.168.4.1` and standby IP, or HTTPS/TLS.

## Decisions

### 1. NVS Persistent Session Storage (`include/config.h`, `src/config.cpp`)
- Add `MAX_PERSISTENT_SESSIONS = 5` and `std::vector<String> sessionHashes` to `Config`, stored as a JSON array under NVS key `"sessions"` (8 chars <= 15-char limit) in namespace `"bc250"`. Max payload is ~340 bytes.
- Store only 64-character lowercase SHA-256 hex digests, validated with `isValidSha256Hex()` and compared with `constantTimeEquals64()`.
- Dedicated `g_cfgMutex`-protected mutators:
  - `hasPersistentSession(hash)`
  - `addPersistentSession(newHash, replaceHash)` — removes `replaceHash` (if provided) and duplicates, evicts oldest from front if at capacity, persists with rollback on failure.
  - `removePersistentSession(hash, removed)` — removes matching hash and persists if present, rolling back on NVS failure.
  - `clearPersistentSessions(keepHash, removedCount)` — keeps only `keepHash` (if non-empty, valid, and present), reports number of removed persistent hashes, persists with rollback on failure.
  - `updatePassHashAndSession(passHash, keepOnlyNewSessionHash)` — updates `"sessions"` then `"passHash"` in one `prefs.begin(NS, false)` / `prefs.end()` write session (fail-closed if `"passHash"` fails, rolling back in-memory fields and attempting best-effort NVS `"sessions"` restoration before closing `prefs`).
- *Alternative considered:* Storing raw random tokens in NVS. Rejected to keep flash contents one-way hashed.

### 2. Dual Authentication & Multi-Header Cookie Parsing (`src/portal.cpp`)
- `AuthInfo resolveAuth(AsyncWebServerRequest *req)` checks:
  1. `X-Auth-Token` header against `g_token` under `g_portalMutex` (constant-time comparison), releasing `g_portalMutex` immediately afterward.
  2. All `Cookie` request headers via `req->getHeaders()` (case-insensitive header name match, supporting multiple `Cookie` headers and multiple `;`-separated `name=value` pairs, optional surrounding quotes on value) for `bc_awake_sess`, verifying 32-char token shape and checking `hasPersistentSession(sha256hex(val))` under `g_cfgMutex`.
- Lock-ordering invariant: `g_portalMutex` and `g_cfgMutex` are NEVER acquired simultaneously.
- Priority: if `X-Auth-Token` matches `g_token`, `kind = AUTH_HEADER` (while also recording `cookieSessionHash` if a valid cookie was co-sent so `/api/login` / `/api/logout` stay clean); else if a valid cookie matched, `kind = AUTH_COOKIE`; else `AUTH_NONE` (marking `hasInvalidCookie = true` if a `bc_awake_sess` cookie was present but invalid/revoked).
- All auth and status responses set `Cache-Control: no-store`. `GET /api/status` clears stale/revoked cookies (`Max-Age=0`) when `hasInvalidCookie` is true and reports `remembered` and `otherSessions` when authenticated.
- `portalServerStop()` continues clearing `g_token = ""` while leaving NVS `"sessions"` intact.

### 3. Login, Password Setup/Change, and Logout Semantics (`src/portal.cpp`)
- `POST /api/login` and first-time `POST /api/password` accept optional boolean `remember` (rejecting non-boolean values with HTTP 400):
  - `remember == true`: appends SHA-256 of new 128-bit token via `addPersistentSession(newHash, prevAuth.cookieSessionHash)`, leaves `g_token` untouched, sets `Set-Cookie: bc_awake_sess=<tok>; Path=/; Max-Age=2592000; HttpOnly; SameSite=Lax`, returns `{"ok":true,"remembered":true}`.
  - `remember == false`: removes any co-sent `prevAuth.cookieSessionHash`, sets `g_token = newTok`, clears `bc_awake_sess` (`Max-Age=0`), returns `{"token":"...","remembered":false}`.
- Authenticated `POST /api/password` preserves the caller's session mode (`AUTH_COOKIE` -> rotates cookie and clears `g_token`; `AUTH_HEADER` -> rotates `g_token` and clears cookie) while wiping all other persistent hashes via `updatePassHashAndSession()`.
- `POST /api/logout` revokes the caller's session (removes cookie hash from NVS or clears `g_token` + any co-sent cookie hash), clears `bc_awake_sess` (`Max-Age=0`), and returns 200 `{"ok":true}` idempotently without touching other devices' sessions.
- `POST /api/logout-all` requires auth (401 otherwise), removes all other persistent hashes (and clears `g_token` if caller is `AUTH_COOKIE`, incrementing `revoked`), returning `{"ok":true,"revoked":<count>}`.
- `POST /api/reset` clears `g_token`, clears NVS (including `sessions`), and emits `Set-Cookie` clearing `bc_awake_sess`.

### 4. Frontend Session State Machine (`app/index.html`)
- Replace `if (token)` checks with `isAuthenticated`, `isRemembered`, and `otherSessionsCount`, sending `credentials: "same-origin"` in `api()`.
- On boot `GET /api/status`: if `st.authenticated` is true, skip `#screen-pass` and call `enterPortal(st)` directly.
- Add `#remember-me` (`"Keep me logged in for 30 days"`, unchecked by default) above the submit button in `#screen-pass`.
- Add `#card-session` in `#panel-sys` below `#card-pass-change` showing mode/other-device status plus **Log out** and **Log out all other devices** buttons.
- Background 4-second poll runs whenever `isAuthenticated` is true, refreshing `#card-session` or returning to `#screen-pass` if `st.authenticated === false`.

## Risks / Trade-offs

- **Plain HTTP cookie transport:** Cookies over plain HTTP on the local LAN lack the `Secure` attribute. -> Mitigation: `HttpOnly` prevents JS token theft, `SameSite=Lax` mitigates cross-site requests, and opt-in checkbox is unchecked by default.
- **Origin separation (`192.168.4.1` vs standby Wi-Fi IP):** Browsers scope cookies per host/origin. -> Expected and documented in Non-Goals; each endpoint has independent 30-day persistence up to the shared 5-slot cap.
- **NVS wear on frequent logins:** Writes occur only on explicit login with "keep logged in", logout, password change, or reset (not on normal page loads or status polls). -> Negligible flash wear.
