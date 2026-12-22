# Spec Delta

## MODIFIED Requirements

### Requirement: Portal Password Protection
The system SHALL require password authentication for configuration changes and sensitive status inspection, and SHALL issue single-session bearer tokens.

#### Scenario: First-time password creation
- **WHEN** a POST request is made to /api/password with a password of 6 or more characters and no password was previously set
- **THEN** the system stores the SHA-256 hash in NVS and returns a session token

#### Scenario: Authenticating with existing password
- **WHEN** a POST request is made to /api/login with the correct password
- **THEN** the system returns a valid session token for subsequent protected API requests

#### Scenario: Unauthorized access attempt
- **WHEN** a protected endpoint is called without a valid X-Auth-Token header
- **THEN** the system rejects the request with HTTP status 401 Unauthorized

#### Scenario: Unauthenticated status request
- **WHEN** a GET request is made to /api/status without a valid X-Auth-Token header
- **THEN** the system returns `authenticated` as false alongside only minimal boot/login fields (`version`, `target`, `passwordSet`, `configured`, `setupMode`, `mode`, `needsHost`, and `boardState`), omitting saved Wi-Fi SSID, MAC addresses, bound controllers, wake history, and blocklist

#### Scenario: Authenticated status request
- **WHEN** a GET request is made to /api/status with a valid X-Auth-Token header
- **THEN** the system returns `authenticated` as true alongside full configuration and state fields including `standbyPortal`, `wolEnabled`, `wifiSsid`, `hasWifiPassword`, `bc250Mac`, `hostname`, `hostAddr`, `wakeAddr`, `gracefulShutdown`, `wakeAnyController`, `controllers`, `wakeHistory`, and `blocklist`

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
- **THEN** the system schedules an asynchronous live update (~800 ms after responding) that stops Wi-Fi if Wake-on-LAN is disabled or SSID is empty, reconnects Wi-Fi if SSID, password, bc250Mac, or hostname changed, or stops only the web server if only standbyPortal was unchecked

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

### Requirement: Over-the-Air Firmware Upload Endpoint
The setup portal SHALL provide an authenticated HTTP POST endpoint accepting firmware binary streams to update the inactive flash partition and reboot upon completion, SHALL inhibit wake triggers during active uploads with a stall timeout, and SHALL reject update attempts while the host machine is powered on.

#### Scenario: Successful firmware update stream
- **WHEN** an authenticated POST request with valid X-Auth-Token is sent to /api/update containing a valid firmware binary payload while the host machine is in STATE_OFF
- **THEN** the system inhibits Bluetooth wake, Wake-on-LAN, and short power-button taps, pauses Bluetooth discovery, writes the binary to the inactive OTA bank, marks the partition bootable, returns HTTP 200 with {"ok":true}, and reboots after 800 ms

#### Scenario: Firmware update rejected while host is powered on
- **WHEN** an authenticated POST request is sent to /api/update while the host machine is in STATE_ON or STATE_BOOTING
- **THEN** the system rejects the update with HTTP status 409 Conflict, aborts the stream before modifying flash memory, and leaves the host machine unaffected

#### Scenario: Unauthorized firmware update attempt
- **WHEN** a POST request is sent to /api/update without a valid X-Auth-Token header
- **THEN** the system rejects the request with HTTP status 401 Unauthorized without writing to flash

#### Scenario: Firmware write error or truncated payload
- **WHEN** the uploaded stream fails validation or encounters a flash write error
- **THEN** the system aborts the update, clears active OTA wake inhibition, restores Bluetooth wake or discovery for the current mode, returns HTTP status 500 with an error description, and remains running without rebooting into the corrupted partition

#### Scenario: Stalled firmware upload timeout
- **WHEN** an active OTA upload receives no data chunks for 30000 ms before completion
- **THEN** the system aborts the partial update, clears OTA wake inhibition, and restores Bluetooth wake or discovery so the device does not remain locked out of power-on

#### Scenario: Concurrent firmware upload rejected
- **WHEN** a second upload stream starts at chunk index 0 while an OTA update is already active
- **THEN** the system does not corrupt or overwrite the in-progress update session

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
- **THEN** the system stops the HTTP web server, aborts any active pairing or OTA session, and clears the active session token before disconnecting Wi-Fi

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
- **WHEN** the standby portal stops and later restarts and an open browser tab polls /api/status with an invalidated token
- **THEN** the web interface detects `authenticated` is false, clears its stale session token, and returns to the unlock screen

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
