# Spec Delta

## MODIFIED Requirements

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
