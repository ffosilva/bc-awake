# Spec Delta

## MODIFIED Requirements

### Requirement: Persistent Storage of Configuration Parameters
The system SHALL store and retrieve configuration keys from non-volatile storage under the 'bc250' namespace. All NVS namespace and key names SHALL NOT exceed 15 characters to adhere to ESP-IDF NVS limits.

#### Scenario: Loading configuration at startup
- **WHEN** the firmware boots
- **THEN** the system reads controllers list, hostAddr, passHash, forceSetup, wolEnabled, wifiSsid, wifiPassword, bc250Mac, gracefulShutdown (using key 'graceful'), wakeAnyController (using key 'wakeAny'), provisioned (using key 'provisioned'), wakeHistory (using key 'wakeHist'), and blocklist (using key 'blocklist') from NVS Preferences, treating absent boolean keys as disabled or false and absent list keys as empty

#### Scenario: Updating configuration values
- **WHEN** any configuration setter is called
- **THEN** the system writes the updated value to NVS immediately using a key of 15 characters or fewer

#### Scenario: Migrating legacy single controller configuration
- **WHEN** the firmware boots, the controllers key is absent in NVS, but a legacy wakeAddr key exists
- **THEN** the system imports the legacy address into the controllers list as a single bound controller and maintains wakeAddr mirroring

### Requirement: Configuration Reset to Factory Defaults
The system SHALL clear all persistent configuration keys in non-volatile storage under the 'bc250' namespace, restore runtime configuration variables to factory defaults, and record a flag requesting setup mode on next boot.

#### Scenario: Resetting configuration to defaults
- **WHEN** a configuration reset is triggered
- **THEN** the system clears all stored keys in the 'bc250' NVS namespace, restores in-memory configuration to default values (empty controllers, empty hostAddr, empty passHash, empty wifiSsid, empty wifiPassword, empty bc250Mac, default hostname, wolEnabled disabled, gracefulShutdown disabled, wakeAnyController disabled, provisioned disabled, empty wakeHistory, empty blocklist), sets forceSetup to true in NVS, and initiates a reboot into setup mode

## ADDED Requirements

### Requirement: Bluetooth Wake History Persistence
The system SHALL persist up to 5 unique Bluetooth wake history entries in newest-first order under NVS key `wakeHist`, deduplicating repeated wakes from the same MAC address.

#### Scenario: Recording a new Bluetooth wake
- **WHEN** a Bluetooth device whose MAC is not yet in `wakeHistory` triggers power-on
- **THEN** the system sanitizes the label (capped at 32 bytes without splitting UTF-8 characters), normalizes transport (`classic`, `ble`, or empty), masks Class of Device to 24 bits, inserts the entry at index 0, and persists the list to NVS under key `wakeHist`

#### Scenario: Deduplicating a repeated wake from an existing MAC
- **WHEN** a Bluetooth device whose MAC already appears in `wakeHistory` triggers power-on again
- **THEN** the system removes the older entry for that MAC, inserts the refreshed entry at index 0 without creating a duplicate, and persists the list to NVS

#### Scenario: Enforcing the 5-entry unique capacity
- **WHEN** a 6th unique Bluetooth MAC triggers power-on while `wakeHistory` already contains 5 entries
- **THEN** the system inserts the new entry at index 0, evicts the oldest entry at index 4, and persists the 5-entry list to NVS

### Requirement: Bluetooth Blocklist Persistence and Mutual Exclusivity
The system SHALL persist up to 16 blocked Bluetooth device entries under NVS key `blocklist` and SHALL keep the bound controllers list and the blocklist mutually exclusive.

#### Scenario: Adding a MAC to the blocklist
- **WHEN** a valid MAC not yet on the blocklist is added while fewer than 16 entries are stored
- **THEN** the system normalizes the MAC to lowercase, sanitizes the label (capped at 32 bytes), normalizes transport (`classic`, `ble`, or empty), masks Class of Device to 24 bits, and persists the list to NVS under key `blocklist`

#### Scenario: Rejecting blocklist additions past capacity
- **WHEN** a caller attempts to add a new unique MAC to the blocklist while 16 entries are already stored
- **THEN** the system rejects the addition without modifying the existing blocklist

#### Scenario: Removing a MAC from the blocklist
- **WHEN** a MAC present on the blocklist is removed
- **THEN** the system deletes the entry and persists the updated list to NVS immediately

#### Scenario: Blocking a currently bound controller
- **WHEN** a MAC currently present in the bound controllers list is added to the blocklist
- **THEN** the system removes that MAC from the bound controllers list (updating `wakeAddr` mirroring if it was index 0) and writes both `blocklist` and `controllers`/`wakeAddr` within a single NVS session, rolling back in-memory changes and reporting failure if persistence fails

#### Scenario: Binding a currently blocked MAC
- **WHEN** a MAC currently present on the blocklist is explicitly added to the bound controllers list
- **THEN** the system removes that MAC from the blocklist and writes both keys within a single NVS session, rolling back in-memory changes and reporting failure if persistence fails

#### Scenario: Boot reconciliation between controllers and blocklist
- **WHEN** the firmware loads configuration at startup and finds the same MAC in both `controllers` and `blocklist`
- **THEN** the blocklist takes precedence, removing the MAC from `controllers`, updating `wakeAddr` mirroring, and persisting the reconciled state to NVS
