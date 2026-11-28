# Tasks

## 1. Lazy BLE Scan Re-Arm Implementation (`src/bt_classic.cpp`)

- [x] 1.1 Add lazy BLE scan re-arm state (`BLE_DIRECT_REARM_MS = 1000`, `bleRearmPending`, `bleRearmAt`, and `bleSilentScanAcks`) in `src/bt_classic.cpp` and verify all new state variables are reset cleanly in `btBegin()` and `btEnd()`.
- [x] 1.2 Schedule the lazy re-arm inside `handleBleAdv()` under `stMux` when `isDirected` is true (setting `bleRearmAt = millis() + BLE_DIRECT_REARM_MS` only if `!bleRearmPending`), and verify by code inspection that sustained `ADV_DIRECT_IND` bursts do not push out an already-pending timer.
- [x] 1.3 Request an immediate re-arm in `btListenerStart()` under `stMux` when `btUp && connectable` (`bleRearmPending = true; bleRearmAt = millis();`), and clear `bleRearmPending = false` in `btSetConnectable(false)` so non-connectable transitions cancel any pending re-arm.
- [x] 1.4 Execute the re-arm cycle in `btLoop()` when `btUp && connectable && bleRearmPending && (int32_t)(now - bleRearmAt) >= 0` by clearing `bleRearmPending`, incrementing `bleSilentScanAcks += 2`, and enqueueing `OP_LE_SET_SCAN_ENABLE` (`0x00, 0x00`) followed by `OP_LE_SET_SCAN_ENABLE` (`0x01, 0x00`); verify `EVT_CMD_COMPLETE` for `OP_LE_SET_SCAN_ENABLE` decrements `bleSilentScanAcks` silently when `> 0` and still logs explicit `btSetConnectable()` completions when `0`.

## 2. Build & Hardware Verification

- [x] 2.1 Build all four PlatformIO targets (`pio run -e esp32cam -e esp32cam-carrier -e esp32dev -e esp32-c3-devkitm-1`) and verify all 4 builds succeed with zero errors or new warnings.
- [x] 2.2 Flash `esp32cam` and verify on serial monitor (`115200` baud) + setup portal that pressing **Start** on the 8BitDo N64 Switch controller logs `BLE ADV_DIRECT_IND from e4:17:d8:12:a7:8e` repeatedly across controller power cycles, portal pairing listener retries, runtime addition, and after the 15 s wake cooldown without rebooting the ESP32.
