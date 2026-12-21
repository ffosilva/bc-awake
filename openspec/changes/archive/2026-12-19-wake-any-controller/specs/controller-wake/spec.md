# Spec Delta

## MODIFIED Requirements

### Requirement: Controller Wake Detection
The system SHALL power on the host computer when any bound wireless controller from the authorized controllers list (up to 8) is detected—or, on Dual-Mode targets with wake-on-any-paired-controller enabled, when an eligible connection attempt targeting the host adapter MAC is detected—while the system is in STATE_OFF in normal operation mode, and SHALL ignore wake triggers while running in setup mode.

#### Scenario: Bound controller activated while machine is off
- **WHEN** any controller present in the bound controllers list is observed within 4000 ms while in STATE_OFF, wake is not inhibited, and setup mode is not active
- **THEN** the system triggers powerOn, asserts PS_ON#, and transitions to STATE_BOOTING

#### Scenario: Bound controller activated during setup mode
- **WHEN** any bound controller is observed while the device is running in setup mode
- **THEN** the system does not trigger powerOn, keeps PS_ON# released, and remains in STATE_OFF

#### Scenario: Unbound controller activated
- **WHEN** an incoming connection request is received from a controller MAC not present in the bound controllers list and wake-on-any-paired-controller is disabled
- **THEN** the system rejects the connection without triggering power-on and remains in STATE_OFF

### Requirement: Classic Bluetooth Host Impersonation
The system SHALL run dual-mode Bluetooth (Classic BR/EDR page listening + BLE passive scanning) under the host PC's Public adapter MAC address on ESP32 targets while in STATE_OFF, rejecting incoming BR/EDR connection requests without link authentication, requesting the remote device name on incoming BR/EDR connection requests only while interactive controller pairing listener mode is active, passively scanning for BLE advertisements (detecting bound controller MACs in normal wake mode, `ADV_DIRECT_IND` directed to the host MAC when wake-on-any-paired-controller is enabled in normal wake mode, and `ADV_DIRECT_IND` directed to the host MAC or gamepad-appearance advertisements in interactive pairing listener mode), and SHALL completely disable and de-initialize the Bluetooth controller while the host is booting or powered on.

#### Scenario: Controller pages the host adapter
- **WHEN** a paired controller attempts a BR/EDR connection to the host adapter MAC while the machine is in STATE_OFF in normal mode
- **THEN** the system checks if the sender MAC matches any bound controller (or matches an eligible controller Class of Device when wake-on-any-paired-controller is enabled), marks presence if matched, immediately rejects the HCI connection request without link authentication or remote name request, and powers on the machine if matched

#### Scenario: Bound controller sends BLE advertisement while machine is off
- **WHEN** a bound controller broadcasts any BLE advertisement (including `ADV_DIRECT_IND` directed to the host adapter MAC) while the machine is in STATE_OFF in normal mode
- **THEN** the system matches the advertiser MAC against the bound controllers list, marks presence without issuing any BLE connection or BR/EDR remote name request, and powers on the machine

#### Scenario: Controller pages or sends BLE advertisement during active pairing listener
- **WHEN** a controller attempts a BR/EDR connection to the host adapter MAC, or broadcasts a BLE `ADV_DIRECT_IND` directed to the host adapter MAC or a BLE gamepad-appearance advertisement, while interactive controller pairing listener mode is active in setup mode
- **THEN** the system records the incoming controller details, requests the remote device name for BR/EDR requests if not yet cached, immediately rejects any BR/EDR HCI connection request without powering on the machine, and does not issue BR/EDR name requests for BLE advertisements

#### Scenario: System transitions out of STATE_OFF
- **WHEN** the system leaves STATE_OFF into STATE_BOOTING or STATE_ON
- **THEN** the system disables and de-initializes the Bluetooth controller completely so no radio activity or MAC conflict occurs while the host is running

#### Scenario: Discovery requested while Bluetooth controller is already running
- **WHEN** wakeSetDiscovery is invoked while the Classic Bluetooth controller is already initialized and enabled
- **THEN** the system reuses the active Bluetooth controller session without re-calling esp_iface_mac_addr_set, re-registering VHCI callbacks, or issuing an HCI Reset

#### Scenario: Portal or fallback SoftAP starts while host is powered on
- **WHEN** the host is in STATE_BOOTING or STATE_ON
- **THEN** the Bluetooth controller remains completely disabled and de-initialized

## ADDED Requirements

### Requirement: Wake on Any Paired Controller
On Dual-Mode ESP32 targets with wake-on-any-paired-controller enabled and a host adapter MAC configured, the system SHALL wake from STATE_OFF on incoming Classic BR/EDR connection requests with a controller Class of Device (Peripheral Joystick, Gamepad, or uncategorized Peripheral) or on BLE `ADV_DIRECT_IND` directed to the host adapter MAC.

#### Scenario: Unbound Classic controller pages host adapter
- **WHEN** wake-on-any-paired-controller is enabled, the system is in STATE_OFF in normal mode with wake not inhibited, and an unbound device attempts a BR/EDR connection to the host adapter MAC with major class Peripheral (`0x05`) and minor class Joystick (`0x01`), Gamepad (`0x02`), or uncategorized (`0x00`)
- **THEN** the system marks wake presence, rejects the HCI connection request without authentication or remote name request, and powers on the host

#### Scenario: Unbound non-controller Classic device pages host adapter
- **WHEN** wake-on-any-paired-controller is enabled and an unbound device attempts a BR/EDR connection to the host adapter MAC with a non-controller Class of Device (such as Audio/Video, Phone, Computer, Keyboard, Mouse, or Keyboard/Mouse combo)
- **THEN** the system rejects the HCI connection request without marking wake presence and remains in STATE_OFF

#### Scenario: Unbound BLE controller sends ADV_DIRECT_IND to host adapter
- **WHEN** wake-on-any-paired-controller is enabled, the system is in STATE_OFF in normal mode with wake not inhibited, and an unbound device sends a BLE `ADV_DIRECT_IND` addressed to the host adapter Public MAC
- **THEN** the system marks wake presence without issuing any BLE connection or BR/EDR remote name request and powers on the host

#### Scenario: Unbound BLE device sends undirected advertisements
- **WHEN** wake-on-any-paired-controller is enabled and any unbound device broadcasts undirected BLE advertisements (`ADV_IND`, `ADV_NONCONN_IND`, `ADV_SCAN_IND`, or `SCAN_RSP`), even with a gamepad appearance or high packet rate
- **THEN** the system ignores those advertisements for wake detection and remains in STATE_OFF

#### Scenario: Additive operation with bound controllers list
- **WHEN** wake-on-any-paired-controller is enabled and the host adapter MAC is set
- **THEN** wake detection operates even when the bound controllers list is empty, and explicitly bound controllers continue to trigger wake regardless of Class of Device or advertisement type

#### Scenario: Wake inhibitors suppress wake-on-any triggers
- **WHEN** an eligible unbound Classic controller or BLE `ADV_DIRECT_IND` arrives during the 15000 ms post-shutdown cooldown, during active interactive pairing listener mode, or during setup mode
- **THEN** the system ignores the wake trigger and remains in STATE_OFF

#### Scenario: Runtime synchronization without reboot
- **WHEN** wake-on-any-paired-controller is toggled via the setup portal REST API while the system is running
- **THEN** the system immediately updates the active wake filter without requiring a reboot
