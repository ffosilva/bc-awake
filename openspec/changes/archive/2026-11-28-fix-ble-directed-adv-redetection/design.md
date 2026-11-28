# Design

## Context

See [proposal.md](proposal.md) for motivation. Inspection of Espressif's prebuilt ESP32 BTDM controller binary (`libbtdm_app.a`) shows why `ADV_DIRECT_IND` packets are only delivered once per boot even when `OP_LE_SET_SCAN_ENABLE` (`0x200C`) sets `Filter_Duplicates = 0x00`:

1. In `r_llm_le_adv_report_ind`, the controller branches on `rx_pdu_type == 1` (`ADV_DIRECT_IND`) **before** inspecting `scanning_params->filter_duplicate`. It computes a hash from `(AdvA, pdu_type=1, tx_add)` and checks/inserts into `llm_le_env.adv_list`. Once inserted, every subsequent `ADV_DIRECT_IND` from that controller is silently dropped at the Link Layer.
2. `dup_list_refresh_period` in `esp_bt_controller_config_t` does not clear `llm_le_env.adv_list` for `ADV_DIRECT_IND`, because the refresh timer check is only evaluated on the non-directed `filter_duplicate == 1` path.
3. Disabling BLE scanning via HCI `OP_LE_SET_SCAN_ENABLE` (`0x00`) executes `r_llm_set_scan_en(0)`, which explicitly clears `llm_le_env.adv_list` inside the BT controller task.

## Goals / Non-Goals

**Goals:**
- Ensure BLE controllers using `ADV_DIRECT_IND` (e.g., 8BitDo N64 Switch controller) are continuously re-detectable across repeated button presses, pairing listener retries, runtime controller additions, and post-shutdown cooldown windows without rebooting the ESP32.
- Keep all Bluetooth controller state transitions strictly serialized over the VHCI HCI command queue.
- Avoid idle HCI churn or serial log flooding during high-duty `ADV_DIRECT_IND` bursts.

**Non-Goals:**
- Modifying the `esp32-c3-devkitm-1` (`NimBLE`) wake driver (`src/wake_ble.cpp`).
- Changing the 15 s wake cooldown duration (`WAKE_WAKE_COOLDOWN_MS`) or the 4 s presence window (`WAKE_PRESENCE_TIMEOUT_MS`).

## Decisions

### 1. Lazy HCI `LE_Set_Scan_Enable` (`0x00` -> `0x01`) Re-Arm ~1000 ms After `ADV_DIRECT_IND`
- **Decision**: When `handleBleAdv()` observes an `ADV_DIRECT_IND` (`isDirected == true`), arm a lazy one-shot timer (`BLE_DIRECT_REARM_MS = 1000` ms) if one is not already pending. When `btLoop()` sees `btUp && connectable && bleRearmPending` and the timer has elapsed, it enqueues `OP_LE_SET_SCAN_ENABLE` (`0x00, 0x00`) immediately followed by `OP_LE_SET_SCAN_ENABLE` (`0x01, 0x00`).
- **Rationale**:
  - `r_llm_set_scan_en(0)` clears `llm_le_env.adv_list` on the BT controller task itself via standard HCI sequencing—no cross-core access to controller internals.
  - Because `llm_le_env.adv_list` suppresses duplicates during the 1000 ms window, high-duty `ADV_DIRECT_IND` bursts (~266 pkt/s) naturally throttle down to ~1 report/s per active controller without flooding VHCI or the event loop.
  - Zero HCI commands are queued when no `ADV_DIRECT_IND` traffic has occurred.
  - Not resetting `bleRearmAt` when `bleRearmPending` is already `true` ensures a sustained burst from multiple devices still re-arms after 1000 ms rather than pushing the timer out indefinitely.
- **Alternatives considered**:
  - *Calling `esp_ble_scan_duplicate_list_flush()` directly*: Invokes `btdm_controller_scan_duplicate_list_clear()` directly from `loop()` (Core 1) while the BT controller task runs on Core 0, bypassing HCI serialization. Rejected to avoid cross-core mutation of `llm_le_env.adv_list`.
  - *Periodic unconditional `LE_Set_Scan_Enable` cycling*: Generates continuous unnecessary HCI traffic even when no BLE directed ads are present. Rejected in favor of lazy event-driven re-arm.

### 2. Immediate Re-Arm Request on `btListenerStart()`
- **Decision**: In `btListenerStart()`, if `btUp && connectable`, immediately request a re-arm (`bleRearmPending = true; bleRearmAt = millis();`) under `stMux`.
- **Rationale**: If a controller was already seen earlier (for example, before opening the pairing modal or on a "Try again" retry), its `ADV_DIRECT_IND` hash may already sit in `llm_le_env.adv_list` from up to ~1000 ms ago or from before a previous scan stop. Requesting an immediate re-arm guarantees a fresh slate as soon as the listener starts.

### 3. Clear Pending Re-Arm on Non-Connectable / Lifecycle Transitions
- **Decision**: Clear `bleRearmPending = false` in `btBegin()`, `btEnd()`, and `btSetConnectable(false)` (under `stMux`). Also guard `btLoop()` re-arm execution with `if (btUp && connectable && ...)`.
- **Rationale**: Prevents a previously scheduled re-arm timer from enqueuing `OP_LE_SET_SCAN_ENABLE(0x01)` after `btSetConnectable(false)` or `btEnd()` has been requested.

### 4. Silent Internal Scan Refresh Accounting
- **Decision**: Track internal re-arm command pairs with a counter (`bleSilentScanAcks += 2` when `btLoop()` enqueues the `0x00` + `0x01` pair, reset to `0` on `btBegin()` / `btEnd()`). In `onHostRecv()` -> `EVT_CMD_COMPLETE` for `OP_LE_SET_SCAN_ENABLE`, decrement `bleSilentScanAcks` without logging when `> 0`, and log `[BT  ] Active BLE passive scan: %s` only when `bleSilentScanAcks == 0`.
- **Rationale**: Keeps explicit `btSetConnectable()` state transitions observable in serial logs while preventing noisy `OFF` / `ON` log pairs every second during active `ADV_DIRECT_IND` bursts. Calling `btSetConnectable(false)` clears `bleRearmPending` without touching `bleSilentScanAcks`, so any in-flight refresh acks still drain cleanly before the explicit `OFF` completion logs.

### 5. Cross-Task Synchronization via `stMux`
- **Decision**: Guard reads/writes of `bleRearmPending` and `bleRearmAt` between the BT controller task (`onHostRecv()` -> `handleBleAdv()`) and the Arduino loop task (`btLoop()`, `btListenerStart()`, `btSetConnectable()`, `btBegin()`, `btEnd()`) with `stMux`.
- **Rationale**: Matches the existing synchronization pattern used for `wakeAddrs`, `wakeLastSeen`, and `listenerResult` in `src/bt_classic.cpp`.

## Risks / Trade-offs

- **[Brief BLE scan pause during `0x00` -> `0x01` toggle]** -> `pumpQueue()` dispatches one HCI command per `btLoop()` / `Command Complete` cycle, so BLE passive scanning pauses for a few milliseconds during the `0x00` -> `0x01` round-trip. Because the toggle only fires ~1000 ms after a directed advertisement was already received (and controllers transmit `ADV_DIRECT_IND` continuously for >1 s or repeatedly on wake), the brief gap is acceptable and unnoticeable in practice.
- **[Command queue capacity during bursts]** -> The lazy 1000 ms gate ensures at most 2 commands (`0x00`, `0x01`) are queued per second, well within `QLEN = 32`.
