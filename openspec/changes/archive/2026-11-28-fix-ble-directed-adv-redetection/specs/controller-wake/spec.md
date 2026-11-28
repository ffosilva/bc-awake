# Spec Delta

## ADDED Requirements

### Requirement: Repeated BLE Directed Advertisement Detection
The system SHALL continuously re-arm BLE directed-advertisement (`ADV_DIRECT_IND`) reception on Dual-Mode ESP32 targets while Bluetooth scanning is active in STATE_OFF, so the same controller remains detectable across repeated sessions without rebooting.

#### Scenario: Repeated ADV_DIRECT_IND detection after wake cooldown expires
- **WHEN** a bound controller broadcasts `ADV_DIRECT_IND` packets during the 15000 ms post-shutdown wake cooldown window, and later broadcasts `ADV_DIRECT_IND` again after the cooldown has expired while the system remains in STATE_OFF
- **THEN** the system re-arms BLE directed-advertisement reception so the post-cooldown `ADV_DIRECT_IND` is still reported and powers on the machine without requiring a device reboot

#### Scenario: Repeated ADV_DIRECT_IND detection across pairing listener retries
- **WHEN** a BLE controller's `ADV_DIRECT_IND` was already observed before starting interactive pairing listener mode or during an earlier listener attempt, and the user starts or retries the pairing listener and activates the same controller again
- **THEN** the system re-arms BLE directed-advertisement reception and detects the controller again in the active listener session without requiring a device reboot

#### Scenario: Repeated ADV_DIRECT_IND detection after runtime binding
- **WHEN** an unbound BLE controller broadcasts `ADV_DIRECT_IND` while the system is in STATE_OFF, the controller MAC is subsequently added to the bound controllers list at runtime, and the user activates the controller again
- **THEN** the system re-arms BLE directed-advertisement reception so the newly bound controller is detected and powers on the machine without requiring a device reboot
