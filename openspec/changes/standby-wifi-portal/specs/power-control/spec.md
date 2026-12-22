# Spec Delta

## MODIFIED Requirements

### Requirement: Push-Button Power On
The system SHALL trigger a system power-on sequence when the momentary power button is tapped while in STATE_OFF in normal operation mode, but SHALL NOT trigger power-on while running in setup mode or during an active OTA firmware update.

#### Scenario: Short button press while off
- **WHEN** the momentary button is pressed and released in under 8000 ms while in STATE_OFF and neither setup mode nor an active OTA firmware update is active
- **THEN** the system asserts PS_ON# LOW, starts the boot timer, and transitions to STATE_BOOTING

#### Scenario: Short button press while off during pairing mode
- **WHEN** the momentary button is pressed and released in under 8000 ms while in setup mode or controller pairing mode
- **THEN** the system ignores the power-on tap, keeps PS_ON# released to high-impedance, and maintains STATE_OFF

#### Scenario: Short button press while off during active OTA update
- **WHEN** the momentary button is pressed and released in under 8000 ms while an OTA firmware upload is active in STATE_OFF
- **THEN** the system ignores the power-on tap, keeps PS_ON# released to high-impedance, and maintains STATE_OFF
