# Tasks

## 1. Configuration Storage (`include/config.h`, `src/config.cpp`)

- [x] 1.1 Add `MAX_PERSISTENT_SESSIONS = 5`, `std::vector<String> sessionHashes` on `Config`, and NVS `"sessions"` key (8 chars <= 15) load/reset handling in `include/config.h` and `src/config.cpp`; verify absent/corrupt `"sessions"` values safely load empty and `resetConfig()` wipes `"sessions"` and `sessionHashes`.
- [x] 1.2 Implement `hasPersistentSession`, `addPersistentSession` (FIFO eviction + optional replacement), `removePersistentSession`, `clearPersistentSessions`, and atomic `updatePassHashAndSession` with SHA-256 hex validation, constant-time comparison, and rollback on NVS write failure; verify clean compilation on `esp32dev`.

## 2. Portal Authentication & Session Endpoints (`src/portal.cpp`)

- [x] 2.1 Implement constant-time comparison, `HttpOnly; SameSite=Lax` cookie helpers (`bc_awake_sess`, `Max-Age=2592000`), and `resolveAuth()` supporting `X-Auth-Token` and multi-header/multi-pair `Cookie` parsing without holding `g_portalMutex` and `g_cfgMutex` simultaneously; verify `authed()` accepts both methods.
- [x] 2.2 Update `handleStatus`, `handlePassword`, `handleLogin`, and `handleReset` for `remember` validation, cookie issuance/clearing, `Cache-Control: no-store`, `remembered`/`otherSessions` status fields, and atomic password-change session rotation/revocation; verify `portalServerStop()` clears `g_token` while preserving NVS `sessions`.
- [x] 2.3 Add `POST /api/logout` and `POST /api/logout-all` handlers and route registrations with per-device and multi-device revocation plus accurate `revoked` counts; verify clean compilation on `esp32dev`.

## 3. Portal Web Interface (`app/index.html`)

- [x] 3.1 Add the unchecked-by-default `"Keep me logged in for 30 days"` checkbox (`#remember-me`) to `#screen-pass` and the **Session** card (`#card-session`) with **Log out** and **Log out all other devices** controls in `#panel-sys` adhering to the BC Awake dark theme and zero browser-native dialogs.
- [x] 3.2 Update portal JS for `credentials: "same-origin"`, login/setup `remember` payload handling, boot auto-unlock on `authenticated: true`, background polling revocation detection across both auth modes, password change session rotation, and Session card status/actions; verify JS parses cleanly with `node`.

## 4. Multi-Target Build & Spec Review Verification

- [x] 4.1 Build all four PlatformIO targets (`esp32dev`, `esp32cam`, `esp32cam-carrier`, `esp32-c3-devkitm-1`), confirm `include/portal_html.h` is regenerated and all builds exit 0, and complete blind spec review + adversarial refuter verification before syncing main specs.
