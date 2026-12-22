# Spec Delta

## MODIFIED Requirements

### Requirement: Controller Wake Detection
The system SHALL power on the host computer on authorized bound or wake-on-any Bluetooth controller triggers in normal `STATE_OFF` operation, SHALL ignore blocked MACs and setup mode triggers, and SHALL capture waking Bluetooth source details upon uninhibited power-on.

#### Scenario: Bound controller activated while machine is off
- **WHEN** any controller present in the bound controllers list and not on the blocklist is observed within 4000 ms while in STATE_OFF, wake is not inhibited, and setup mode is not active
- **THEN** the system records the waking device details in wake history, triggers powerOn, asserts PS_ON#, and transitions to STATE_BOOTING

#### Scenario: Wake-on-any controller activated while machine is off
- **WHEN** wake-on-any-paired-controller is enabled on a Dual-Mode target in normal STATE_OFF operation, an unblocked eligible controller targeting the host adapter MAC is observed without wake inhibition
- **THEN** the system records the waking device details in wake history, triggers powerOn, asserts PS_ON#, and transitions to STATE_BOOTING

#### Scenario: Bound controller activated during setup mode
- **WHEN** any bound controller is observed while the device is running in setup mode
- **THEN** the system does not record wake history, does not trigger powerOn, keeps PS_ON# released, and remains in STATE_OFF

#### Scenario: Unbound controller activated
- **WHEN** an incoming connection request is received from a controller MAC not present in the bound controllers list and wake-on-any-paired-controller is disabled
- **THEN** the system rejects the connection without triggering power-on or recording wake history and remains in STATE_OFF

### Requirement: Wake Cooldown Inhibitor
The system SHALL inhibit controller wake triggers for a defined cooldown duration following every power-off event.

#### Scenario: Controller reconnect packets during cooldown
- **WHEN** controller activity is detected within 15000 ms after transitioning to STATE_OFF
- **THEN** the system ignores the wake signal and remains in STATE_OFF

#### Scenario: Sighting during cooldown ignored after cooldown expires
- **WHEN** a controller packet is received during the 15000 ms cooldown window and no fresh sighting arrives after the cooldown ends
- **THEN** the system ignores the stale pre-cooldown sighting once the cooldown expires, does not trigger power-on, and does not modify Bluetooth wake history

## ADDED Requirements

### Requirement: Bluetooth Wake Blocklist Enforcement
The system SHALL evaluate the persistent Bluetooth blocklist before bound-controller matching and wake-on-any matching on both Dual-Mode Classic+BLE and BLE-only targets, while keeping interactive pairing listener detection available for blocked MACs.

#### Scenario: Blocked Classic BR/EDR device pages host adapter
- **WHEN** a MAC on the blocklist attempts a BR/EDR connection to the host adapter MAC in normal mode (even if wake-on-any-paired-controller is enabled)
- **THEN** the system does not mark wake presence, does not record wake history, immediately rejects the HCI connection request without link authentication or remote name request, and remains in STATE_OFF

#### Scenario: Blocked BLE device advertises on Dual-Mode target
- **WHEN** a MAC on the blocklist broadcasts a directed (`ADV_DIRECT_IND`) or undirected BLE advertisement on a Dual-Mode target in normal mode
- **THEN** the system ignores the packet for wake detection and wake history, leaves BLE directed-advertisement re-arming active for future packets, and remains in STATE_OFF

#### Scenario: Blocked BLE device advertises on BLE-only target
- **WHEN** a MAC on the blocklist broadcasts a BLE advertisement on a BLE-only target in normal mode
- **THEN** the system ignores the advertisement for wake detection and wake history and remains in STATE_OFF

#### Scenario: Runtime blocklist synchronization without reboot
- **WHEN** a MAC is added to or removed from the blocklist via the setup portal REST API while the system is running
- **THEN** the system immediately updates the active in-memory blocklist filter without requiring a reboot

#### Scenario: Pairing listener still detects a blocked MAC
- **WHEN** a blocked device attempts connection while interactive controller pairing listener mode is active
- **THEN** the system still reports the device as detected in the listener so the user can intentionally re-bind it (which removes it from the blocklist)

### Requirement: Bluetooth Wake Source Capture and Identification
The system SHALL capture the waking device's MAC address, transport (`classic` or `ble`), and Classic Class of Device or BLE advertised name only when an uninhibited Bluetooth wake triggers power-on, and SHALL resolve an offline human-readable label.

#### Scenario: Non-wake events do not record wake history
- **WHEN** power-on is triggered by the physical button or Wake-on-LAN, or when a Bluetooth packet arrives during the 15000 ms cooldown, interactive pairing listener mode, or setup mode
- **THEN** the system does not modify the Bluetooth wake history

#### Scenario: Label resolution priority
- **WHEN** the system resolves an identification label for a Bluetooth wake entry
- **THEN** it follows this priority order:
  1. Saved non-generic bound controller name (excluding placeholders such as `"Controller"`, `"Wireless Controller"`, or `"Controller N"`)
  2. Advertised device name (when present)
  3. Random/locally administered address check (skipping vendor OUI lookup, returning `"Random BLE Device"` for BLE or continuing to Class of Device category for Classic)
  4. IEEE MA-L controller brand label when Class of Device is a Peripheral controller/uncategorized or when Class of Device is 0 for a gaming-only brand (PlayStation, Nintendo, Valve, 8BitDo)
  5. `"<Vendor> · <Category>"` when both IEEE vendor and Classic Class of Device category are known, or `"<Vendor>"` alone (BLE labels remain vendor-only because transport is shown separately)
  6. Classic Class of Device category alone, or fallback `"BLE Device"` / `"Bluetooth Device"`

#### Scenario: Classic non-controller Class of Device labeling
- **WHEN** a Classic BR/EDR device is identified from its Class of Device
- **THEN** the system distinguishes common categories including Gamepad, Joystick, Keyboard, Mouse, Keyboard/Mouse, Peripheral, Audio, Phone, Computer, and Wearable
