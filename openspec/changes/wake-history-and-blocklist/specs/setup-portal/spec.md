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
- **THEN** the Bluetooth tab contains the adapter address (Classic targets), the wake-on-any-paired-controller toggle (Classic targets), bound controllers or BLE picker, the Recent Bluetooth wakes card (all targets), and the Blocked devices card (all targets); the Network tab contains Wake-on-LAN, Wi-Fi, hostname, and BC250 Ethernet MAC settings; the Power tab contains live power state telemetry, ATX power supply controls (Power On and Force Cut Power with confirmation), and motherboard power button settings and pulse action; the System tab contains firmware information and update, password change, configuration reset, and the exit setup action

## ADDED Requirements

### Requirement: Recent Bluetooth Wakes and Blocklist API
The setup portal SHALL report `wakeHistory` and `blocklist` in `GET /api/status` and provide authenticated `POST /api/bt/blocklist/add` and `POST /api/bt/blocklist/remove` endpoints to manage the Bluetooth blocklist on all targets.

#### Scenario: Status reports wake history and blocklist
- **WHEN** a client performs a GET request to `/api/status`
- **THEN** the JSON response includes `wakeHistory` (up to 5 newest-first objects with `mac`, `name`, `transport`, `cod`, and `blocked`) and `blocklist` (up to 16 objects with `mac`, `name`, `transport`, and `cod`)

#### Scenario: Adding a MAC to the blocklist
- **WHEN** an authenticated POST request is sent to `/api/bt/blocklist/add` with a valid colon-separated MAC (and optional `name`, `transport`, and `cod`)
- **THEN** the system defaults empty `transport` to `"ble"` on BLE-only targets, removes the MAC from bound controllers if present, persists it to the blocklist in NVS, synchronizes active wake filters immediately, and returns HTTP 200 with `{"ok":true}`

#### Scenario: Rejecting invalid, unauthorized, or unpersistable blocklist additions
- **WHEN** a POST request to `/api/bt/blocklist/add` lacks a valid `X-Auth-Token` header, provides an invalid MAC address or non-empty `transport` outside `classic`/`ble`, exceeds the 16-entry blocklist limit, or fails NVS persistence
- **THEN** the system returns HTTP 401 Unauthorized, HTTP 400 Bad Request, HTTP 400 Bad Request (limit reached), or HTTP 500 Internal Server Error respectively without leaving inconsistent stored configuration

#### Scenario: Removing a MAC from the blocklist
- **WHEN** an authenticated POST request is sent to `/api/bt/blocklist/remove` with a MAC present on the blocklist
- **THEN** the system deletes the entry from NVS, synchronizes active wake filters immediately, and returns HTTP 200 with `{"ok":true}`

#### Scenario: Rejecting unauthorized, missing, or unpersistable blocklist removals
- **WHEN** a POST request to `/api/bt/blocklist/remove` lacks a valid `X-Auth-Token` header, specifies a MAC not on the blocklist, or fails NVS persistence
- **THEN** the system returns HTTP 401 Unauthorized, HTTP 404 Not Found, or HTTP 500 Internal Server Error respectively without leaving inconsistent stored configuration

### Requirement: Recent Bluetooth Wakes and Blocklist User Interface
On both Classic Bluetooth and BLE-only targets, the Bluetooth tab SHALL display a **Recent Bluetooth wakes** card and a **Blocked devices** card using the BC Awake visual theme and in-page DOM actions without browser-native dialogs.

#### Scenario: Displaying recent Bluetooth wakes
- **WHEN** the Bluetooth tab is shown with entries in `wakeHistory`
- **THEN** the **Recent Bluetooth wakes** card lists up to 5 unique entries newest-first, each displaying its identified label, transport tag (`Classic` or `BLE`), MAC address, and either a **Block** button or a **Blocked** indicator if already on the blocklist

#### Scenario: Empty recent wakes state
- **WHEN** the Bluetooth tab is shown with no entries in `wakeHistory`
- **THEN** the **Recent Bluetooth wakes** card displays an informative empty-state message

#### Scenario: Blocking directly from a recent wake row
- **WHEN** the user clicks **Block** on a recent wake row
- **THEN** the interface sends an authenticated POST request to `/api/bt/blocklist/add` with that entry's metadata, then refreshes status so the recent wakes list, blocklist, bound controllers list, header subtitle (clearing stale `Configured: <mac>` on BLE-only targets), and non-blocking warnings (including `"No controller selected"` on BLE-only targets when unbound) all update inline without using browser-native dialogs

#### Scenario: Managing blocked devices manually and unblocking
- **WHEN** the user views the **Blocked devices** card
- **THEN** the interface lists each blocked entry with its label and MAC plus an **Unblock** button (calling `/api/bt/blocklist/remove`), and provides a manual MAC input with a **Block** button and inline confirmation or error feedback without using `window.alert`, `window.confirm`, or `window.prompt`
