# Spec Delta

## MODIFIED Requirements

### Requirement: Portal Password Protection
The system SHALL require password authentication for configuration changes and sensitive status inspection via either a temporary single-session `X-Auth-Token` bearer token or up to 5 independent persistent `HttpOnly` session cookies (`bc_awake_sess`).

#### Scenario: First-time password creation
- **WHEN** a POST request is made to /api/password with a password of 6 or more characters, optional boolean `remember` (default false), and no password was previously set
- **THEN** the system stores the password SHA-256 hash in NVS; when `remember` is false or omitted it issues an in-memory session token and clears any `bc_awake_sess` cookie, returning `{"token":"...","remembered":false}`; when `remember` is true it persists a new session hash in NVS, sets `Set-Cookie: bc_awake_sess=<token>; Path=/; Max-Age=2592000; HttpOnly; SameSite=Lax`, and returns `{"ok":true,"remembered":true}`; whereas a non-boolean `remember` field is rejected with HTTP status 400 Bad Request

#### Scenario: Authenticating with existing password
- **WHEN** a POST request is made to /api/login with the correct password and optional boolean `remember` (default false)
- **THEN** when `remember` is false or omitted the system issues an in-memory session token, revokes any valid `bc_awake_sess` cookie presented by that browser, clears `bc_awake_sess` (`Max-Age=0`), and returns `{"token":"...","remembered":false}`; when `remember` is true the system generates a 128-bit random token, stores its SHA-256 hash in NVS (replacing any valid cookie hash presented by that browser without disturbing the temporary in-memory token), sets `Set-Cookie: bc_awake_sess=<token>; Path=/; Max-Age=2592000; HttpOnly; SameSite=Lax`, and returns `{"ok":true,"remembered":true}`; whereas a non-boolean `remember` field is rejected with HTTP status 400 Bad Request

#### Scenario: Unauthorized access attempt
- **WHEN** a protected endpoint is called without either a valid X-Auth-Token header or a valid `bc_awake_sess` session cookie
- **THEN** the system rejects the request with HTTP status 401 Unauthorized

#### Scenario: Unauthenticated status request
- **WHEN** a GET request is made to /api/status without a valid X-Auth-Token header or a valid `bc_awake_sess` cookie
- **THEN** the system returns `authenticated` as false alongside only minimal boot/login fields (`version`, `target`, `passwordSet`, `configured`, `setupMode`, `mode`, `needsHost`, and `boardState`), omits saved Wi-Fi SSID, MAC addresses, bound controllers, wake history, and blocklist, sets `Cache-Control: no-store`, and clears any invalid or revoked `bc_awake_sess` cookie with `Max-Age=0`

#### Scenario: Authenticated status request
- **WHEN** a GET request is made to /api/status with a valid X-Auth-Token header or a valid `bc_awake_sess` cookie
- **THEN** the system returns `authenticated` as true, `remembered` reflecting whether the request authenticated via cookie, `otherSessions` reflecting the number of other active sessions revocable by `/api/logout-all`, and full configuration and state fields including `standbyPortal`, `wolEnabled`, `wifiSsid`, `hasWifiPassword`, `bc250Mac`, `hostname`, `hostAddr`, `wakeAddr`, `gracefulShutdown`, `wakeAnyController`, `controllers`, `wakeHistory`, and `blocklist`, with `Cache-Control: no-store`

### Requirement: Persistent Web Portal and mDNS Service
The system SHALL run the HTTP web portal and REST API server in Setup Mode over SoftAP connectivity and optionally during STATE_OFF over Wi-Fi Station IP connectivity when `standbyPortal` is enabled, SHALL stop the web server before disconnecting or powering off Wi-Fi, and SHALL NOT start the web server during STATE_BOOTING or STATE_ON or advertise mDNS.

#### Scenario: Web server active in normal station mode
- **WHEN** the system operates in normal mode in STATE_OFF, Wi-Fi station connects, and standbyPortal is true
- **THEN** the system starts the HTTP web server on port 80 accessible via the station IP address

#### Scenario: Web server inactive in normal station mode when standby portal disabled
- **WHEN** the system operates in normal mode in STATE_OFF, Wi-Fi station connects, and standbyPortal is false
- **THEN** the HTTP web server does not bind or listen on port 80 and the web portal is kept offline

#### Scenario: Web server stopped when Wi-Fi disconnects or host powers on
- **WHEN** Wi-Fi disconnects or the system transitions out of STATE_OFF into STATE_BOOTING or STATE_ON
- **THEN** the system stops the HTTP web server, aborts any active pairing or OTA session, and clears the temporary in-memory session token before disconnecting Wi-Fi while preserving persistent NVS session hashes

#### Scenario: Web server deferred when Wi-Fi is disabled or disconnected
- **WHEN** the system boots or operates in normal operation mode while Wi-Fi is disabled or not connected
- **THEN** the HTTP web server does not attempt to bind or listen on port 80 and the system runs normal power control and Bluetooth wake without asserting or resetting

#### Scenario: mDNS hostname advertised
- **WHEN** the system is running in normal station mode
- **THEN** mDNS advertisement is disabled and the web portal is not advertised on the local network

#### Scenario: Reporting host power state in status API
- **WHEN** a client performs a GET request to /api/status while in setup mode or standby portal mode
- **THEN** the JSON response includes a string field boardState reflecting the current power state ("OFF")

#### Scenario: Web UI adapts to powered-on state
- **WHEN** the setup portal web interface is loaded in setup mode
- **THEN** the interface keeps all configuration tabs editable because setup mode locks the host in STATE_OFF

#### Scenario: Web UI allows network configuration while host is on in setup mode
- **WHEN** the setup portal web interface is loaded in setup SoftAP mode
- **THEN** the interface keeps the Network tab inputs and save button editable

#### Scenario: Network tab save button remains accessible when disabling Wake-on-LAN
- **WHEN** the user unchecks Enable Wake-on-LAN in the Network tab
- **THEN** the Save Network Settings button remains visible and clickable so the user can persist disabling Wake-on-LAN

#### Scenario: Board power status indicator displays powered on
- **WHEN** the setup portal web interface loads or refreshes status while boardState is "ON"
- **THEN** the UI header displays a green indicator light icon reflecting "POWERED ON"

#### Scenario: Board power status indicator displays powered off
- **WHEN** the setup portal web interface loads or refreshes status while boardState is "OFF"
- **THEN** the UI header displays a red indicator light icon reflecting "POWERED OFF"

#### Scenario: Session invalidated across power cycle or server restart
- **WHEN** the standby portal stops and later restarts
- **THEN** an open browser tab using a temporary `X-Auth-Token` or a revoked cookie detects `authenticated` is false on poll, clears its stale client auth state, and returns to the unlock screen, whereas a browser holding an unrevoked `bc_awake_sess` cookie remains authenticated across standby restarts and device reboots

### Requirement: Tabbed Portal Layout
After authentication, the portal web interface SHALL present its settings in four tabs — Bluetooth, Network, Power, and System — with the password screen as the only blocking step before them.

#### Scenario: Landing after login
- **WHEN** the user creates a password, logs in successfully, or loads the portal with a valid remembered session cookie
- **THEN** the interface shows the tabbed view with the Bluetooth tab selected, without requiring any intermediate configuration screen

#### Scenario: Landing with no Bluetooth adapter address saved
- **WHEN** the user logs in on a Classic Bluetooth target with no adapter address saved
- **THEN** the interface shows the tabbed view directly and does not force entry of the adapter address

#### Scenario: Switching tabs
- **WHEN** the user selects a different tab
- **THEN** the interface shows that tab's content without reloading the page or discarding the active session

#### Scenario: Tab contents
- **WHEN** the tabbed view is displayed
- **THEN** the Bluetooth tab contains the adapter address (Classic targets), the wake-on-any-paired-controller toggle (Classic targets), and bound controllers or BLE picker; the Network tab contains Wake-on-LAN, Wi-Fi, hostname, and BC250 Ethernet MAC settings; the Power tab contains live power state telemetry and motherboard power button settings; the System tab contains firmware information and update, password change, session management (Log out and Log out all other devices), configuration reset, and the exit setup action

### Requirement: Portal Password Change
The System tab SHALL allow an authenticated user to change the portal password, requiring the new password to be entered twice, and SHALL revoke all other active sessions upon change.

#### Scenario: Mismatched confirmation
- **WHEN** the new password and its confirmation differ
- **THEN** the interface shows an error and sends no request

#### Scenario: Password too short
- **WHEN** the new password has fewer than 6 characters
- **THEN** the interface shows an error and sends no request

#### Scenario: Successful password change
- **WHEN** the new password and confirmation match, are 6 or more characters, and the authenticated POST to /api/password succeeds
- **THEN** the system revokes all other persistent and temporary sessions and issues one fresh session matching how the caller authenticated (setting a rotated `bc_awake_sess` cookie and returning `{"ok":true,"remembered":true}` for cookie callers, or returning a new `token` with `remembered: false` and clearing any `bc_awake_sess` cookie for `X-Auth-Token` callers), and the interface updates its session state, clears the fields, and confirms the change inline

### Requirement: Configuration Reset Action and Endpoint
The system SHALL provide an authenticated HTTP POST endpoint at `/api/reset` to clear all persistent configuration and reboot into setup mode, and the System tab SHALL provide an in-page confirmed reset action to invoke it.

#### Scenario: Submitting configuration reset with valid authentication
- **WHEN** an authenticated POST request is sent to `/api/reset` with a valid X-Auth-Token header or valid `bc_awake_sess` cookie
- **THEN** the system clears all stored configuration to defaults (including persistent sessions), clears the temporary in-memory token, sets `Set-Cookie` to clear `bc_awake_sess` (`Max-Age=0`), sets forceSetup to true, returns HTTP 200 with `{"ok":true}`, and reboots the device after 800 ms

#### Scenario: Configuration reset rejected without authentication
- **WHEN** a POST request is sent to `/api/reset` without a valid X-Auth-Token header or valid `bc_awake_sess` cookie
- **THEN** the system rejects the request with HTTP status 401 Unauthorized without modifying stored configuration

#### Scenario: Initiating configuration reset from System tab
- **WHEN** the user clicks the reset configuration button in the System tab
- **THEN** the interface reveals an in-page confirmation prompt explaining that all Wi-Fi credentials, bound controllers, and password will be erased, without using browser-native dialogs

#### Scenario: Canceling configuration reset in UI
- **WHEN** the user cancels the in-page reset confirmation prompt
- **THEN** the confirmation prompt collapses and no API request is sent

#### Scenario: Confirming configuration reset in UI
- **WHEN** the user confirms the in-page reset prompt
- **THEN** the interface sends an authenticated POST request to `/api/reset`, clears local authentication state, displays a notice that the device is resetting and rebooting into setup mode, and disables the action buttons

### Requirement: Controller Binding and Provisioning Completion
The system SHALL persist bound controller configurations and adapter addresses and reboot into normal operation when finished.

#### Scenario: Binding controller MAC address
- **WHEN** an authenticated POST request is sent to /api/select with a valid colon-separated MAC address
- **THEN** the system saves the address to NVS and returns HTTP 200 OK

#### Scenario: Adding bound controller
- **WHEN** an authenticated POST request is sent to /api/controllers/add with a valid MAC address and non-empty name
- **THEN** the system appends the controller to the bound list in NVS and returns HTTP 200 OK

#### Scenario: Removing bound controller
- **WHEN** an authenticated POST request is sent to /api/controllers/remove with a bound MAC address
- **THEN** the system deletes the controller from the bound list in NVS and returns HTTP 200 OK

#### Scenario: Renaming bound controller
- **WHEN** an authenticated POST request is sent to /api/controllers/rename with a bound MAC address and new friendly name
- **THEN** the system updates the friendly name in NVS and returns HTTP 200 OK

#### Scenario: Exceeding maximum controller capacity
- **WHEN** a client attempts to add a 9th controller to a list already containing 8 controllers
- **THEN** the system rejects the request with HTTP status 400 Bad Request

#### Scenario: Completing setup
- **WHEN** an authenticated POST request is sent to /api/finish on a device with a portal password set
- **THEN** the system clears forceSetup, sets provisioned to true in NVS, returns HTTP 200 OK, and reboots into normal mode after 800 ms, regardless of whether an adapter address, bound controllers, or network wake settings are configured

#### Scenario: Completing setup without authentication
- **WHEN** a POST request is sent to /api/finish without a valid X-Auth-Token header or valid `bc_awake_sess` cookie
- **THEN** the system rejects the request with HTTP status 401 Unauthorized and does not clear forceSetup or modify provisioned state

### Requirement: Over-the-Air Firmware Upload Endpoint
The setup portal SHALL provide an authenticated HTTP POST endpoint accepting firmware binary streams to update the inactive flash partition and reboot upon completion, SHALL inhibit wake triggers during active uploads with a stall timeout, and SHALL reject update attempts while the host machine is powered on.

#### Scenario: Successful firmware update stream
- **WHEN** an authenticated POST request with a valid X-Auth-Token header or valid `bc_awake_sess` cookie is sent to /api/update containing a valid firmware binary payload while the host machine is in STATE_OFF
- **THEN** the system inhibits Bluetooth wake, Wake-on-LAN, and short power-button taps, pauses Bluetooth discovery, writes the binary to the inactive OTA bank, marks the partition bootable, returns HTTP 200 with {"ok":true}, and reboots after 800 ms

#### Scenario: Firmware update rejected while host is powered on
- **WHEN** an authenticated POST request is sent to /api/update while the host machine is in STATE_ON or STATE_BOOTING
- **THEN** the system rejects the update with HTTP status 409 Conflict, aborts the stream before modifying flash memory, and leaves the host machine unaffected

#### Scenario: Unauthorized firmware update attempt
- **WHEN** a POST request is sent to /api/update without a valid X-Auth-Token header or valid `bc_awake_sess` cookie, or its session is revoked before finalization
- **THEN** the system rejects the request with HTTP status 401 Unauthorized without writing or finalizing flash boot state, and aborts any in-progress upload while restoring wake

#### Scenario: Firmware write error or truncated payload
- **WHEN** the uploaded stream fails validation or encounters a flash write error
- **THEN** the system aborts the update, clears active OTA wake inhibition, restores Bluetooth wake or discovery for the current mode, returns HTTP status 500 with an error description, and remains running without rebooting into the corrupted partition

#### Scenario: Stalled firmware upload timeout
- **WHEN** an active OTA upload receives no data chunks for 30000 ms before completion
- **THEN** the system aborts the partial update, clears OTA wake inhibition, and restores Bluetooth wake or discovery so the device does not remain locked out of power-on

#### Scenario: Concurrent firmware upload rejected
- **WHEN** a second upload stream starts at chunk index 0 while an OTA update is already active
- **THEN** the system does not corrupt or overwrite the in-progress update session

### Requirement: Graceful Shutdown Setting Endpoint
The portal SHALL provide authenticated endpoints to read and persist the optional graceful shutdown setting, which is disabled by default.

#### Scenario: Reporting the setting
- **WHEN** an authenticated client performs a GET request to /api/status
- **THEN** the JSON response includes gracefulShutdown set to the persisted value and the current power state

#### Scenario: Saving the setting
- **WHEN** an authenticated POST request to /api/power carries a valid gracefulShutdown value
- **THEN** the system persists the value immediately and returns HTTP 200 with `{"ok":true}`

#### Scenario: Saving rejected without authentication
- **WHEN** a POST request is sent to /api/power without a valid X-Auth-Token header or valid `bc_awake_sess` cookie
- **THEN** the system rejects the request with HTTP status 401 Unauthorized without modifying stored configuration

### Requirement: Wake on Any Paired Controller Setting Endpoint
The setup portal SHALL report `wakeAnyController` in `GET /api/status` and provide an authenticated `POST /api/bt/settings` endpoint to persist and synchronize it at runtime on Dual-Mode Classic Bluetooth targets.

#### Scenario: Status reports wakeAnyController
- **WHEN** a client performs a GET request to `/api/status`
- **THEN** the JSON response includes boolean field `wakeAnyController` reflecting the persisted value

#### Scenario: Saving wakeAnyController on Classic target
- **WHEN** an authenticated POST request to `/api/bt/settings` carries a boolean `wakeAnyController` on a Classic Bluetooth target
- **THEN** the system persists the value to NVS immediately, updates the active Bluetooth wake filter without rebooting, and returns HTTP 200 with `{"ok":true}`

#### Scenario: Rejecting unauthenticated request
- **WHEN** a POST request is sent to `/api/bt/settings` without a valid `X-Auth-Token` header or valid `bc_awake_sess` cookie
- **THEN** the system rejects the request with HTTP status 401 Unauthorized without modifying stored configuration

#### Scenario: Rejecting missing or non-boolean payload
- **WHEN** an authenticated POST request to `/api/bt/settings` omits `wakeAnyController` or provides a non-boolean value
- **THEN** the system rejects the request with HTTP status 400 Bad Request without modifying stored configuration

#### Scenario: Rejecting request on BLE-only target
- **WHEN** an authenticated POST request is sent to `/api/bt/settings` on a BLE-only target
- **THEN** the system rejects the request with HTTP status 400 Bad Request without modifying stored configuration

## ADDED Requirements

### Requirement: Persistent Portal Sessions and Revocation
The system SHALL support up to 5 concurrent persistent browser sessions stored by SHA-256 hash in NVS, automatic cookie-based unlock, and explicit single-browser or multi-device session revocation.

#### Scenario: Enforcing maximum persistent session limit
- **WHEN** a user logs in with `remember` set to true on a 6th distinct browser while 5 persistent session hashes are already stored in NVS
- **THEN** the system evicts the oldest stored session hash and retains the 5 most recent sessions, while re-logging in from an already-remembered browser replaces its own session hash without consuming an additional slot

#### Scenario: Logging out current browser session
- **WHEN** a POST request is made to `/api/logout`
- **THEN** if authenticated via `bc_awake_sess` cookie the system removes that session hash from NVS; if authenticated via `X-Auth-Token` the system clears the temporary token (and removes any co-present valid cookie hash); if unauthenticated it leaves other stored sessions intact; in all cases it clears `bc_awake_sess` (`Max-Age=0`) and returns HTTP 200 with `{"ok":true}`

#### Scenario: Revoking all other active sessions
- **WHEN** an authenticated POST request is made to `/api/logout-all`
- **THEN** if authenticated via `bc_awake_sess` cookie the system removes all other persistent session hashes from NVS and clears any active temporary token while preserving only the caller's cookie session; if authenticated via `X-Auth-Token` it clears all persistent session hashes in NVS while keeping the caller's temporary token active; it returns HTTP 200 with `{"ok":true,"revoked":<count>}`; unauthenticated requests are rejected with HTTP status 401 Unauthorized

#### Scenario: Automatic unlock on portal load with remembered cookie
- **WHEN** a user loads the portal web interface while their browser holds an unrevoked `bc_awake_sess` cookie
- **THEN** the initial `GET /api/status` reports `authenticated` as true and the web interface skips the password screen and opens directly into the tabbed portal

#### Scenario: Remote session revocation detected during polling
- **WHEN** an authenticated browser tab polls `GET /api/status` (using either a temporary token or a `bc_awake_sess` cookie) and its session has been revoked remotely
- **THEN** the web interface detects `authenticated` as false, clears local session state, closes active pairing/polling timers, and returns to the unlock screen

#### Scenario: Keep me logged in checkbox and System tab Session card UI
- **WHEN** the portal password screen or System tab is displayed
- **THEN** the password screen includes an unchecked-by-default `"Keep me logged in for 30 days"` checkbox for both password creation and unlock, and the System tab includes a **Session** card showing the current session mode and other active device count alongside **Log out** and **Log out all other devices** controls with inline feedback and no browser-native dialogs
