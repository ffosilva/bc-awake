#include "wake.h"
#include "config.h"
#include <NimBLEDevice.h>

const char *wakeModeName() {
  return "ble";
}

bool wakeNeedsHostAddr() {
  return false;
}

// Normal mode wake scan tracking
static volatile bool          bleSeenEver = false;
static volatile unsigned long bleLastSeen = 0;
static WakeSource             bleWakeSource = {{0}, {0}, 0, true, false};
static bool                   bleInitialized = false;

static const int MAX_BLE_WAKE_ADDRS = 8;
static char      bleWakeAddrs[MAX_BLE_WAKE_ADDRS][18];
static int       bleWakeAddrCount = 0;
static const int MAX_BLE_BLOCKED_ADDRS = 16;
static char      bleBlockedAddrs[MAX_BLE_BLOCKED_ADDRS][18];
static int       bleBlockedAddrCount = 0;
static portMUX_TYPE bleWakeMux = portMUX_INITIALIZER_UNLOCKED;

static void ensureBleInit() {
  if (!bleInitialized) {
    NimBLEDevice::init("");
    bleInitialized = true;
  }
}

// --- Portal: BLE device discovery ---
struct ScannedBleDev {
  char addr[18];
  char name[33];
  int  rssi;
  bool used;
};

static const int       MAX_DEVS = 48;
static ScannedBleDev   devs[MAX_DEVS];
static portMUX_TYPE    devsMux = portMUX_INITIALIZER_UNLOCKED;

static void recordBleDevice(const char *addr, const char *name, int rssi) {
  portENTER_CRITICAL(&devsMux);
  int idx = -1, free = -1;
  for (int i = 0; i < MAX_DEVS; i++) {
    if (devs[i].used) {
      if (strcasecmp(devs[i].addr, addr) == 0) { idx = i; break; }
    } else if (free < 0) {
      free = i;
    }
  }
  if (idx < 0 && free >= 0) {
    idx = free;
    devs[idx].used = true;
    strncpy(devs[idx].addr, addr, sizeof(devs[idx].addr) - 1);
    devs[idx].addr[sizeof(devs[idx].addr) - 1] = 0;
    devs[idx].name[0] = 0;
  }
  if (idx >= 0) {
    devs[idx].rssi = rssi;
    if (name && name[0]) {
      strncpy(devs[idx].name, name, sizeof(devs[idx].name) - 1);
      devs[idx].name[sizeof(devs[idx].name) - 1] = 0;
    }
  }
  portEXIT_CRITICAL(&devsMux);
}

class WakeScanCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *dev) override {
    std::string addrStr = dev->getAddress().toString();
    const char *devAddr = addrStr.c_str();
    std::string nameStr = dev->getName();
    recordBleDevice(devAddr, nameStr.c_str(), dev->getRSSI());

    portENTER_CRITICAL(&bleWakeMux);
    for (int i = 0; i < bleBlockedAddrCount; i++) {
      if (strcasecmp(devAddr, bleBlockedAddrs[i]) == 0) {
        portEXIT_CRITICAL(&bleWakeMux);
        return;
      }
    }
    for (int i = 0; i < bleWakeAddrCount; i++) {
      if (strcasecmp(devAddr, bleWakeAddrs[i]) == 0) {
        bleLastSeen = millis();
        bleSeenEver = true;
        size_t j = 0;
        for (; j < sizeof(bleWakeSource.mac) - 1 && devAddr[j]; j++) {
          bleWakeSource.mac[j] = (char)tolower((unsigned char)devAddr[j]);
        }
        bleWakeSource.mac[j] = 0;
        if (!nameStr.empty()) {
          strncpy(bleWakeSource.advName, nameStr.c_str(),
                  sizeof(bleWakeSource.advName) - 1);
          bleWakeSource.advName[sizeof(bleWakeSource.advName) - 1] = 0;
        } else {
          bleWakeSource.advName[0] = 0;
        }
        bleWakeSource.cod = 0;
        bleWakeSource.isBle = true;
        bleWakeSource.isRandomAddr = (dev->getAddress().getType() & 0x01) != 0;
        break;
      }
    }
    portEXIT_CRITICAL(&bleWakeMux);
  }
};

static WakeScanCallbacks wakeScanCallbacks;

void wakeUpdateControllers() {
  Config cfg = getConfigSnapshot();
  portENTER_CRITICAL(&bleWakeMux);
  bleWakeAddrCount = 0;
  for (const auto &c : cfg.controllers) {
    if (bleWakeAddrCount >= MAX_BLE_WAKE_ADDRS) break;
    if (wakeValidMac(c.mac)) {
      strncpy(bleWakeAddrs[bleWakeAddrCount], c.mac.c_str(), sizeof(bleWakeAddrs[0]) - 1);
      bleWakeAddrs[bleWakeAddrCount][sizeof(bleWakeAddrs[0]) - 1] = 0;
      bleWakeAddrCount++;
    }
  }
  if (bleWakeAddrCount == 0 && !cfg.wakeAddr.isEmpty() && wakeValidMac(cfg.wakeAddr)) {
    strncpy(bleWakeAddrs[0], cfg.wakeAddr.c_str(), sizeof(bleWakeAddrs[0]) - 1);
    bleWakeAddrs[0][sizeof(bleWakeAddrs[0]) - 1] = 0;
    bleWakeAddrCount = 1;
  }
  bleBlockedAddrCount = 0;
  for (const auto &b : cfg.blocklist) {
    if (bleBlockedAddrCount >= MAX_BLE_BLOCKED_ADDRS) break;
    if (wakeValidMac(b.mac)) {
      strncpy(bleBlockedAddrs[bleBlockedAddrCount], b.mac.c_str(),
              sizeof(bleBlockedAddrs[0]) - 1);
      bleBlockedAddrs[bleBlockedAddrCount][sizeof(bleBlockedAddrs[0]) - 1] = 0;
      bleBlockedAddrCount++;
    }
  }
  portEXIT_CRITICAL(&bleWakeMux);
  Serial.printf("[BLE ] updated wake controller(s): %d active, %d blocked\n",
                bleWakeAddrCount, bleBlockedAddrCount);
}

bool wakeBegin() {
  Config cfg = getConfigSnapshot();
  if (cfg.controllers.empty() && cfg.wakeAddr.isEmpty()) {
    Serial.println("[BLE ] no controller bound; BLE wake disabled "
                   "(hold button 8s while OFF to configure)");
    return false;
  }
  ensureBleInit();
  wakeUpdateControllers();
  portENTER_CRITICAL(&devsMux);
  memset(devs, 0, sizeof(devs));
  portEXIT_CRITICAL(&devsMux);
  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&wakeScanCallbacks, true);  // true = report duplicates
  scan->setActiveScan(false);  // passive: we only need the address, saves power
  scan->setInterval(160);      // ms
  scan->setWindow(80);         // ms (<= interval; ~50% duty)
  scan->start(0, false);       // 0 = scan continuously
  Serial.printf("[BLE ] scanning for %d controller(s)\n", bleWakeAddrCount);
  return true;
}

void wakeLoop() {
  // NimBLE scan runs on its own background task
}

void wakeStop() {
  if (bleInitialized) {
    NimBLEScan *scan = NimBLEDevice::getScan();
    if (scan && scan->isScanning()) {
      scan->stop();
    }
    NimBLEDevice::deinit(true);
    bleInitialized = false;
    portENTER_CRITICAL(&bleWakeMux);
    bleSeenEver = false;
    bleLastSeen = 0;
    memset(&bleWakeSource, 0, sizeof(bleWakeSource));
    bleWakeSource.isBle = true;
    portEXIT_CRITICAL(&bleWakeMux);
    portENTER_CRITICAL(&devsMux);
    memset(devs, 0, sizeof(devs));
    portEXIT_CRITICAL(&devsMux);
    Serial.println("[BLE ] NimBLE stack deinitialized and radio stopped");
  }
}

void wakeSetConnectable(bool on) {
  if (!bleInitialized) return;
  NimBLEScan *scan = NimBLEDevice::getScan();
  if (!scan) return;
  if (on) {
    if (!scan->isScanning()) {
      scan->start(0, false);
    }
  } else {
    if (scan->isScanning()) {
      scan->stop();
    }
  }
}

bool wakeSeen(unsigned long *lastSeenMs, WakeSource *source) {
  bool seen;
  portENTER_CRITICAL(&bleWakeMux);
  seen = bleSeenEver;
  if (lastSeenMs) *lastSeenMs = bleLastSeen;
  if (source) *source = bleWakeSource;
  portEXIT_CRITICAL(&bleWakeMux);
  return seen;
}

class SetupScanCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *d) override {
    std::string addrStr = d->getAddress().toString();
    std::string name = d->getName();
    recordBleDevice(addrStr.c_str(), name.c_str(), d->getRSSI());
  }
};

static SetupScanCallbacks setupScanCallbacks;

void wakeSetDiscovery(bool on) {
  if (!on && !bleInitialized) return;
  ensureBleInit();
  NimBLEScan *scan = NimBLEDevice::getScan();
  if (on) {
    portENTER_CRITICAL(&devsMux);
    memset(devs, 0, sizeof(devs));
    portEXIT_CRITICAL(&devsMux);

    scan->setScanCallbacks(&setupScanCallbacks, true);
    scan->setActiveScan(true);
    scan->setInterval(500);  // ms
    scan->setWindow(45);     // ms (~9% duty, leaves radio free for SoftAP WiFi)
    scan->start(0, false);
  } else {
    if (scan->isScanning()) {
      scan->stop();
    }
  }
}

int wakeSnapshotDevices(WakeDev *out, int max) {
  ScannedBleDev snap[MAX_DEVS];
  portENTER_CRITICAL(&devsMux);
  memcpy(snap, devs, sizeof(devs));
  portEXIT_CRITICAL(&devsMux);

  int count = 0;
  for (int i = 0; i < MAX_DEVS && count < max; i++) {
    if (!snap[i].used) continue;
    strncpy(out[count].addr, snap[i].addr, sizeof(out[count].addr) - 1);
    out[count].addr[sizeof(out[count].addr) - 1] = 0;
    strncpy(out[count].name, snap[i].name, sizeof(out[count].name) - 1);
    out[count].name[sizeof(out[count].name) - 1] = 0;
    out[count].rssi = snap[i].rssi;
    out[count].cod = 0;
    out[count].paged = false;
    count++;
  }
  return count;
}

bool wakeValidMac(const String &mac) {
  if (mac.length() != 17) return false;
  for (int i = 0; i < 17; i++) {
    if (i % 3 == 2) {
      if (mac[i] != ':') return false;
    } else {
      if (!isxdigit(mac[i])) return false;
    }
  }
  return true;
}

bool wakeSetHostAddr(const String &hostMac) {
  (void)hostMac;
  return true;
}
