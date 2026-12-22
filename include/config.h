#pragma once

#include <Arduino.h>
#include <vector>

// Bound wireless gamepad structure.
//   mac  - controller BD_ADDR/MAC in lower-case colon form ("aa:bb:..").
//   name - human-readable friendly name (e.g. "DualSense - Living Room").
struct BoundController {
  String mac;
  String name;
};

const size_t MAX_CONTROLLERS = 8;
const size_t MAX_WAKE_HISTORY = 5;
const size_t MAX_BLOCKLIST = 16;
const size_t MAX_DEVICE_NAME_LEN = 32;
const size_t MAX_PERSISTENT_SESSIONS = 5;

// Recent Bluetooth wake source entry (last 5 unique MACs, newest first).
struct WakeHistoryEntry {
  String mac;
  String name;
  String transport;  // "classic" or "ble"
  uint32_t cod;
};

// Blocked Bluetooth device entry (never wakes the board).
struct BlockedDevice {
  String mac;
  String name;
  String transport;  // "classic", "ble", or ""
  uint32_t cod;
};

// Persistent configuration, stored in NVS via the Preferences library.
//   controllers - array of bound controllers (Classic BT, up to 8).
//   wakeAddr    - primary bound controller BD_ADDR/MAC (mirrored from
//   controllers[0]). hostAddr    - BC250 Bluetooth adapter BD_ADDR (Classic BT
//   only). passHash    - SHA-256 hex of the portal password ("" => not set
//   yet). forceSetup  - request that the next boot enters the WiFi setup
//   portal.
//   wolEnabled  - enable Wake-on-LAN listener over Wi-Fi station mode.
//   standbyPortal - optional: expose the web portal over Wi-Fi STA while
//                   in STATE_OFF (default: disabled; NVS key: "standbyPortal").
//   wifiSsid    - Wi-Fi network SSID to connect to in normal mode.
//   wifiPassword- Wi-Fi network password (empty for open networks).
//   bc250Mac    - BC250 Ethernet MAC address for WOL magic packet filtering.
//   hostname    - device mDNS and DHCP hostname (default: "bc-awake").
//   gracefulShutdown - optional: mirror the power button to the motherboard
//                      PWR_BTN# line while ON and allow portal-triggered
//                      shutdown pulses (default: disabled; NVS key:
//                      "graceful").
//   wakeAnyController - optional (Classic BT): wake from any paired controller
//                      CoD or directed BLE ADV_DIRECT_IND targeting hostAddr
//                      (default: disabled; NVS key: "wakeAny").
//   wakeHistory - last 5 unique Bluetooth MACs that powered the board on
//                 (newest first; NVS key: "wakeHist").
//   blocklist   - Bluetooth MACs blocked from waking the board (up to 16;
//                 NVS key: "blocklist").
//   sessionHashes - SHA-256 hex digests of remembered portal cookies (up to 5;
//                   NVS key: "sessions").
struct Config {
  std::vector<BoundController> controllers;
  String wakeAddr;
  String hostAddr;
  String passHash;
  bool forceSetup;
  bool wolEnabled;
  bool standbyPortal;
  String wifiSsid;
  String wifiPassword;
  String bc250Mac;
  String hostname;
  bool gracefulShutdown;
  bool provisioned;
  bool wakeAnyController;
  std::vector<WakeHistoryEntry> wakeHistory;
  std::vector<BlockedDevice> blocklist;
  std::vector<String> sessionHashes;
};

extern Config config;

Config getConfigSnapshot();
bool isGracefulShutdownEnabled();
bool isWolEnabled();
bool isStandbyPortalEnabled();
void loadConfig();

void setControllers(const std::vector<BoundController> &controllers);
bool addController(const String &mac, const String &name);
bool removeController(const String &mac);
bool renameController(const String &mac, const String &name);

bool isGenericControllerName(const String &name);
void recordWakeHistory(const String &mac, const String &name,
                       const String &transport, uint32_t cod);
bool isMacBlocked(const String &mac);
bool addBlockedDevice(const String &mac, const String &name,
                      const String &transport, uint32_t cod);
bool removeBlockedDevice(const String &mac);

void setWakeAddr(const String &addr, const String &name = "");
void setHostAddr(const String &addr);
void setPassHash(const String &hash);
bool hasPersistentSession(const String &hash);
bool addPersistentSession(const String &newHash,
                          const String &replaceHash = "");
bool removePersistentSession(const String &hash, bool *removed = nullptr);
bool clearPersistentSessions(const String &keepHash = "",
                             size_t *removedCount = nullptr);
bool updatePassHashAndSession(const String &passHash,
                              const String &keepOnlyNewSessionHash = "");
void setForceSetup(bool force);
void setProvisioned(bool provisioned);
void setWolEnabled(bool enable);
void setStandbyPortal(bool enable);
void setGracefulShutdown(bool enable);
void setWakeAnyController(bool enable);
void setWifiConfig(const String &ssid, const String &password,
                   const String &bc250Mac, const String &hostname = "");
bool isValidHostname(const String &name);
void setHostname(const String &hostname);

// Fully provisioned: a password and controller(s) are set (plus host adapter if
// Classic BT).
bool isConfigured();

// Reset all configuration in NVS and in-memory back to defaults, setting
// forceSetup to true.
void resetConfig();
