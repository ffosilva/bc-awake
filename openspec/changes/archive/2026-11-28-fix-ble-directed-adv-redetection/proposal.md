# Proposal

## Why

On ESP32 / ESP32-CAM targets running Dual-Mode Bluetooth (`ESP_BT_MODE_BTDM`), Espressif's BTDM controller (`libbtdm_app.a`, `r_llm_le_adv_report_ind`) unconditionally caches `ADV_DIRECT_IND` (`rx_pdu_type == 1`) packet hashes in `llm_le_env.adv_list` before checking `Filter_Duplicates == 0x00`, and never clears that list while BLE scanning remains enabled. As a result, BLE controllers that reconnect via `ADV_DIRECT_IND` (such as the 8BitDo N64 Switch controller) are reported only once per ESP32 boot—breaking setup portal retries, post-shutdown 15 s wake cooldown recovery, and runtime binding without rebooting the board.

## What Changes

- Add a lazy HCI `LE_Set_Scan_Enable` (`0x00` -> `0x01`) scan re-arm mechanism in `src/bt_classic.cpp` triggered ~1000 ms after an `ADV_DIRECT_IND` is received so the BTDM controller clears `llm_le_env.adv_list` and continues reporting subsequent directed advertisements from the same controller.
- Trigger an immediate BLE scan re-arm when interactive pairing listener mode starts (`btListenerStart()`) while the Bluetooth controller is up and connectable, so previously seen controllers are immediately re-detectable on retry.
- Clear pending re-arm state on `btSetConnectable(false)`, `btEnd()`, and `btBegin()` so a stale timer can never re-enable BLE scanning while non-connectable or stopped.
- Suppress `[BT  ] Active BLE passive scan: ON/OFF` logs for internal re-arm cycles while preserving logging on explicit `btSetConnectable()` transitions.

## Capabilities

### New Capabilities

_(None)_

### Modified Capabilities

- `controller-wake`: Require continuous re-arming of BLE directed-advertisement detection so repeated `ADV_DIRECT_IND` sightings from the same controller continue to be reported across post-cooldown wakes, pairing listener retries, and runtime controller additions without rebooting the ESP32.

## Impact

- **Code**: `src/bt_classic.cpp` (ESP32 Dual-Mode VHCI layer used by `esp32dev`, `esp32cam`, and `esp32cam-carrier` targets).
- **Unaffected**: No changes to NVS storage, REST API, portal web UI, or the `esp32-c3-devkitm-1` (`NimBLE`) target.
