#include "bt_identify.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bt_oui_table.h"

namespace {

static bool parseOui24(const char *mac, uint32_t *outOui24) {
  if (!mac) return false;
  unsigned b0 = 0, b1 = 0, b2 = 0;
  if (sscanf(mac, "%2x:%2x:%2x", &b0, &b1, &b2) != 3) {
    return false;
  }
  *outOui24 = ((uint32_t)b0 << 16) | ((uint32_t)b1 << 8) | (uint32_t)b2;
  return true;
}

static const BtOuiVendor *findVendor(const char *mac) {
  uint32_t target = 0;
  if (!parseOui24(mac, &target)) return nullptr;

  size_t lo = 0;
  size_t hi = kBtOuiTableLen;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    uint32_t entry = kBtOuiTable[mid];
    uint32_t oui = entry >> 8;
    if (oui < target) {
      lo = mid + 1;
    } else if (oui > target) {
      hi = mid;
    } else {
      uint8_t vidx = (uint8_t)(entry & 0xFF);
      return &kBtOuiVendors[vidx];
    }
  }
  return nullptr;
}

static bool isControllerCod(uint32_t cod) {
  if (cod == 0) return false;
  uint8_t major = (cod >> 8) & 0x1F;
  uint8_t minor = (cod >> 2) & 0x3F;
  if (major != 0x05) return false;
  uint8_t sub = minor & 0x0F;
  return (sub == 0x01) || (sub == 0x02) || (minor == 0x00);
}

}  // namespace

const char *btLookupManufacturer(const char *mac) {
  if (btIsLocallyAdministeredMac(mac)) {
    return nullptr;
  }
  const BtOuiVendor *vendor = findVendor(mac);
  return vendor ? vendor->name : nullptr;
}

const char *btCodCategory(uint32_t cod) {
  if (cod == 0) return "";
  uint8_t major = (cod >> 8) & 0x1F;
  uint8_t minor = (cod >> 2) & 0x3F;
  switch (major) {
    case 0x01:
      return "Computer";
    case 0x02:
      return "Phone";
    case 0x04:
      return "Audio";
    case 0x05: {
      uint8_t sub = minor & 0x0F;
      if (sub == 0x02) return "Gamepad";
      if (sub == 0x01) return "Joystick";
      uint8_t km = minor & 0x30;
      if (km == 0x30) return "Keyboard/Mouse";
      if (km == 0x10) return "Keyboard";
      if (km == 0x20) return "Mouse";
      return "Peripheral";
    }
    case 0x07:
      return "Wearable";
    default:
      return "";
  }
}

bool btIsLocallyAdministeredMac(const char *mac) {
  if (!mac || strlen(mac) < 2) return false;
  unsigned b0 = 0;
  if (sscanf(mac, "%2x", &b0) != 1) return false;
  return (b0 & 0x02) != 0;
}

String btIdentifyDevice(const char *mac, uint32_t cod, const char *advName,
                        bool isBle, bool isRandomAddr) {
  if (advName && advName[0]) {
    String trimmed(advName);
    trimmed.trim();
    if (!trimmed.isEmpty()) {
      return trimmed;
    }
  }

  bool randomMac = isRandomAddr || btIsLocallyAdministeredMac(mac);
  const BtOuiVendor *vendor = randomMac ? nullptr : findVendor(mac);

  if (randomMac && isBle) {
    return "Random BLE Device";
  }

  if (vendor && vendor->controllerLabel &&
      (isControllerCod(cod) || (cod == 0 && vendor->gamingOnly))) {
    return String(vendor->controllerLabel);
  }

  const char *category = btCodCategory(cod);

  if (vendor && category[0]) {
    return String(vendor->name) + " \xC2\xB7 " + category;
  }
  if (vendor) {
    return String(vendor->name);
  }
  if (category[0]) {
    return String(category);
  }
  return isBle ? "BLE Device" : "Bluetooth Device";
}
