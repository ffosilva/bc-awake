# Network Wake Specification

## Purpose
Provides Wi-Fi station connectivity and Wake-on-LAN (WOL) magic packet interception to power on the system from an unpowered state.

## Requirements

### Requirement: Wi-Fi Station Management for Network Wake
The system SHALL manage Wi-Fi station (STA) connectivity exclusively in STATE_OFF when network wake is enabled, applying target Wi-Fi TX power limits before connection initiation and assigning the configured station MAC address, optionally hosting the standby web portal on port 80 with mDNS advertisement when `standbyPortal` is enabled while connected in STATE_OFF, and stopping mDNS, any active web server, and station connectivity before host power-on or running states.

#### Scenario: Network wake enabled with configured Wi-Fi credentials
- **WHEN** the system enters normal operation mode in STATE_OFF with wolEnabled set to true and a non-empty wifiSsid configured
- **THEN** the system sets the Wi-Fi Station MAC address to the configured bc250Mac, clamps PHY TX power to the target's configured limit before initiating the connection, connects to the configured access point, and maintains the configured Wi-Fi TX power limit

#### Scenario: Standby web portal enabled when Wi-Fi connects
- **WHEN** Wi-Fi station mode connects in STATE_OFF during normal operation mode and standbyPortal is true
- **THEN** the system starts the HTTP web portal on port 80 accessible by the assigned station IP address and starts mDNS advertisement for `<hostname>.local` (defaulting to `bc-awake.local`) and `_http._tcp` on port 80, continuing IP portal access and WOL magic packet listening normally if mDNS initialization fails

#### Scenario: Standby web portal disabled when Wi-Fi connects
- **WHEN** Wi-Fi station mode connects in STATE_OFF during normal operation mode and standbyPortal is false
- **THEN** the system does not start the HTTP web server or mDNS advertisement and operates strictly as a headless WOL listener

#### Scenario: Connecting to an open passwordless network
- **WHEN** the system initiates a Wi-Fi station connection with wolEnabled set to true and wifiPassword is empty
- **THEN** the system connects to the network using open authentication without requiring a passphrase

#### Scenario: Network wake disabled or unconfigured
- **WHEN** the system enters normal operation mode with wolEnabled set to false or wifiSsid empty
- **THEN** the system keeps the Wi-Fi station interface disabled and operates strictly offline

#### Scenario: Wi-Fi connection lost in normal mode
- **WHEN** an established Wi-Fi station connection drops while the system is running in STATE_OFF
- **THEN** the system stops any active mDNS responder and standby web server and clears the temporary in-memory session token while preserving persistent NVS session hashes before periodically attempting non-blocking reconnection in the background without obstructing button sense or Bluetooth loops

#### Scenario: Wi-Fi fallback SoftAP activates while host is powered on
- **WHEN** the host is in STATE_BOOTING or STATE_ON
- **THEN** the Wi-Fi radio is powered off and the fallback SoftAP does not activate

#### Scenario: Power state transitions to booting or on
- **WHEN** the system transitions from STATE_OFF to STATE_BOOTING or STATE_ON
- **THEN** the system immediately stops any active mDNS responder, standby web server, pairing session, or OTA upload, clears the temporary in-memory session token while preserving persistent NVS session hashes, disconnects Wi-Fi, stops UDP listeners, and powers down the Wi-Fi radio without initiating reconnection or deferring MAC address swapping

#### Scenario: Host boot aborts or times out before reaching STATE_ON
- **WHEN** the system transitions from STATE_BOOTING back to STATE_OFF due to watchdog timeout or cancellation
- **THEN** the system re-initializes Wi-Fi station connectivity with the configured bc250Mac if network wake is enabled

#### Scenario: Power state transitions back to off
- **WHEN** the system transitions from STATE_ON to STATE_OFF with a configured bc250Mac and wolEnabled set to true
- **THEN** the system enables Wi-Fi Station mode, sets the Wi-Fi Station MAC address to bc250Mac, clamps PHY TX power to the target limit, connects to the configured access point, and listens for WOL magic packets

#### Scenario: Live network reconfiguration from standby portal
- **WHEN** network settings are saved via the standby portal while in STATE_OFF
- **THEN** the system returns HTTP 200 first and applies the change asynchronously without rebooting Bluetooth, stopping both the mDNS responder and web server while keeping Wi-Fi and WOL active if only standbyPortal was unchecked, stopping mDNS, the web server, and Wi-Fi if Wake-on-LAN was disabled or SSID cleared, or stopping mDNS and reconnecting Wi-Fi (re-advertising mDNS under the updated hostname once reconnected if standbyPortal remains enabled) if SSID, password, MAC, or hostname changed

### Requirement: Wake-on-LAN Magic Packet Detection
The system SHALL inspect incoming UDP datagrams on WOL ports while in STATE_OFF and trigger a power-on sequence upon receiving a valid magic packet targeting the configured BC250 Ethernet MAC address, but SHALL ignore magic packets while setup mode or an active OTA firmware update is active.

#### Scenario: Valid magic packet received while machine is off
- **WHEN** a UDP datagram containing 6 bytes of 0xFF followed by 16 iterations of bc250Mac is received on port 9 or port 7 while in STATE_OFF, wake is not inhibited, and setup mode is not active
- **THEN** the system triggers powerOn, asserts PS_ON#, and transitions to STATE_BOOTING

#### Scenario: Magic packet received during setup mode
- **WHEN** a magic packet is received while the device is in setup mode
- **THEN** the system discards the packet and remains in the unpowered state

#### Scenario: Magic packet received during active OTA firmware update
- **WHEN** a valid magic packet is received while an OTA firmware upload is active in STATE_OFF
- **THEN** the system ignores the packet and remains in STATE_OFF until the update finishes, aborts, or stalls

#### Scenario: Magic packet received during power-off cooldown
- **WHEN** a valid magic packet is received within the wake cooldown window following a power-off event
- **THEN** the system ignores the packet and remains in STATE_OFF

#### Scenario: Magic packet received while machine is booting or running
- **WHEN** a valid magic packet is received while the system is in STATE_BOOTING or STATE_ON
- **THEN** the system ignores the packet without resetting or toggling power lines

#### Scenario: Incoming packet does not match target MAC
- **WHEN** an incoming UDP packet on port 9 or port 7 does not match the configured bc250Mac payload
- **THEN** the system discards the packet without altering power state
