#include "config.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <mutex>

Config config{{},    "", "", "", false,
              false, false, "", "", "", "bc-awake", false, false, false, {}, {}, {}};

static Preferences prefs;
static const char *NS = "bc250";
static std::recursive_mutex g_cfgMutex;

Config getConfigSnapshot() {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  return config;
}

bool isGracefulShutdownEnabled() {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  return config.gracefulShutdown;
}

bool isWolEnabled() {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  return config.wolEnabled;
}

bool isStandbyPortalEnabled() {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  return config.standbyPortal;
}

static String sanitizeName(String s) {
  s.trim();
  for (unsigned int i = 0; i < s.length(); i++) {
    if ((unsigned char)s[i] < 0x20) {
      s.setCharAt(i, ' ');
    }
  }
  s.trim();
  if (s.length() > MAX_DEVICE_NAME_LEN) {
    size_t len = MAX_DEVICE_NAME_LEN;
    while (len > 0 && ((uint8_t)s[len] & 0xC0) == 0x80) {
      len--;
    }
    s.remove(len);
  }
  return s;
}

static String normalizeTransport(String tr) {
  tr.trim();
  tr.toLowerCase();
  if (tr == "classic" || tr == "ble") {
    return tr;
  }
  return "";
}

bool isGenericControllerName(const String &name) {
  String s = name;
  s.trim();
  if (s.isEmpty()) return true;
  if (s.equalsIgnoreCase("Wireless Controller") ||
      s.equalsIgnoreCase("Controller")) {
    return true;
  }
  if (s.length() > 11 && s.substring(0, 11).equalsIgnoreCase("Controller ")) {
    for (unsigned int i = 11; i < s.length(); i++) {
      if (!isDigit((unsigned char)s[i])) return false;
    }
    return true;
  }
  return false;
}

static String serializeControllersJson() {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (const auto &c : config.controllers) {
    JsonObject obj = arr.add<JsonObject>();
    obj["mac"] = c.mac;
    obj["name"] = c.name;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

static String serializeWakeHistoryJson() {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (const auto &e : config.wakeHistory) {
    JsonObject obj = arr.add<JsonObject>();
    obj["mac"] = e.mac;
    obj["name"] = e.name;
    obj["tr"] = e.transport;
    obj["cod"] = e.cod;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

static String serializeBlocklistJson() {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (const auto &b : config.blocklist) {
    JsonObject obj = arr.add<JsonObject>();
    obj["mac"] = b.mac;
    obj["name"] = b.name;
    obj["tr"] = b.transport;
    obj["cod"] = b.cod;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

static bool isValidSha256Hex(const String &h) {
  if (h.length() != 64) return false;
  for (unsigned int i = 0; i < 64; i++) {
    char c = h[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
      return false;
    }
  }
  return true;
}

static bool constantTimeEquals64(const String &a, const String &b) {
  if (a.length() != 64 || b.length() != 64) return false;
  uint8_t diff = 0;
  for (unsigned int i = 0; i < 64; i++) {
    diff |= (uint8_t)a[i] ^ (uint8_t)b[i];
  }
  return diff == 0;
}

static String serializeSessionsJson() {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (const auto &h : config.sessionHashes) {
    arr.add(h);
  }
  String out;
  serializeJson(doc, out);
  return out;
}

static bool writeSessionsInOpenPrefs() {
  if (config.sessionHashes.empty()) {
    return !prefs.isKey("sessions") || prefs.remove("sessions");
  }
  String out = serializeSessionsJson();
  return prefs.putString("sessions", out) == out.length();
}

static bool saveSessionsNvs() {
  if (!prefs.begin(NS, false)) return false;
  bool ok = writeSessionsInOpenPrefs();
  prefs.end();
  return ok;
}

static bool writeWakeAddrInOpenPrefs() {
  if (!config.controllers.empty()) {
    const String &primary = config.controllers[0].mac;
    return prefs.putString("wakeAddr", primary) == primary.length();
  }
  return !prefs.isKey("wakeAddr") || prefs.remove("wakeAddr");
}

static bool saveControllersNvs() {
  String out = serializeControllersJson();
  if (!prefs.begin(NS, false)) return false;
  bool ok = (prefs.putString("controllers", out) == out.length());
  if (ok) {
    ok = writeWakeAddrInOpenPrefs();
  }
  prefs.end();
  return ok;
}

static bool saveWakeHistoryNvs() {
  String out = serializeWakeHistoryJson();
  if (!prefs.begin(NS, false)) return false;
  bool ok = (prefs.putString("wakeHist", out) == out.length());
  prefs.end();
  return ok;
}

static bool saveBlocklistNvs() {
  String out = serializeBlocklistJson();
  if (!prefs.begin(NS, false)) return false;
  bool ok = (prefs.putString("blocklist", out) == out.length());
  prefs.end();
  return ok;
}

static bool saveControllersAndBlocklistNvs() {
  String blkOut = serializeBlocklistJson();
  String ctrlOut = serializeControllersJson();
  if (!prefs.begin(NS, false)) return false;
  bool ok = (prefs.putString("blocklist", blkOut) == blkOut.length());
  if (ok) {
    ok = (prefs.putString("controllers", ctrlOut) == ctrlOut.length());
  }
  if (ok) {
    ok = writeWakeAddrInOpenPrefs();
  }
  prefs.end();
  return ok;
}

static bool removeFromBlocklistInMemory(const String &normMac) {
  for (auto it = config.blocklist.begin(); it != config.blocklist.end(); ++it) {
    if (it->mac.equalsIgnoreCase(normMac)) {
      config.blocklist.erase(it);
      return true;
    }
  }
  return false;
}

static bool removeFromControllersInMemory(const String &normMac) {
  bool removed = false;
  for (auto it = config.controllers.begin(); it != config.controllers.end();) {
    if (it->mac.equalsIgnoreCase(normMac)) {
      it = config.controllers.erase(it);
      removed = true;
    } else {
      ++it;
    }
  }
  if (removed) {
    config.wakeAddr =
        config.controllers.empty() ? "" : config.controllers[0].mac;
  }
  return removed;
}

void loadConfig() {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);

  prefs.begin(NS, true); // read-only
  config.hostAddr = prefs.getString("hostAddr", "");
  config.passHash = prefs.getString("passHash", "");
  config.forceSetup = prefs.getBool("forceSetup", false);
  config.wolEnabled = prefs.getBool("wolEnabled", false);
  config.standbyPortal = prefs.getBool("standbyPortal", false);
  config.gracefulShutdown = prefs.getBool("graceful", false);
  config.provisioned = prefs.getBool("provisioned", false);
  config.wakeAnyController = prefs.getBool("wakeAny", false);
  config.wifiSsid = prefs.getString("wifiSsid", "");
  config.wifiPassword = prefs.getString("wifiPassword", "");
  config.bc250Mac = prefs.getString("bc250Mac", "");
  config.hostname = prefs.getString("hostname", "bc-awake");
  if (config.hostname.isEmpty()) {
    config.hostname = "bc-awake";
  }
  String controllersJson = prefs.getString("controllers", "");
  String legacyWakeAddr = prefs.getString("wakeAddr", "");
  String wakeHistJson = prefs.getString("wakeHist", "");
  String blocklistJson = prefs.getString("blocklist", "");
  String sessionsJson = prefs.getString("sessions", "");
  prefs.end();

  config.wakeHistory.clear();
  if (!wakeHistJson.isEmpty()) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, wakeHistJson);
    if (!err && doc.is<JsonArray>()) {
      for (JsonObject obj : doc.as<JsonArray>()) {
        WakeHistoryEntry e;
        e.mac = obj["mac"] | "";
        e.name = sanitizeName(String(obj["name"] | ""));
        e.transport = normalizeTransport(String(obj["tr"] | ""));
        e.cod = (obj["cod"] | 0u) & 0xFFFFFFu;
        e.mac.trim();
        e.mac.toLowerCase();
        if (!e.mac.isEmpty()) {
          config.wakeHistory.push_back(e);
          if (config.wakeHistory.size() >= MAX_WAKE_HISTORY)
            break;
        }
      }
    }
  }

  config.blocklist.clear();
  if (!blocklistJson.isEmpty()) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, blocklistJson);
    if (!err && doc.is<JsonArray>()) {
      for (JsonObject obj : doc.as<JsonArray>()) {
        BlockedDevice b;
        b.mac = obj["mac"] | "";
        b.name = sanitizeName(String(obj["name"] | ""));
        b.transport = normalizeTransport(String(obj["tr"] | ""));
        b.cod = (obj["cod"] | 0u) & 0xFFFFFFu;
        b.mac.trim();
        b.mac.toLowerCase();
        if (!b.mac.isEmpty()) {
          config.blocklist.push_back(b);
          if (config.blocklist.size() >= MAX_BLOCKLIST)
            break;
        }
      }
    }
  }

  config.sessionHashes.clear();
  if (!sessionsJson.isEmpty()) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, sessionsJson);
    if (!err && doc.is<JsonArray>()) {
      for (JsonVariant v : doc.as<JsonArray>()) {
        if (!v.is<const char *>()) continue;
        String h = v.as<String>();
        h.trim();
        h.toLowerCase();
        if (!isValidSha256Hex(h)) continue;
        bool dup = false;
        for (const auto &existing : config.sessionHashes) {
          if (constantTimeEquals64(existing, h)) {
            dup = true;
            break;
          }
        }
        if (!dup) {
          config.sessionHashes.push_back(h);
        }
      }
      while (config.sessionHashes.size() > MAX_PERSISTENT_SESSIONS) {
        config.sessionHashes.erase(config.sessionHashes.begin());
      }
    }
  }

  config.controllers.clear();
  if (!controllersJson.isEmpty()) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, controllersJson);
    if (!err && doc.is<JsonArray>()) {
      for (JsonObject obj : doc.as<JsonArray>()) {
        BoundController c;
        c.mac = obj["mac"] | "";
        c.name = sanitizeName(String(obj["name"] | ""));
        c.mac.trim();
        c.mac.toLowerCase();
        if (!c.mac.isEmpty()) {
          config.controllers.push_back(c);
          if (config.controllers.size() >= MAX_CONTROLLERS)
            break;
        }
      }
    }
  }

  // Automatic migration: if controllers array is empty and legacy wakeAddr
  // exists
  bool migratedLegacy = false;
  if (config.controllers.empty() && !legacyWakeAddr.isEmpty()) {
    legacyWakeAddr.trim();
    legacyWakeAddr.toLowerCase();
    BoundController c;
    c.mac = legacyWakeAddr;
    c.name = "Controller 1";
    config.controllers.push_back(c);
    migratedLegacy = true;
  }

  if (!config.controllers.empty()) {
    config.wakeAddr = config.controllers[0].mac;
  } else {
    config.wakeAddr = legacyWakeAddr;
  }

  // Boot reconciliation: if a MAC appears in both controllers and blocklist,
  // the blocklist wins.
  bool reconciled = false;
  for (const auto &b : config.blocklist) {
    if (removeFromControllersInMemory(b.mac)) {
      reconciled = true;
    }
  }
  if (reconciled) {
    Serial.println("[CFG ] reconciled bound controllers against blocklist");
    saveControllersAndBlocklistNvs();
  } else if (migratedLegacy) {
    saveControllersNvs();
  }

  if (!config.provisioned) {
#if defined(WAKE_BLE)
    if (config.passHash.length() > 0 && config.wakeAddr.length() > 0) {
      setProvisioned(true);
    }
#else
    if (config.passHash.length() > 0 &&
        (!config.controllers.empty() || config.wakeAnyController) &&
        config.hostAddr.length() > 0) {
      setProvisioned(true);
    }
#endif
  }
}

static void putString(const char *key, const String &val) {
  prefs.begin(NS, false);
  prefs.putString(key, val);
  prefs.end();
}

void setControllers(const std::vector<BoundController> &controllers) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  config.controllers = controllers;
  if (config.controllers.size() > MAX_CONTROLLERS) {
    config.controllers.resize(MAX_CONTROLLERS);
  }
  config.wakeAddr = config.controllers.empty() ? "" : config.controllers[0].mac;
  saveControllersNvs();
}

bool addController(const String &mac, const String &name) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String normMac = mac;
  normMac.trim();
  normMac.toLowerCase();
  if (normMac.isEmpty())
    return false;

  String friendly = sanitizeName(name);
  if (friendly.isEmpty())
    friendly = "Wireless Controller";

  auto origControllers = config.controllers;
  auto origBlocklist = config.blocklist;
  String origWakeAddr = config.wakeAddr;

  bool updatedExisting = false;
  for (auto &c : config.controllers) {
    if (c.mac.equalsIgnoreCase(normMac)) {
      c.name = friendly;
      updatedExisting = true;
      break;
    }
  }

  if (!updatedExisting) {
    if (config.controllers.size() >= MAX_CONTROLLERS) {
      return false;
    }
    config.controllers.push_back({normMac, friendly});
    config.wakeAddr = config.controllers[0].mac;
  }

  bool blocklistChanged = removeFromBlocklistInMemory(normMac);
  bool saved = blocklistChanged ? saveControllersAndBlocklistNvs()
                                : saveControllersNvs();
  if (!saved) {
    config.controllers = origControllers;
    config.blocklist = origBlocklist;
    config.wakeAddr = origWakeAddr;
    Serial.println("[CFG ] persist failed in addController");
    return false;
  }
  return true;
}

bool removeController(const String &mac) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  auto origControllers = config.controllers;
  String origWakeAddr = config.wakeAddr;

  if (!removeFromControllersInMemory(mac)) {
    return false;
  }
  if (!saveControllersNvs()) {
    config.controllers = origControllers;
    config.wakeAddr = origWakeAddr;
    Serial.println("[CFG ] persist failed in removeController");
    return false;
  }
  return true;
}

bool renameController(const String &mac, const String &name) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String friendly = sanitizeName(name);
  if (friendly.isEmpty())
    friendly = "Wireless Controller";

  for (auto &c : config.controllers) {
    if (c.mac.equalsIgnoreCase(mac)) {
      String origName = c.name;
      c.name = friendly;
      if (!saveControllersNvs()) {
        c.name = origName;
        Serial.println("[CFG ] persist failed in renameController");
        return false;
      }
      return true;
    }
  }
  return false;
}

void recordWakeHistory(const String &mac, const String &name,
                       const String &transport, uint32_t cod) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String normMac = mac;
  normMac.trim();
  normMac.toLowerCase();
  if (normMac.isEmpty())
    return;

  for (auto it = config.wakeHistory.begin(); it != config.wakeHistory.end();) {
    if (it->mac.equalsIgnoreCase(normMac)) {
      it = config.wakeHistory.erase(it);
    } else {
      ++it;
    }
  }

  WakeHistoryEntry entry;
  entry.mac = normMac;
  entry.name = sanitizeName(name);
  entry.transport = normalizeTransport(transport);
  entry.cod = cod & 0xFFFFFFu;
  config.wakeHistory.insert(config.wakeHistory.begin(), entry);

  if (config.wakeHistory.size() > MAX_WAKE_HISTORY) {
    config.wakeHistory.resize(MAX_WAKE_HISTORY);
  }
  if (!saveWakeHistoryNvs()) {
    Serial.println("[CFG ] WARNING: failed to persist wake history");
  }
}

bool isMacBlocked(const String &mac) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  for (const auto &b : config.blocklist) {
    if (b.mac.equalsIgnoreCase(mac)) {
      return true;
    }
  }
  return false;
}

bool addBlockedDevice(const String &mac, const String &name,
                      const String &transport, uint32_t cod) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String normMac = mac;
  normMac.trim();
  normMac.toLowerCase();
  if (normMac.isEmpty())
    return false;

  String cleanName = sanitizeName(name);
  String cleanTr = normalizeTransport(transport);
  uint32_t maskedCod = cod & 0xFFFFFFu;

  auto origControllers = config.controllers;
  auto origBlocklist = config.blocklist;
  String origWakeAddr = config.wakeAddr;

  bool found = false;
  for (auto &b : config.blocklist) {
    if (b.mac.equalsIgnoreCase(normMac)) {
      if (!cleanName.isEmpty()) b.name = cleanName;
      if (!cleanTr.isEmpty()) b.transport = cleanTr;
      if (maskedCod != 0) b.cod = maskedCod;
      found = true;
      break;
    }
  }

  if (!found) {
    if (config.blocklist.size() >= MAX_BLOCKLIST) {
      return false;
    }
    config.blocklist.push_back({normMac, cleanName, cleanTr, maskedCod});
  }

  bool controllersChanged = removeFromControllersInMemory(normMac);
  bool saved = controllersChanged ? saveControllersAndBlocklistNvs()
                                  : saveBlocklistNvs();
  if (!saved) {
    config.controllers = origControllers;
    config.blocklist = origBlocklist;
    config.wakeAddr = origWakeAddr;
    Serial.println("[CFG ] persist failed in addBlockedDevice");
    return false;
  }
  return true;
}

bool removeBlockedDevice(const String &mac) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String normMac = mac;
  normMac.trim();
  normMac.toLowerCase();

  auto origBlocklist = config.blocklist;
  if (!removeFromBlocklistInMemory(normMac)) {
    return false;
  }
  if (!saveBlocklistNvs()) {
    config.blocklist = origBlocklist;
    Serial.println("[CFG ] persist failed in removeBlockedDevice");
    return false;
  }
  return true;
}

void setWakeAddr(const String &addr, const String &name) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String norm = addr;
  norm.trim();
  norm.toLowerCase();

  auto origControllers = config.controllers;
  auto origBlocklist = config.blocklist;
  String origWakeAddr = config.wakeAddr;

  bool blocklistChanged = false;
  config.wakeAddr = norm;
  config.controllers.clear();
  if (!norm.isEmpty()) {
    String cleanName = sanitizeName(name);
    if (cleanName.isEmpty()) {
      cleanName = "Controller 1";
    }
    blocklistChanged = removeFromBlocklistInMemory(norm);
    config.controllers.push_back({norm, cleanName});
  }

  bool saved = blocklistChanged ? saveControllersAndBlocklistNvs()
                                : saveControllersNvs();
  if (!saved) {
    config.controllers = origControllers;
    config.blocklist = origBlocklist;
    config.wakeAddr = origWakeAddr;
    Serial.println("[CFG ] persist failed in setWakeAddr");
  }
}

void setHostAddr(const String &addr) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  config.hostAddr = addr;
  putString("hostAddr", addr);
}

void setPassHash(const String &hash) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  config.passHash = hash;
  putString("passHash", hash);
}

bool hasPersistentSession(const String &hash) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String norm = hash;
  norm.trim();
  norm.toLowerCase();
  if (!isValidSha256Hex(norm))
    return false;
  bool matched = false;
  for (const auto &h : config.sessionHashes) {
    if (constantTimeEquals64(h, norm)) {
      matched = true;
    }
  }
  return matched;
}

bool addPersistentSession(const String &newHash, const String &replaceHash) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String normNew = newHash;
  normNew.trim();
  normNew.toLowerCase();
  if (!isValidSha256Hex(normNew))
    return false;

  String normReplace = replaceHash;
  normReplace.trim();
  normReplace.toLowerCase();
  bool hasReplace = isValidSha256Hex(normReplace);

  auto orig = config.sessionHashes;
  for (auto it = config.sessionHashes.begin();
       it != config.sessionHashes.end();) {
    if ((hasReplace && constantTimeEquals64(*it, normReplace)) ||
        constantTimeEquals64(*it, normNew)) {
      it = config.sessionHashes.erase(it);
    } else {
      ++it;
    }
  }
  while (config.sessionHashes.size() >= MAX_PERSISTENT_SESSIONS) {
    config.sessionHashes.erase(config.sessionHashes.begin());
  }
  config.sessionHashes.push_back(normNew);

  if (!saveSessionsNvs()) {
    config.sessionHashes = orig;
    Serial.println("[CFG ] persist failed in addPersistentSession");
    return false;
  }
  return true;
}

bool removePersistentSession(const String &hash, bool *removed) {
  if (removed)
    *removed = false;
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String norm = hash;
  norm.trim();
  norm.toLowerCase();
  if (!isValidSha256Hex(norm))
    return true;

  auto orig = config.sessionHashes;
  bool found = false;
  for (auto it = config.sessionHashes.begin();
       it != config.sessionHashes.end();) {
    if (constantTimeEquals64(*it, norm)) {
      it = config.sessionHashes.erase(it);
      found = true;
    } else {
      ++it;
    }
  }
  if (!found) {
    return true;
  }
  if (!saveSessionsNvs()) {
    config.sessionHashes = orig;
    Serial.println("[CFG ] persist failed in removePersistentSession");
    return false;
  }
  if (removed)
    *removed = true;
  return true;
}

bool clearPersistentSessions(const String &keepHash, size_t *removedCount) {
  if (removedCount)
    *removedCount = 0;
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String normKeep = keepHash;
  normKeep.trim();
  normKeep.toLowerCase();
  bool hasKeep = isValidSha256Hex(normKeep);

  auto orig = config.sessionHashes;
  std::vector<String> kept;
  size_t removed = 0;
  for (const auto &h : config.sessionHashes) {
    if (hasKeep && constantTimeEquals64(h, normKeep) && kept.empty()) {
      kept.push_back(h);
    } else {
      removed++;
    }
  }
  if (removed == 0) {
    return true;
  }
  config.sessionHashes = kept;
  if (!saveSessionsNvs()) {
    config.sessionHashes = orig;
    Serial.println("[CFG ] persist failed in clearPersistentSessions");
    return false;
  }
  if (removedCount)
    *removedCount = removed;
  return true;
}

bool updatePassHashAndSession(const String &passHash,
                              const String &keepOnlyNewSessionHash) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String normNew = keepOnlyNewSessionHash;
  normNew.trim();
  normNew.toLowerCase();
  if (!normNew.isEmpty() && !isValidSha256Hex(normNew)) {
    return false;
  }

  String origPass = config.passHash;
  auto origSessions = config.sessionHashes;

  config.passHash = passHash;
  config.sessionHashes.clear();
  if (!normNew.isEmpty()) {
    config.sessionHashes.push_back(normNew);
  }

  if (!prefs.begin(NS, false)) {
    config.passHash = origPass;
    config.sessionHashes = origSessions;
    Serial.println("[CFG ] persist begin failed in updatePassHashAndSession");
    return false;
  }
  bool sessionsOk = writeSessionsInOpenPrefs();
  bool passOk = false;
  if (sessionsOk) {
    passOk = (prefs.putString("passHash", passHash) == passHash.length());
  }
  if (sessionsOk && !passOk) {
    config.sessionHashes = origSessions;
    writeSessionsInOpenPrefs();
  }
  prefs.end();

  if (!sessionsOk || !passOk) {
    config.passHash = origPass;
    config.sessionHashes = origSessions;
    Serial.println("[CFG ] persist failed in updatePassHashAndSession");
    return false;
  }
  return true;
}

void setForceSetup(bool force) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  config.forceSetup = force;
  prefs.begin(NS, false);
  prefs.putBool("forceSetup", force);
  prefs.end();
}

void setProvisioned(bool provisioned) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  config.provisioned = provisioned;
  prefs.begin(NS, false);
  prefs.putBool("provisioned", provisioned);
  prefs.end();
}

void setWolEnabled(bool enable) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  config.wolEnabled = enable;
  prefs.begin(NS, false);
  prefs.putBool("wolEnabled", enable);
  prefs.end();
}

void setStandbyPortal(bool enable) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  config.standbyPortal = enable;
  prefs.begin(NS, false);
  prefs.putBool("standbyPortal", enable);
  prefs.end();
}

void setGracefulShutdown(bool enable) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  config.gracefulShutdown = enable;
  prefs.begin(NS, false);
  prefs.putBool("graceful", enable);
  prefs.end();
}

void setWakeAnyController(bool enable) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  config.wakeAnyController = enable;
  prefs.begin(NS, false);
  prefs.putBool("wakeAny", enable);
  prefs.end();
}

void setWifiConfig(const String &ssid, const String &password,
                   const String &bc250Mac, const String &hostname) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  config.wifiSsid = ssid;
  config.wifiPassword = password;
  String normMac = bc250Mac;
  normMac.trim();
  normMac.toLowerCase();
  config.bc250Mac = normMac;

  prefs.begin(NS, false);
  prefs.putString("wifiSsid", ssid);
  prefs.putString("wifiPassword", password);
  prefs.putString("bc250Mac", normMac);
  if (!hostname.isEmpty()) {
    String normHost = hostname;
    normHost.trim();
    normHost.toLowerCase();
    config.hostname = normHost;
    prefs.putString("hostname", normHost);
  }
  prefs.end();
}

bool isValidHostname(const String &name) {
  if (name.length() < 1 || name.length() > 32)
    return false;
  if (name[0] == '-' || name[name.length() - 1] == '-')
    return false;
  for (unsigned int i = 0; i < name.length(); i++) {
    char c = name[i];
    bool isLowerAlpha = (c >= 'a' && c <= 'z');
    bool isDigit = (c >= '0' && c <= '9');
    bool isHyphen = (c == '-');
    if (!isLowerAlpha && !isDigit && !isHyphen) {
      return false;
    }
  }
  return true;
}

void setHostname(const String &hostname) {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  String norm = hostname;
  norm.trim();
  norm.toLowerCase();
  if (norm.isEmpty()) {
    norm = "bc-awake";
  }
  config.hostname = norm;
  prefs.begin(NS, false);
  prefs.putString("hostname", norm);
  prefs.end();
}

bool isConfigured() {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  if (config.provisioned) {
    return true;
  }
#if defined(WAKE_BLE)
  return config.passHash.length() > 0 && config.wakeAddr.length() > 0;
#else
  return config.passHash.length() > 0 &&
         (!config.controllers.empty() || config.wakeAnyController) &&
         config.hostAddr.length() > 0;
#endif
}

void resetConfig() {
  std::lock_guard<std::recursive_mutex> lock(g_cfgMutex);
  prefs.begin(NS, false);
  prefs.clear();
  prefs.putBool("forceSetup", true);
  prefs.end();

  config = {{}, "", "", "", true, false, false, "", "", "", "bc-awake", false, false, false, {}, {}, {}};
}
