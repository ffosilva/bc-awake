# Setup Portal Specification

## Purpose
Provides a captive WiFi access point and web interface for device configuration, controller discovery, and provisioning.

## Requirements

### Requirement: Setup Portal Activation
The system SHALL launch a WiFi SoftAP setup portal automatically when unconfigured, or when explicitly requested by user input while in STATE_OFF, and SHALL prevent the host computer from powering on while running in setup mode.

#### Scenario: Unconfigured board boots into setup portal
- **WHEN** the firmware boots and isConfigured is false or forceSetup is true
- **THEN** the system keeps PS_ON# released in STATE_OFF, does not start Wi-Fi station mode, launches the WiFi SoftAP broadcasting 'BC250_<SUFFIX>' on 192.168.4.1 with Bluetooth discovery enabled, and starts the web server

#### Scenario: Powering on host computer during setup portal
- **WHEN** the momentary button is tapped while the setup portal is active in STATE_OFF
- **THEN** the system ignores the button tap, keeps PS_ON# released to high-impedance, and prevents the host computer from powering on

#### Scenario: Button held for setup while off
- **WHEN** the momentary button is held continuously for 8000 ms or longer while in STATE_OFF in normal mode
- **THEN** the system sets forceSetup to true and restarts into the setup portal with PS_ON# released

#### Scenario: Setup mode initiated via serial command
- **WHEN** an 's' or 'S' character is received on the serial interface while in STATE_OFF
- **THEN** the system sets forceSetup to true and restarts into the setup portal, whereas receiving 's' or 'S' while in STATE_BOOTING or STATE_ON is ignored

#### Scenario: Button held to exit setup portal
- **WHEN** the momentary button is held continuously for 8000 ms while running in setup mode
- **THEN** the system clears forceSetup, sets provisioned to true, and reboots into normal operation mode

### Requirement: Captive Network and Web Serving
The system SHALL broadcast an open WiFi SoftAP named 'BC250_<SUFFIX>', where <SUFFIX> is the 6-character uppercase hexadecimal representation of the last 3 bytes of the factory Wi-Fi MAC address, and serve the embedded setup interface from firmware memory without triggering captive network detection.

#### Scenario: Client connects to setup network
- **WHEN** a client associates with the BC250 SoftAP (matching 'BC250_<SUFFIX>' using the board's last 3 MAC bytes)
- **THEN** the system does not intercept DNS queries or trigger OS captive portal detection, and the web server serves embedded gzipped index.html directly from firmware memory with Content-Encoding: gzip at root path '/' without requiring a mounted filesystem

#### Scenario: Unknown route handling
- **WHEN** an unmapped HTTP path outside the REST API and root endpoints is requested
- **THEN** the web server returns HTTP status 404 Not Found rather than redirecting or serving the setup interface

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

### Requirement: Wireless Device Discovery
The system SHALL discover nearby Bluetooth controllers and report them through the device discovery API, while avoiding continuous Classic Bluetooth inquiry discovery outside Setup Mode.

#### Scenario: Client requests discovered devices
- **WHEN** an authenticated GET request is received at /api/devices
- **THEN** the system returns a JSON list of discovered devices containing MAC address, friendly name, RSSI, and paged status

#### Scenario: Passive BLE discovery in standby mode
- **WHEN** the system runs on a BLE target in STATE_OFF normal operation mode
- **THEN** the passive BLE wake scan also records observed BLE advertisements into the device list without changing scan duty cycle so /api/devices returns nearby BLE devices in standby portal mode

#### Scenario: Host adapter MAC updated in standby mode on Classic target
- **WHEN** an authenticated POST request updates the host adapter MAC via /api/host while in normal standby mode (setupMode is false)
- **THEN** the system restarts Classic Bluetooth listening under the new host MAC without enabling continuous inquiry discovery

### Requirement: Interactive Controller Listener
The system SHALL capture incoming connection requests during setup to provide real-time controller detection while the host machine is in STATE_OFF, and SHALL reject sensing requests while the host is powered on.

#### Scenario: Controller pages during active listener session
- **WHEN** a paired controller pages the host adapter while an authenticated client is querying /api/listener/status and the host is in STATE_OFF
- **THEN** the system returns detected as true along with the controller MAC address, resolved or heuristic friendly name, and whether it is already bound

#### Scenario: Clearing or starting listener session
- **WHEN** an authenticated POST request is sent to /api/listener/start while the host is in STATE_OFF
- **THEN** the system clears the last-captured controller detection slot, arms a 60000 ms pairing timeout, activates pairing wake inhibition, and returns HTTP 200 OK

#### Scenario: Explicit cancellation of listener session
- **WHEN** an authenticated POST request is sent to /api/listener/stop
- **THEN** the system disarms the pairing timeout, deactivates pairing wake inhibition, and returns HTTP 200 OK

#### Scenario: Pairing timeout expires
- **WHEN** 60000 ms elapses following /api/listener/start without a controller being detected
- **THEN** the system automatically terminates the listener session, deactivates pairing wake inhibition, and returns timedOut as true in subsequent /api/listener/status queries

#### Scenario: Rapid flash burst on ESP32-CAM pairing start
- **WHEN** an authenticated POST request is sent to /api/listener/start on an ESP32-CAM target
- **THEN** the system starts the listener session while keeping the onboard flash LED (GPIO 4) LOW without pulsing

#### Scenario: Attempting to start listener while host machine is on
- **WHEN** an authenticated POST request is sent to /api/listener/start while the host is in STATE_BOOTING or STATE_ON
- **THEN** the system rejects the request with HTTP status 409 Conflict to prevent radio interference with the host's active Bluetooth adapter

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

### Requirement: Captive Portal User Interface Resilience
The setup web interface SHALL perform all user input entry, editing, and confirmations via in-page DOM elements without relying on browser-native dialog prompts (`window.prompt`, `window.alert`, `window.confirm`).

#### Scenario: Activating inline rename for bound controller
- **WHEN** a user clicks the rename button for a bound controller
- **THEN** the row switches to an inline editing state displaying an input pre-filled with the current friendly name alongside Save and Cancel actions, without invoking browser-native prompt dialogs

#### Scenario: Saving inline controller rename
- **WHEN** a user submits the inline edit with a valid non-empty name
- **THEN** the interface sends an authenticated POST request to /api/controllers/rename and updates the bound controller list with the new name upon success

#### Scenario: Canceling inline controller rename
- **WHEN** a user clicks the cancel action during an active inline edit
- **THEN** the row reverts to displaying the current name and standard action buttons without dispatching an API request

### Requirement: Network Wake Configuration
The system SHALL provide portal UI controls and API endpoints to configure network wake settings, credentials, standby portal access, and target hardware addresses, and SHALL allow network configuration while in setup mode regardless of host computer power state.

#### Scenario: Updating network wake settings with passphrase
- **WHEN** an authenticated POST request is received at /api/network with valid wolEnabled, optional standbyPortal, wifiSsid, wifiPassword, colon-delimited bc250Mac, and optional hostname
- **THEN** the system validates all fields before writing to NVS, persists the configuration to NVS, and returns HTTP 200 OK

#### Scenario: Updating network wake settings for an open network
- **WHEN** an authenticated POST request is received at /api/network with an empty wifiPassword and a non-empty wifiSsid
- **THEN** the system persists the configuration with an empty password and returns HTTP 200 OK

#### Scenario: Disabling network wake
- **WHEN** an authenticated POST request is received at /api/network with wolEnabled set to false
- **THEN** the system updates wolEnabled in NVS to false and returns HTTP 200 OK

#### Scenario: Enabling or disabling standby portal option
- **WHEN** an authenticated POST request is received at /api/network with a boolean standbyPortal field
- **THEN** the system persists standbyPortal to NVS and returns HTTP 200 OK, whereas a non-boolean standbyPortal value is rejected with HTTP status 400 Bad Request without modifying NVS

#### Scenario: Live application of network changes in standby mode
- **WHEN** an authenticated POST request to /api/network succeeds while running in normal standby mode (setupMode is false)
- **THEN** the system schedules an asynchronous live update (~800 ms after responding) that stops mDNS, the web server, and Wi-Fi if Wake-on-LAN is disabled or SSID is empty, stops mDNS and reconnects Wi-Fi (re-advertising mDNS under the updated hostname on connect if standbyPortal remains enabled) if SSID, password, bc250Mac, or hostname changed, or stops mDNS and the web server while keeping Wi-Fi and WOL active if only standbyPortal was unchecked

#### Scenario: Inspecting network wake status
- **WHEN** an authenticated GET request is received at /api/status
- **THEN** the response includes wolEnabled, standbyPortal, wifiSsid, bc250Mac, hostname, and an indicator of whether a Wi-Fi password is saved

#### Scenario: Updating network wake settings while host machine is on during setup mode
- **WHEN** an authenticated POST request is received at /api/network while the system is in setup mode and the host machine is in STATE_BOOTING or STATE_ON
- **THEN** the system accepts and persists the network configuration to NVS and returns HTTP 200 OK

#### Scenario: Attempting to update network wake settings while host machine is on
- **WHEN** an authenticated POST request is received at /api/network in normal station mode while the system is in STATE_BOOTING or STATE_ON
- **THEN** the system rejects the update with HTTP status 403 Forbidden without modifying stored network configuration

#### Scenario: Validating hostname format
- **WHEN** an authenticated POST request is received at /api/network with a hostname containing characters outside [a-z0-9-] or length exceeding 32 characters
- **THEN** the system rejects the update with HTTP status 400 Bad Request without modifying stored configuration

#### Scenario: Network tab help text documents mDNS and IP access
- **WHEN** the Network tab is displayed in the portal web interface
- **THEN** the Device Hostname and standby portal help text explain that the standby portal is reachable via `http://<hostname>.local` (mDNS) and by station IP address while off, and that router DHCP leases follow `bc250Mac`

### Requirement: Firmware Version and Target Reporting
The setup portal status API SHALL report the compiled firmware version and target hardware identifier, and the portal web interface SHALL display them.

#### Scenario: Status request returns version and target
- **WHEN** a client performs a GET request to /api/status
- **THEN** the JSON response includes string fields version and target reflecting the compiled firmware metadata

#### Scenario: Portal UI displays version badge
- **WHEN** the portal web interface is loaded in a browser
- **THEN** the header displays the active firmware version and target identifier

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

### Requirement: Setup Portal Firmware Update User Interface
The portal web interface SHALL provide an in-page firmware update interface with file selection and upload progress tracking, and SHALL disable firmware updates when the host machine is powered on.

#### Scenario: User selects and uploads firmware binary
- **WHEN** the user selects a .bin file and submits the update form in the portal UI while the host machine is in STATE_OFF
- **THEN** the UI transmits the file to /api/update using XMLHttpRequest with progress percentage displayed in real time

#### Scenario: Firmware update completes in UI
- **WHEN** the upload finishes successfully and receives HTTP 200
- **THEN** the UI displays a rebooting notice and waits for the board to restart

#### Scenario: Firmware update controls disabled while host is powered on
- **WHEN** the setup portal web interface loads or refreshes status while the host machine is in STATE_ON or STATE_BOOTING
- **THEN** the interface disables the firmware file input and update button, and displays an informative notice that firmware updates are only available while the machine is powered off

#### Scenario: Firmware update controls enabled when host is powered off
- **WHEN** the setup portal web interface status updates and the host machine is in STATE_OFF
- **THEN** the interface enables the firmware file input and clears any power lock notice

### Requirement: Persistent Web Portal and mDNS Service
The system SHALL run the HTTP web portal and REST API server in Setup Mode over SoftAP connectivity (without mDNS) and optionally during STATE_OFF over Wi-Fi Station connectivity with mDNS (`<hostname>.local` and `_http._tcp` on port 80) when `standbyPortal` is enabled, SHALL stop mDNS and the web server before disconnecting or powering off Wi-Fi or disabling `standbyPortal`, and SHALL NOT run the web server or mDNS during STATE_BOOTING or STATE_ON.

#### Scenario: Web server active in normal station mode
- **WHEN** the system operates in normal mode in STATE_OFF, Wi-Fi station connects, and standbyPortal is true
- **THEN** the system starts the HTTP web server on port 80 accessible via the station IP address and starts mDNS advertisement for the configured hostname

#### Scenario: Web server inactive in normal station mode when standby portal disabled
- **WHEN** the system operates in normal mode in STATE_OFF, Wi-Fi station connects, and standbyPortal is false
- **THEN** the HTTP web server does not bind or listen on port 80, mDNS advertisement remains disabled, and the web portal is kept offline

#### Scenario: Web server stopped when Wi-Fi disconnects or host powers on
- **WHEN** Wi-Fi disconnects or the system transitions out of STATE_OFF into STATE_BOOTING or STATE_ON
- **THEN** the system stops any active mDNS responder and HTTP web server, aborts any active pairing or OTA session, and clears the temporary in-memory session token before disconnecting or powering off Wi-Fi while preserving persistent NVS session hashes

#### Scenario: Web server deferred when Wi-Fi is disabled or disconnected
- **WHEN** the system boots or operates in normal operation mode while Wi-Fi is disabled or not connected
- **THEN** neither the HTTP web server nor mDNS attempts to start or bind on the network and the system runs normal power control and Bluetooth wake without asserting or resetting

#### Scenario: mDNS hostname advertised
- **WHEN** the system is running in normal station mode in STATE_OFF, Wi-Fi station is connected, and standbyPortal is true
- **THEN** the system registers the configured hostname (defaulting to `bc-awake.local`) and advertises the `_http._tcp` service on port 80 via mDNS

#### Scenario: mDNS disabled outside standby portal
- **WHEN** the system is running in Setup Mode over SoftAP, running in normal mode with standbyPortal set to false, disconnected from Wi-Fi, or running in STATE_BOOTING or STATE_ON
- **THEN** mDNS advertisement is disabled and the portal is not advertised via mDNS on the local network

#### Scenario: mDNS initialization failure does not block portal or WOL
- **WHEN** mDNS initialization fails after Wi-Fi station connects in STATE_OFF with standbyPortal enabled
- **THEN** the system logs a warning and continues running the HTTP web portal on the assigned station IP address and Wake-on-LAN listeners without interrupting normal standby operation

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

### Requirement: Setup Portal Interactive Pairing User Interface
The portal web interface SHALL provide real-time visual feedback, live countdown, mode-appropriate power-on pause reassurance, and explicit timeout handling during interactive controller pairing.

#### Scenario: Displaying pairing dialog with live countdown and notice
- **WHEN** the user initiates controller addition by clicking Add Controller
- **THEN** the modal displays a live countdown timer decrementing from 60 seconds and informs the user that host power is locked off while in setup mode, or that board power-on is paused while listening with the case button remaining active when accessed in standby mode

#### Scenario: Handling pairing listener timeout in interface
- **WHEN** the 60-second pairing timer expires without detecting a controller
- **THEN** the modal transitions to a timeout state informing the user that normal wake detection has resumed and provides Try Again and Close actions

#### Scenario: Canceling pairing in interface
- **WHEN** the user clicks the Cancel button in the active pairing modal
- **THEN** the interface sends an authenticated POST request to /api/listener/stop, stops polling, and closes the modal

#### Scenario: Confirming controller saved with cooldown reassurance
- **WHEN** the user saves a detected controller
- **THEN** the interface confirms that the controller was saved and displays a temporary notice that wake detection will resume after 15 seconds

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

### Requirement: Non-Blocking Configuration Warnings
The portal web interface SHALL indicate missing optional configuration as non-blocking warnings rather than preventing navigation or completion.

#### Scenario: Adapter address missing
- **WHEN** the Bluetooth tab is shown on a Classic target with no adapter address saved
- **THEN** the interface displays a notice that Bluetooth wake is inactive until an adapter address is set, and the Bluetooth tab label shows a warning indicator

#### Scenario: No controllers bound
- **WHEN** the Bluetooth tab is shown with no bound controllers and wake-on-any-paired-controller is disabled
- **THEN** the interface displays a notice that no controller can wake the host, without disabling any other tab or the exit setup action

#### Scenario: No controllers bound with wake-on-any enabled
- **WHEN** the Bluetooth tab is shown on a Classic target with no bound controllers and wake-on-any-paired-controller is enabled
- **THEN** the interface suppresses the "No controllers bound" notice while still displaying the missing adapter address warning if no adapter address is saved

### Requirement: Bluetooth Adapter Address Editing
On Classic Bluetooth targets, the Bluetooth tab SHALL allow viewing and saving the host adapter address independently of other settings, and SHALL disable interactive pairing until an adapter address is saved.

#### Scenario: Saving adapter address
- **WHEN** the user enters a valid colon-delimited MAC address in the adapter field and saves it
- **THEN** the interface sends an authenticated POST request to /api/host and confirms success inline

#### Scenario: Invalid adapter address
- **WHEN** the user enters a value that is not a valid colon-delimited MAC address
- **THEN** the save action is disabled and no request is sent

#### Scenario: Interactive pairing without adapter address
- **WHEN** no adapter address is saved on a Classic target
- **THEN** the Add controller action is disabled with an inline hint to set the adapter address first, while manual controller MAC entry remains available

#### Scenario: BLE target
- **WHEN** the Bluetooth tab is shown on a BLE target
- **THEN** no adapter address field is displayed and the BLE device picker is shown instead

### Requirement: Independent Section Saving
Each portal tab SHALL persist its own settings through its own save actions, and exiting setup SHALL NOT implicitly save settings from any tab.

#### Scenario: Saving network settings
- **WHEN** the user saves settings in the Network tab
- **THEN** only network wake settings are submitted to /api/network and the result is reported within the Network tab

#### Scenario: Exiting with unsaved edits
- **WHEN** the user triggers exit setup while a tab has unsaved edits
- **THEN** the interface does not submit those edits; only /api/finish is called

### Requirement: Setup Mode Reporting
The status API SHALL report whether the device is running in SoftAP setup mode, and the portal web interface SHALL show the exit setup action only in that mode.

#### Scenario: Status in setup mode
- **WHEN** a client performs a GET request to /api/status while the device runs the SoftAP setup portal
- **THEN** the JSON response includes setupMode set to true

#### Scenario: Status in normal mode
- **WHEN** a client performs a GET request to /api/status while the device runs in normal operation over Wi-Fi Station
- **THEN** the JSON response includes setupMode set to false

#### Scenario: Exit action visibility
- **WHEN** the System tab is displayed
- **THEN** the "Exit setup mode & reboot" action is visible only if setupMode is true

#### Scenario: Exiting setup from the System tab
- **WHEN** the user triggers "Exit setup mode & reboot" and /api/finish returns HTTP 200
- **THEN** the interface displays a rebooting notice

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

### Requirement: Motherboard Power Button Configuration User Interface
The portal web interface SHALL provide a Power tab allowing the user to configure and save the optional motherboard power button (`gracefulShutdown`) setting during setup mode.

#### Scenario: Displaying and saving motherboard power button setting
- **WHEN** the user opens the Power tab in setup mode, toggles the motherboard power button checkbox, and clicks Save
- **THEN** the interface sends an authenticated POST request to `/api/power` with the selected `gracefulShutdown` boolean and displays a confirmation message

### Requirement: Portal Password Form Submission and Credential Management
The portal web interface SHALL present the initial password creation and unlock screen within a semantic form that supports keyboard submission via the Enter key and provides standard credential attributes enabling web browser password managers to offer password saving without requiring a username.

#### Scenario: Submitting unlock via Enter key
- **WHEN** a user enters their password into the unlock input field and presses the Enter key
- **THEN** the interface dispatches the form submission, validates the input, and sends an authentication request to `/api/login` without requiring the user to click the Unlock button

#### Scenario: Submitting first-time password creation via Enter key
- **WHEN** a user enters matching passwords into the creation inputs and presses the Enter key in either field
- **THEN** the interface dispatches the form submission and sends the setup request to `/api/password` without requiring the user to click the Continue button

#### Scenario: Browser credential manager password saving compatibility
- **WHEN** a user successfully unlocks or creates a portal password
- **THEN** the password form provides semantic autocomplete attributes (`current-password` when unlocking, `new-password` when creating) and signals successful form submission to the browser to prompt the browser credential manager to save the password without requiring a username

### Requirement: Portal Branding and Visual Theme
The portal web interface SHALL adhere to the BC Awake branding identity and color palette.

#### Scenario: Visual styling adhering to branding palette
- **WHEN** a client loads the setup web interface
- **THEN** the interface renders the "BC Awake" brand identity using the official palette: background `#16171c`, card surface `#1f222a` (border `#2c323e`), electric blue primary accent `#0e92f6`, neon cyan secondary accent `#38e1ed`, and high-contrast foreground text `#e6edf3`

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

### Requirement: Wake on Any Paired Controller User Interface
The portal web interface SHALL provide a checkbox and save control on the Bluetooth tab for Classic targets to toggle `wakeAnyController`, and SHALL hide this control on BLE-only targets.

#### Scenario: Displaying and saving toggle on Classic target
- **WHEN** the user opens the Bluetooth tab on a Classic Bluetooth target, toggles the wake-on-any-paired-controller checkbox, and clicks Save
- **THEN** the interface sends an authenticated POST request to `/api/bt/settings` with the selected `wakeAnyController` boolean, refreshes status warnings, and displays an inline confirmation message

#### Scenario: Control hidden on BLE-only target
- **WHEN** the Bluetooth tab is displayed on a BLE-only target
- **THEN** the wake-on-any-paired-controller card and controls are hidden

#### Scenario: Explaining BLE broadcast filtering and optional binding
- **WHEN** the wake-on-any-paired-controller card is displayed on a Classic Bluetooth target
- **THEN** the interface explains that any paired controller targeting the host Bluetooth MAC can wake the board without individual binding, that undirected BLE broadcast packets are ignored, and that the bound controllers list remains optional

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
