# Configuration Storage Specification

## Purpose
Manages persistent non-volatile storage for controller bindings, adapter MACs, credentials, and runtime options.

## Requirements

### Requirement: Persistent Storage of Configuration Parameters
The system SHALL store and retrieve configuration keys from non-volatile storage under the 'bc250' namespace. All NVS namespace and key names SHALL NOT exceed 15 characters to adhere to ESP-IDF NVS limits.

#### Scenario: Loading configuration at startup
- **WHEN** the firmware boots
- **THEN** the system reads controllers list, hostAddr, passHash, forceSetup, wolEnabled, standbyPortal (using key 'standbyPortal'), wifiSsid, wifiPassword, bc250Mac, gracefulShutdown (using key 'graceful'), wakeAnyController (using key 'wakeAny'), provisioned (using key 'provisioned'), and persistent session hashes (using key 'sessions', retaining up to 5 valid unique 64-character lowercase SHA-256 hex digests in newest-last order) from NVS Preferences, treating absent keys as disabled, false, or empty

#### Scenario: Updating configuration values
- **WHEN** any configuration setter is called
- **THEN** the system writes the updated value to NVS immediately using a key of 15 characters or fewer

#### Scenario: Migrating legacy single controller configuration
- **WHEN** the firmware boots, the controllers key is absent in NVS, but a legacy wakeAddr key exists
- **THEN** the system imports the legacy address into the controllers list as a single bound controller and maintains wakeAddr mirroring

#### Scenario: Managing persistent session hashes
- **WHEN** persistent session hashes are added, removed, cleared, or rotated alongside a password hash change
- **THEN** the system stores at most 5 unique SHA-256 hex digests under NVS key 'sessions' (evicting the oldest entry on overflow, or replacing a caller's prior hash on re-login), supports removing a single hash or clearing all/other hashes with rollback on NVS failure, and writes session updates before password hash updates within one NVS write session (rolling back in-memory state and attempting best-effort NVS session restoration if password persistence fails)

### Requirement: Provisioning Status Evaluation
The system SHALL determine whether the device is fully provisioned based on explicit setup completion or required target-specific parameters.

#### Scenario: Provisioned Classic Bluetooth device
- **WHEN** provisioned is true or (passHash and hostAddr are non-empty strings and (at least one bound controller exists in the controllers list or wakeAnyController is true) on Classic BT targets)
- **THEN** isConfigured returns true

#### Scenario: Provisioned BLE device
- **WHEN** provisioned is true or (passHash and wakeAddr are both non-empty strings on BLE targets)
- **THEN** isConfigured returns true

#### Scenario: Missing required parameters
- **WHEN** provisioned is false and any required parameter is missing (or on Classic BT targets, both the controllers list is empty and wakeAnyController is false)
- **THEN** isConfigured returns false

### Requirement: Configuration Reset to Factory Defaults
The system SHALL clear all persistent configuration keys in non-volatile storage under the 'bc250' namespace, restore runtime configuration variables to factory defaults, and record a flag requesting setup mode on next boot.

#### Scenario: Resetting configuration to defaults
- **WHEN** a configuration reset is triggered
- **THEN** the system clears all stored keys in the 'bc250' NVS namespace (including 'sessions'), restores in-memory configuration to default values (empty controllers, empty hostAddr, empty passHash, empty sessionHashes, empty wifiSsid, empty wifiPassword, empty bc250Mac, default hostname, wolEnabled disabled, standbyPortal disabled, gracefulShutdown disabled, wakeAnyController disabled, provisioned disabled), sets forceSetup to true in NVS, and initiates a reboot into setup mode
