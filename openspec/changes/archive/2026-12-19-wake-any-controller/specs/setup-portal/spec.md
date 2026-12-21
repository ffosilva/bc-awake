# Spec Delta

## MODIFIED Requirements

### Requirement: Tabbed Portal Layout
After authentication, the portal web interface SHALL present its settings in four tabs — Bluetooth, Network, Power, and System — with the password screen as the only blocking step before them.

#### Scenario: Landing after login
- **WHEN** the user creates a password or logs in successfully
- **THEN** the interface shows the tabbed view with the Bluetooth tab selected, without requiring any intermediate configuration screen

#### Scenario: Landing with no Bluetooth adapter address saved
- **WHEN** the user logs in on a Classic Bluetooth target with no adapter address saved
- **THEN** the interface shows the tabbed view directly and does not force entry of the adapter address

#### Scenario: Switching tabs
- **WHEN** the user selects a different tab
- **THEN** the interface shows that tab's content without reloading the page or discarding the session token

#### Scenario: Tab contents
- **WHEN** the tabbed view is displayed
- **THEN** the Bluetooth tab contains the adapter address (Classic targets), the wake-on-any-paired-controller toggle (Classic targets), and bound controllers or BLE picker; the Network tab contains Wake-on-LAN, Wi-Fi, hostname, and BC250 Ethernet MAC settings; the Power tab contains live power state telemetry, ATX power supply controls (Power On and Force Cut Power with confirmation), and motherboard power button settings and pulse action; the System tab contains firmware information and update, password change, configuration reset, and the exit setup action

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

## ADDED Requirements

### Requirement: Wake on Any Paired Controller Setting Endpoint
The setup portal SHALL report `wakeAnyController` in `GET /api/status` and provide an authenticated `POST /api/bt/settings` endpoint to persist and synchronize it at runtime on Dual-Mode Classic Bluetooth targets.

#### Scenario: Status reports wakeAnyController
- **WHEN** a client performs a GET request to `/api/status`
- **THEN** the JSON response includes boolean field `wakeAnyController` reflecting the persisted value

#### Scenario: Saving wakeAnyController on Classic target
- **WHEN** an authenticated POST request to `/api/bt/settings` carries a boolean `wakeAnyController` on a Classic Bluetooth target
- **THEN** the system persists the value to NVS immediately, updates the active Bluetooth wake filter without rebooting, and returns HTTP 200 with `{"ok":true}`

#### Scenario: Rejecting unauthenticated request
- **WHEN** a POST request is sent to `/api/bt/settings` without a valid `X-Auth-Token` header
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
