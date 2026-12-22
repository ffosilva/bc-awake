#include "wake.h"
#include "bt_classic.h"
#include "config.h"
#include "portal.h"

const char *wakeModeName() {
  return "classic";
}

bool wakeNeedsHostAddr() {
  return true;
}

bool wakeBegin() {
  Config cfg = getConfigSnapshot();
  if (!cfg.wakeAnyController && cfg.controllers.empty() && cfg.wakeAddr.isEmpty()) {
    Serial.println("[BT  ] controller/host not configured; BT wake disabled "
                   "(hold button 8s while OFF to configure)");
    return false;
  }
  if (cfg.hostAddr.isEmpty()) {
    Serial.println("[BT  ] host not configured; BT wake disabled");
    return false;
  }
  if (!btBegin(cfg.hostAddr)) {
    Serial.println("[BT  ] init failed; BT wake disabled");
    return false;
  }
  wakeUpdateControllers();
  Serial.printf("[BT  ] waiting for %d bound controller(s)%s (as host %s)\n",
                (int)cfg.controllers.size(),
                cfg.wakeAnyController ? " + any paired controller" : "",
                cfg.hostAddr.c_str());
  return true;
}

void wakeUpdateControllers() {
  Config cfg = getConfigSnapshot();
  std::vector<String> addrs;
  for (const auto &c : cfg.controllers) {
    addrs.push_back(c.mac);
  }
  if (addrs.empty() && !cfg.wakeAddr.isEmpty()) {
    addrs.push_back(cfg.wakeAddr);
  }
  btSetWakeAddrs(addrs);
  std::vector<String> blocked;
  for (const auto &b : cfg.blocklist) {
    blocked.push_back(b.mac);
  }
  btSetBlocklist(blocked);
  btSetWakeAny(cfg.wakeAnyController);
  Serial.printf("[BT  ] updated wake controller(s): %d active, %d blocked, wakeAny=%s\n",
                (int)addrs.size(), (int)blocked.size(),
                cfg.wakeAnyController ? "ON" : "OFF");
}

void wakeLoop() {
  btLoop();
}

void wakeStop() {
  btEnd();
}

void wakeSetConnectable(bool on) {
  btSetConnectable(on);
}

bool wakeSeen(unsigned long *lastSeenMs, WakeSource *source) {
  return btWakeSeen(lastSeenMs, source);
}

void wakeSetDiscovery(bool on) {
  if (on) {
    Config cfg = getConfigSnapshot();
    if (!cfg.hostAddr.isEmpty()) {
      if (btBegin(cfg.hostAddr)) {
        btSetConnectable(true);
        btSetDiscovery(true);
      }
    }
  } else {
    btSetDiscovery(false);
  }
}

int wakeSnapshotDevices(WakeDev *out, int max) {
  static const int MAX_BT = 48;
  BtDev snap[MAX_BT];
  int n = btSnapshotDevices(snap, max < MAX_BT ? max : MAX_BT);
  for (int i = 0; i < n; i++) {
    strncpy(out[i].addr, snap[i].addr, sizeof(out[i].addr) - 1);
    out[i].addr[sizeof(out[i].addr) - 1] = 0;
    strncpy(out[i].name, snap[i].name, sizeof(out[i].name) - 1);
    out[i].name[sizeof(out[i].name) - 1] = 0;
    out[i].rssi = snap[i].rssi;
    out[i].cod = snap[i].cod;
    out[i].paged = snap[i].paged;
  }
  return n;
}

bool wakeValidMac(const String &mac) {
  return btValidMac(mac);
}

bool wakeSetHostAddr(const String &hostMac) {
  setHostAddr(hostMac);
  if (btRestart(hostMac)) {
    wakeUpdateControllers();
    btSetConnectable(true);
    if (isPortalSetupMode()) {
      btSetDiscovery(true);
    }
    return true;
  }
  return false;
}
