#pragma once

#include <Arduino.h>

// Shared offline Bluetooth device identification helpers compiled on all
// targets (Classic+BLE and BLE-only).

// Look up a manufacturer name from the IEEE MA-L OUI table generated in
// include/bt_oui_table.h. Returns nullptr if unknown or if the MAC has its
// locally administered bit set (random/private addresses are not IEEE OUIs).
const char *btLookupManufacturer(const char *mac);

// Decode a Classic BR/EDR 24-bit Class of Device (CoD) into a short category
// label (e.g. "Gamepad", "Audio", "Phone", "Keyboard"). Returns "" if unknown.
const char *btCodCategory(uint32_t cod);

// Returns true when bit 1 (0x02) of the first MAC octet is set, indicating a
// locally administered address (fallback when HCI Address_Type is unavailable).
bool btIsLocallyAdministeredMac(const char *mac);

// Resolve a human-readable device label offline using:
//   1. advName (if non-empty after trim)
//   2. If isRandomAddr or locally administered MAC: skip vendor lookup;
//      return "Random BLE Device" for BLE, or continue to CoD category
//   3. Vendor controllerLabel if CoD is a controller/uncategorized Peripheral,
//      or if cod == 0 and vendor is gaming-only (e.g. PlayStation/Nintendo/Valve/8BitDo)
//   4. "<Vendor> · <CoD category>" (when both vendor and CoD category are known)
//   5. "<Vendor>" (BLE labels stay vendor-only because the UI shows a BLE tag)
//   6. "<CoD category>"
//   7. "BLE Device" / "Bluetooth Device"
String btIdentifyDevice(const char *mac, uint32_t cod, const char *advName,
                        bool isBle, bool isRandomAddr = false);
