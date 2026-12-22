#include "portal.h"

#include "mbedtls/sha256.h"
#include "portal_html.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <AsyncJson.h>
#include <ESPAsyncWebServer.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <esp_random.h>

#include "board.h"
#include "bt_identify.h"
#include "config.h"
#include "version.h"
#include "wake.h"
#include <Update.h>
#include <mutex>
#include "network_wake.h"
#if !defined(WAKE_BLE)
#include "bt_classic.h"
#endif

static const size_t MIN_PASSWORD_LEN = 6;
static const unsigned long OTA_STALL_TIMEOUT_MS = 30000;

static AsyncWebServer server(80);

// Single-session bearer token, handed out on password set / login and required
// by the protected endpoints. Regenerated each set/login; "" means no session.
static String g_token;

// Deferred restart and live standby network reconfiguration (protected by g_portalMutex).
enum DeferredNetAction {
  NET_ACTION_NONE,
  NET_ACTION_STOP_PORTAL,
  NET_ACTION_STOP_WIFI,
  NET_ACTION_RECONNECT_WIFI,
};

static std::mutex g_portalMutex;
static unsigned long g_restartAt = 0;
static DeferredNetAction g_deferredNetAction = NET_ACTION_NONE;
static unsigned long g_deferredNetAt = 0;
static bool g_pendingHostSync = false;
static bool g_portalSetupMode = false;

// OTA update state (protected by g_otaMutex; shared between AsyncTCP and loopTask).
enum PendingOtaWakeOp {
  OTA_WAKE_NONE,
  OTA_WAKE_PAUSE,
  OTA_WAKE_RESTORE,
};

static std::mutex g_otaMutex;
static bool g_otaActive = false;
static bool g_otaRebootPending = false;
static unsigned long g_otaLastChunkAt = 0;
static AsyncWebServerRequest *g_otaReq = nullptr;
static uint32_t g_otaSessionId = 0;
static uint32_t g_nextOtaSessionId = 1;
static PendingOtaWakeOp g_pendingOtaWakeOp = OTA_WAKE_NONE;

bool isPortalSetupMode() {
  return g_portalSetupMode;
}

// --- Helpers ---

static String sha256hex(const String &s) {
  uint8_t out[32];
  mbedtls_sha256((const unsigned char *)s.c_str(), s.length(), out, 0);
  char hex[65];
  for (int i = 0; i < 32; i++)
    sprintf(hex + i * 2, "%02x", out[i]);
  hex[64] = 0;
  return String(hex);
}

static String makeToken() {
  char buf[33];
  for (int i = 0; i < 4; i++)
    sprintf(buf + i * 8, "%08x", (unsigned)esp_random());
  buf[32] = 0;
  return String(buf);
}

static bool authed(AsyncWebServerRequest *req) {
  if (!req->hasHeader("X-Auth-Token"))
    return false;
  String supplied = req->header("X-Auth-Token");
  std::lock_guard<std::mutex> lock(g_portalMutex);
  if (g_token.isEmpty())
    return false;
  return supplied == g_token;
}

static bool isBoardPowered() {
  const char *st = getBoardStateName();
  return (strcmp(st, "ON") == 0 || strcmp(st, "BOOTING") == 0);
}

static void sendJsonError(AsyncWebServerRequest *req, int code,
                          const char *msg) {
  JsonDocument doc;
  doc["error"] = msg;
  String out;
  serializeJson(doc, out);
  req->send(code, "application/json", out);
}

static void serveIndex(AsyncWebServerRequest *req) {
  AsyncWebServerResponse *response =
      req->beginResponse(200, "text/html", INDEX_HTML_GZ, INDEX_HTML_GZ_LEN);
  response->addHeader("Content-Encoding", "gzip");
  req->send(response);
}

// --- Endpoint handlers ---

static void handleStatus(AsyncWebServerRequest *req) {
  bool isAuthed = authed(req);
  Config cfg = getConfigSnapshot();
  JsonDocument doc;
  doc["version"] = FW_VERSION;
  doc["target"] = FW_TARGET;
  doc["passwordSet"] = cfg.passHash.length() > 0;
  doc["configured"] = isConfigured();
  doc["setupMode"] = g_portalSetupMode;
  doc["mode"] = wakeModeName();
  doc["needsHost"] = wakeNeedsHostAddr();
  doc["boardState"] = getBoardStateName();
  doc["authenticated"] = isAuthed;

  if (isAuthed) {
    doc["wakeAddr"] = cfg.wakeAddr;
    doc["hostAddr"] = cfg.hostAddr;
    doc["wolEnabled"] = cfg.wolEnabled;
    doc["standbyPortal"] = cfg.standbyPortal;
    doc["wifiSsid"] = cfg.wifiSsid;
    doc["hasWifiPassword"] = !cfg.wifiPassword.isEmpty();
    doc["bc250Mac"] = cfg.bc250Mac;
    doc["hostname"] = cfg.hostname.isEmpty() ? "bc-awake" : cfg.hostname;
    doc["gracefulShutdown"] = cfg.gracefulShutdown;
    doc["wakeAnyController"] = cfg.wakeAnyController;

    JsonArray arr = doc["controllers"].to<JsonArray>();
    for (const auto &c : cfg.controllers) {
      JsonObject o = arr.add<JsonObject>();
      o["mac"] = c.mac;
      o["name"] = c.name;
    }

    JsonArray hist = doc["wakeHistory"].to<JsonArray>();
    for (const auto &e : cfg.wakeHistory) {
      JsonObject o = hist.add<JsonObject>();
      o["mac"] = e.mac;
      String displayName = e.name;
      for (const auto &c : cfg.controllers) {
        if (c.mac.equalsIgnoreCase(e.mac) && !isGenericControllerName(c.name)) {
          displayName = c.name;
          break;
        }
      }
      o["name"] = displayName;
      o["transport"] = e.transport;
      o["cod"] = e.cod;
      o["blocked"] = isMacBlocked(e.mac);
    }

    JsonArray blk = doc["blocklist"].to<JsonArray>();
    for (const auto &b : cfg.blocklist) {
      JsonObject o = blk.add<JsonObject>();
      o["mac"] = b.mac;
      o["name"] = b.name;
      o["transport"] = b.transport;
      o["cod"] = b.cod;
    }
  }

  String out;
  serializeJson(doc, out);
  req->send(200, "application/json", out);
}

static void handlePassword(AsyncWebServerRequest *req, JsonVariant &json) {
  JsonObject o = json.as<JsonObject>();
  String pw = o["password"] | "";
  if (pw.length() < MIN_PASSWORD_LEN) {
    sendJsonError(req, 400, "password too short");
    return;
  }
  // Setting the first password is open; changing an existing one needs a
  // session.
  Config cfg = getConfigSnapshot();
  if (cfg.passHash.length() > 0 && !authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  setPassHash(sha256hex(pw));
  String newTok = makeToken();
  {
    std::lock_guard<std::mutex> lock(g_portalMutex);
    g_token = newTok;
  }
  Serial.println("[PORTAL] password set");

  JsonDocument doc;
  doc["token"] = newTok;
  String out;
  serializeJson(doc, out);
  req->send(200, "application/json", out);
}

static void handleLogin(AsyncWebServerRequest *req, JsonVariant &json) {
  Config cfg = getConfigSnapshot();
  if (cfg.passHash.isEmpty()) {
    sendJsonError(req, 400, "no password set");
    return;
  }
  JsonObject o = json.as<JsonObject>();
  String pw = o["password"] | "";
  if (sha256hex(pw) != cfg.passHash) {
    sendJsonError(req, 401, "wrong password");
    return;
  }
  String newTok = makeToken();
  {
    std::lock_guard<std::mutex> lock(g_portalMutex);
    g_token = newTok;
  }
  JsonDocument doc;
  doc["token"] = newTok;
  String out;
  serializeJson(doc, out);
  req->send(200, "application/json", out);
}

static void handleDevices(AsyncWebServerRequest *req) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  if (isBoardPowered()) {
    sendJsonError(
        req, 409,
        "Bluetooth sensing disabled while host machine is powered on");
    return;
  }

  static const int MAX_OUT = 48;
  WakeDev snap[MAX_OUT];
  int n = wakeSnapshotDevices(snap, MAX_OUT);

  JsonDocument doc;
  JsonArray arr = doc["devices"].to<JsonArray>();
  for (int i = 0; i < n; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["addr"] = snap[i].addr;
    o["name"] = snap[i].name;
    o["rssi"] = snap[i].rssi;
    o["cod"] = snap[i].cod;
    o["paged"] = snap[i].paged;
  }
  String out;
  serializeJson(doc, out);
  req->send(200, "application/json", out);
}

// Validate + normalise a posted MAC. Returns false (and replies 400) if bad.
static bool readMac(AsyncWebServerRequest *req, JsonVariant &json,
                    String &addr) {
  JsonObject o = json.as<JsonObject>();
  addr = o["addr"] | "";
  addr.trim();
  addr.toLowerCase();
  if (!wakeValidMac(addr)) {
    sendJsonError(req, 400, "invalid address");
    return false;
  }
  return true;
}

static void handleHost(AsyncWebServerRequest *req, JsonVariant &json) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  String addr;
  if (!readMac(req, json, addr))
    return;
  if (wakeNeedsHostAddr()) {
    Config cfg = getConfigSnapshot();
    if (!addr.equalsIgnoreCase(cfg.hostAddr)) {
      setHostAddr(addr);
      {
        std::lock_guard<std::mutex> lock(g_portalMutex);
        g_pendingHostSync = true;
      }
      Serial.printf("[PORTAL] host adapter %s\n", addr.c_str());
    }
  }
  req->send(200, "application/json", "{\"ok\":true}");
}

static void handleSelect(AsyncWebServerRequest *req, JsonVariant &json) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  String addr;
  if (!readMac(req, json, addr))
    return;
  String name = json.as<JsonObject>()["name"] | "";
  setWakeAddr(addr, name);
  wakeUpdateControllers();
  Serial.printf("[PORTAL] bound controller %s\n", addr.c_str());
  req->send(200, "application/json", "{\"ok\":true}");
}

static const unsigned long PAIRING_TIMEOUT_MS = 60000;
static unsigned long g_pairingTimeoutAt = 0;
static bool g_pairingActive = false;
static bool g_pairingTimedOut = false;

bool portalIsPairingActive() {
  bool timedOutNow = false;
  bool active = false;
  {
    std::lock_guard<std::mutex> lock(g_portalMutex);
    if (!g_pairingActive)
      return false;
    if ((long)(millis() - g_pairingTimeoutAt) >= 0) {
      g_pairingActive = false;
      g_pairingTimedOut = true;
      timedOutNow = true;
    } else {
      active = true;
    }
  }
  if (timedOutNow) {
#if !defined(WAKE_BLE)
    btListenerStop();
#endif
    Serial.println("[PORTAL] pairing listener timed out (60s)");
    return false;
  }
  return active;
}

void portalPairingStop() {
  {
    std::lock_guard<std::mutex> lock(g_portalMutex);
    g_pairingActive = false;
    g_pairingTimeoutAt = 0;
  }
#if !defined(WAKE_BLE)
  btListenerStop();
#endif
  Serial.println("[PORTAL] pairing listener stopped");
}

static void handleListenerStart(AsyncWebServerRequest *req) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  if (isBoardPowered()) {
    sendJsonError(
        req, 409,
        "Bluetooth listener disabled while host machine is powered on");
    return;
  }
  {
    std::lock_guard<std::mutex> lock(g_portalMutex);
    g_pairingActive = true;
    g_pairingTimedOut = false;
    g_pairingTimeoutAt = millis() + PAIRING_TIMEOUT_MS;
  }
#if !defined(WAKE_BLE)
  btListenerStart();
#endif
  Serial.println("[PORTAL] pairing listener started (60s timeout)");
  req->send(200, "application/json", "{\"ok\":true}");
}

static void handleListenerStop(AsyncWebServerRequest *req) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  portalPairingStop();
  req->send(200, "application/json", "{\"ok\":true}");
}

static void handleListenerStatus(AsyncWebServerRequest *req) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  JsonDocument doc;
  bool active = portalIsPairingActive();
  bool timedOut = false;
  {
    std::lock_guard<std::mutex> lock(g_portalMutex);
    timedOut = g_pairingTimedOut;
  }
  doc["active"] = active;
  doc["timedOut"] = timedOut;
#if !defined(WAKE_BLE)
  BtListenerResult res = btListenerGetStatus();
  doc["detected"] = res.detected;
  if (res.detected) {
    doc["mac"] = res.addr;
    String name = res.name;
    if (name.isEmpty()) {
      name = btResolveHeuristicName(res.addr, res.cod, res.isBle,
                                    res.isRandomAddr);
    }
    doc["name"] = name;
    bool already = false;
    Config cfg = getConfigSnapshot();
    for (const auto &c : cfg.controllers) {
      if (c.mac.equalsIgnoreCase(res.addr)) {
        already = true;
        break;
      }
    }
    doc["alreadyBound"] = already;
  }
#else
  doc["detected"] = false;
#endif
  String out;
  serializeJson(doc, out);
  req->send(200, "application/json", out);
}

static void handleControllersAdd(AsyncWebServerRequest *req,
                                 JsonVariant &json) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  JsonObject o = json.as<JsonObject>();
  String mac = o["mac"] | o["addr"] | "";
  String name = o["name"] | "";
  mac.trim();
  mac.toLowerCase();
  if (!wakeValidMac(mac)) {
    sendJsonError(req, 400, "invalid address");
    return;
  }
  Config cfg = getConfigSnapshot();
  if (cfg.controllers.size() >= MAX_CONTROLLERS) {
    sendJsonError(req, 400, "controller limit reached (max 8)");
    return;
  }
  if (!addController(mac, name)) {
    sendJsonError(req, 400, "could not add controller");
    return;
  }
  wakeUpdateControllers();
  portalPairingStop();
  armWakeCooldown(WAKE_WAKE_COOLDOWN_MS);
  Serial.printf("[PORTAL] added controller %s (%s)\n", mac.c_str(),
                name.c_str());
  req->send(200, "application/json", "{\"ok\":true}");
}

static void handleControllersRemove(AsyncWebServerRequest *req,
                                    JsonVariant &json) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  JsonObject o = json.as<JsonObject>();
  String mac = o["mac"] | o["addr"] | "";
  mac.trim();
  mac.toLowerCase();
  if (!removeController(mac)) {
    sendJsonError(req, 404, "controller not found");
    return;
  }
  wakeUpdateControllers();
  Serial.printf("[PORTAL] removed controller %s\n", mac.c_str());
  req->send(200, "application/json", "{\"ok\":true}");
}

static void handleControllersRename(AsyncWebServerRequest *req,
                                    JsonVariant &json) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  JsonObject o = json.as<JsonObject>();
  String mac = o["mac"] | o["addr"] | "";
  String name = o["name"] | "";
  mac.trim();
  mac.toLowerCase();
  name.trim();
  if (name.isEmpty()) {
    sendJsonError(req, 400, "name cannot be empty");
    return;
  }
  if (!renameController(mac, name)) {
    sendJsonError(req, 404, "controller not found");
    return;
  }
  Serial.printf("[PORTAL] renamed controller %s to %s\n", mac.c_str(),
                name.c_str());
  req->send(200, "application/json", "{\"ok\":true}");
}

static void handleBtSettings(AsyncWebServerRequest *req, JsonVariant &json) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  if (!wakeNeedsHostAddr()) {
    sendJsonError(
        req, 400,
        "wake on any controller is not supported on BLE-only targets");
    return;
  }
  JsonObject o = json.as<JsonObject>();
  if (!o["wakeAnyController"].is<bool>()) {
    sendJsonError(req, 400, "wakeAnyController (boolean) required");
    return;
  }
  bool wakeAny = o["wakeAnyController"].as<bool>();
  setWakeAnyController(wakeAny);
  wakeUpdateControllers();
  Serial.printf("[PORTAL] wakeAnyController=%d\n", wakeAny ? 1 : 0);
  req->send(200, "application/json", "{\"ok\":true}");
}

static void handleBlocklistAdd(AsyncWebServerRequest *req, JsonVariant &json) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  JsonObject o = json.as<JsonObject>();
  String mac = o["mac"] | o["addr"] | "";
  mac.trim();
  mac.toLowerCase();
  if (!wakeValidMac(mac)) {
    sendJsonError(req, 400, "invalid address");
    return;
  }

  String name = o["name"] | "";
  String transport = o["transport"] | "";
  uint32_t cod = (o["cod"] | 0u) & 0xFFFFFFu;
  name.trim();
  transport.trim();
  transport.toLowerCase();

  if (!transport.isEmpty() && transport != "classic" && transport != "ble") {
    sendJsonError(req, 400, "invalid transport");
    return;
  }
  if (transport.isEmpty() && !wakeNeedsHostAddr()) {
    transport = "ble";
  }

  Config cfg = getConfigSnapshot();
  bool alreadyBlocked = isMacBlocked(mac);
  if (!alreadyBlocked && cfg.blocklist.size() >= MAX_BLOCKLIST) {
    sendJsonError(req, 400, "blocklist limit reached (max 16)");
    return;
  }

  String histName;
  for (const auto &e : cfg.wakeHistory) {
    if (e.mac.equalsIgnoreCase(mac)) {
      if (transport.isEmpty()) transport = e.transport;
      if (cod == 0) cod = e.cod;
      histName = e.name;
      break;
    }
  }

  if (name.isEmpty() && !alreadyBlocked) {
    for (const auto &c : cfg.controllers) {
      if (c.mac.equalsIgnoreCase(mac) && !isGenericControllerName(c.name)) {
        name = c.name;
        break;
      }
    }
    if (name.isEmpty() && !histName.isEmpty()) {
      name = histName;
    }
    if (name.isEmpty()) {
      name = btIdentifyDevice(mac.c_str(), cod, "", transport == "ble", false);
    }
  }

  if (!addBlockedDevice(mac, name, transport, cod)) {
    sendJsonError(req, 500, "failed to persist blocklist");
    return;
  }
  wakeUpdateControllers();
  Serial.printf("[PORTAL] blocked device %s (%s)\n", mac.c_str(), name.c_str());
  req->send(200, "application/json", "{\"ok\":true}");
}

static void handleBlocklistRemove(AsyncWebServerRequest *req,
                                  JsonVariant &json) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  JsonObject o = json.as<JsonObject>();
  String mac = o["mac"] | o["addr"] | "";
  mac.trim();
  mac.toLowerCase();
  if (!isMacBlocked(mac)) {
    sendJsonError(req, 404, "device not found in blocklist");
    return;
  }
  if (!removeBlockedDevice(mac)) {
    sendJsonError(req, 500, "failed to persist blocklist");
    return;
  }
  wakeUpdateControllers();
  Serial.printf("[PORTAL] unblocked device %s\n", mac.c_str());
  req->send(200, "application/json", "{\"ok\":true}");
}

// Persist the optional graceful-shutdown (PWR_BTN# mirroring) setting.
static void handlePower(AsyncWebServerRequest *req, JsonVariant &json) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  JsonObject o = json.as<JsonObject>();
  if (!o["gracefulShutdown"].is<bool>()) {
    sendJsonError(req, 400, "gracefulShutdown (boolean) required");
    return;
  }
  bool graceful = o["gracefulShutdown"].as<bool>();
  setGracefulShutdown(graceful);
  Serial.printf("[PORTAL] gracefulShutdown=%d\n", graceful ? 1 : 0);
  req->send(200, "application/json", "{\"ok\":true}");
}

static void handleNetwork(AsyncWebServerRequest *req, JsonVariant &json) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  if (!g_portalSetupMode && isBoardPowered()) {
    sendJsonError(
        req, 403,
        "Network settings are read-only while host machine is powered on");
    return;
  }
  JsonObject o = json.as<JsonObject>();
  Config cfg = getConfigSnapshot();

  bool oldWol = cfg.wolEnabled;
  bool oldStandby = cfg.standbyPortal;
  String oldSsid = cfg.wifiSsid;
  String oldPass = cfg.wifiPassword;
  String oldMac = cfg.bc250Mac;
  String oldHost = cfg.hostname.isEmpty() ? String("bc-awake") : cfg.hostname;

  bool wolEnabled = oldWol;
  if (!o["wolEnabled"].isUnbound()) {
    if (!o["wolEnabled"].is<bool>()) {
      sendJsonError(req, 400, "wolEnabled must be a boolean");
      return;
    }
    wolEnabled = o["wolEnabled"].as<bool>();
  }

  bool standbyPortal = oldStandby;
  if (!o["standbyPortal"].isUnbound()) {
    if (!o["standbyPortal"].is<bool>()) {
      sendJsonError(req, 400, "standbyPortal must be a boolean");
      return;
    }
    standbyPortal = o["standbyPortal"].as<bool>();
  }

  String ssid = oldSsid;
  if (!o["wifiSsid"].isUnbound()) {
    if (!o["wifiSsid"].is<const char *>()) {
      sendJsonError(req, 400, "wifiSsid must be a string");
      return;
    }
    ssid = o["wifiSsid"].as<String>();
    ssid.trim();
  }

  String pass = oldPass;
  if (!o["wifiPassword"].isUnbound()) {
    if (!o["wifiPassword"].is<const char *>()) {
      sendJsonError(req, 400, "wifiPassword must be a string");
      return;
    }
    pass = o["wifiPassword"].as<String>();
  }

  String mac = oldMac;
  if (!o["bc250Mac"].isUnbound()) {
    if (!o["bc250Mac"].is<const char *>()) {
      sendJsonError(req, 400, "bc250Mac must be a string");
      return;
    }
    mac = o["bc250Mac"].as<String>();
    mac.trim();
    mac.toLowerCase();
    if (!mac.isEmpty() && !wakeValidMac(mac)) {
      sendJsonError(req, 400, "invalid BC250 Ethernet MAC address");
      return;
    }
  }

  String host = oldHost;
  if (!o["hostname"].isUnbound()) {
    if (!o["hostname"].is<const char *>()) {
      sendJsonError(req, 400, "hostname must be a string");
      return;
    }
    host = o["hostname"].as<String>();
    host.trim();
    host.toLowerCase();
    if (host.isEmpty()) {
      host = "bc-awake";
    }
    if (!isValidHostname(host)) {
      sendJsonError(req, 400,
                    "invalid hostname: must be 1-32 characters of lowercase "
                    "alphanumeric and hyphens, no leading/trailing hyphen");
      return;
    }
  }

  setWolEnabled(wolEnabled);
  setStandbyPortal(standbyPortal);
  setWifiConfig(ssid, pass, mac, host);
  Serial.printf("[PORTAL] network config updated: wolEnabled=%d standbyPortal=%d "
                "ssid='%s' passLen=%d mac='%s' hostname='%s'\n",
                wolEnabled, standbyPortal, ssid.c_str(), (int)pass.length(),
                mac.c_str(), host.c_str());

  if (!g_portalSetupMode) {
    DeferredNetAction action = NET_ACTION_NONE;
    if (!wolEnabled || ssid.isEmpty()) {
      action = NET_ACTION_STOP_WIFI;
    } else if (!oldWol || ssid != oldSsid || pass != oldPass || mac != oldMac ||
               host != oldHost) {
      action = NET_ACTION_RECONNECT_WIFI;
    } else if (oldStandby && !standbyPortal) {
      action = NET_ACTION_STOP_PORTAL;
    }
    if (action != NET_ACTION_NONE) {
      std::lock_guard<std::mutex> lock(g_portalMutex);
      g_deferredNetAction = action;
      g_deferredNetAt = millis() + 800;
    }
  }

  req->send(200, "application/json", "{\"ok\":true}");
}

static void handleFinish(AsyncWebServerRequest *req) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  Config cfg = getConfigSnapshot();
  if (cfg.passHash.isEmpty()) {
    sendJsonError(req, 400, "password not set");
    return;
  }
  setForceSetup(false);
  setProvisioned(true);
  req->send(200, "application/json", "{\"ok\":true}");
  Serial.println("[PORTAL] setup complete, restarting into normal mode");
  std::lock_guard<std::mutex> lock(g_portalMutex);
  g_restartAt = millis() + 800;
}

static void handleReset(AsyncWebServerRequest *req) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }
  {
    std::lock_guard<std::mutex> lock(g_portalMutex);
    g_token = "";
    g_restartAt = millis() + 800;
  }
  resetConfig();
  req->send(200, "application/json", "{\"ok\":true}");
  Serial.println(
      "[PORTAL] configuration reset to defaults, restarting into setup mode");
}

static void restoreWakeAfterOtaFailure() {
  if (isBoardPowered()) return;
  if (g_portalSetupMode) {
    wakeSetDiscovery(true);
  } else {
    wakeSetConnectable(true);
  }
}

bool portalIsOtaActive() {
  bool stalled = false;
  {
    std::lock_guard<std::mutex> lock(g_otaMutex);
    if (!g_otaActive) return false;
    if (!g_otaRebootPending &&
        (long)(millis() - g_otaLastChunkAt) >= (long)OTA_STALL_TIMEOUT_MS) {
      if (Update.isRunning()) {
        Update.abort();
      }
      g_otaActive = false;
      g_otaReq = nullptr;
      g_otaSessionId = 0;
      g_pendingOtaWakeOp = OTA_WAKE_NONE;
      stalled = true;
    } else {
      return true;
    }
  }
  if (stalled) {
    Serial.println("[OTA ] upload stalled (30s timeout); aborted and wake resumed");
    restoreWakeAfterOtaFailure();
  }
  return false;
}

static void handleUpdateResponse(AsyncWebServerRequest *req) {
  if (!authed(req)) {
    sendJsonError(req, 401, "unauthorized");
    return;
  }

  bool busyOther = false;
  bool powered = isBoardPowered();
  bool failed = false;
  {
    std::lock_guard<std::mutex> lock(g_otaMutex);
    if (g_otaActive && g_otaReq != req) {
      busyOther = true;
    } else if (powered) {
      if (Update.isRunning()) {
        Update.abort();
      }
      g_otaActive = false;
      g_otaRebootPending = false;
      g_otaReq = nullptr;
      g_otaSessionId = 0;
      g_pendingOtaWakeOp = OTA_WAKE_NONE;
    } else if (Update.hasError() || !Update.isFinished() || !g_otaActive) {
      if (Update.isRunning()) {
        Update.abort();
      }
      g_otaActive = false;
      g_otaRebootPending = false;
      g_otaReq = nullptr;
      g_otaSessionId = 0;
      g_pendingOtaWakeOp = OTA_WAKE_RESTORE;
      failed = true;
    } else {
      g_otaRebootPending = true;
      g_otaReq = nullptr;
      g_otaSessionId = 0;
      g_pendingOtaWakeOp = OTA_WAKE_NONE;
    }
  }

  if (busyOther) {
    sendJsonError(req, 409, "firmware update already in progress");
    return;
  }
  if (powered) {
    sendJsonError(req, 409,
                  "Firmware update disabled while host machine is powered on");
    return;
  }
  if (failed) {
    sendJsonError(req, 500, "firmware update failed");
  } else {
    req->send(200, "application/json", "{\"ok\":true}");
    Serial.println("[OTA ] Firmware update complete! Restarting in 800ms...");
    std::lock_guard<std::mutex> lock(g_portalMutex);
    g_restartAt = millis() + 800;
  }
}

static void handleUpdateUpload(AsyncWebServerRequest *req, String filename,
                               size_t index, uint8_t *data, size_t len,
                               bool final) {
  if (!authed(req))
    return;

  if (isBoardPowered()) {
    std::lock_guard<std::mutex> lock(g_otaMutex);
    if (g_otaReq == req) {
      if (Update.isRunning()) {
        Update.abort();
      }
      g_otaActive = false;
      g_otaRebootPending = false;
      g_otaReq = nullptr;
      g_otaSessionId = 0;
      g_pendingOtaWakeOp = OTA_WAKE_NONE;
    }
    return;
  }

  uint32_t activeSid = 0;
  bool registerDisconnect = false;
  {
    std::lock_guard<std::mutex> lock(g_otaMutex);
    if (index == 0) {
      if (g_otaActive) {
        // Reject concurrent upload without disturbing the active session.
        return;
      }
      Serial.printf("[OTA ] Starting firmware update: %s\n", filename.c_str());
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
        Update.printError(Serial);
        g_otaActive = false;
        g_otaRebootPending = false;
        g_otaReq = nullptr;
        g_otaSessionId = 0;
      } else {
        g_otaActive = true;
        g_otaRebootPending = false;
        g_otaLastChunkAt = millis();
        g_otaReq = req;
        g_otaSessionId = g_nextOtaSessionId++;
        if (g_otaSessionId == 0) g_otaSessionId = g_nextOtaSessionId++;
        activeSid = g_otaSessionId;
        registerDisconnect = true;
        // Suspend Bluetooth discovery on loopTask to free heap and avoid SPI cache contention.
        g_pendingOtaWakeOp = OTA_WAKE_PAUSE;
      }
    }

    if (g_otaActive && g_otaReq == req && (index > 0 || registerDisconnect)) {
      g_otaLastChunkAt = millis();
      if (!Update.hasError() && len > 0) {
        if (Update.write(data, len) != len) {
          Update.printError(Serial);
        }
      }
      if (final) {
        if (Update.end(true)) {
          Serial.printf("[OTA ] Firmware update written successfully: %u bytes\n",
                        (unsigned)(index + len));
        } else {
          Update.printError(Serial);
          g_otaActive = false;
          g_otaRebootPending = false;
          g_otaReq = nullptr;
          g_otaSessionId = 0;
          g_pendingOtaWakeOp = OTA_WAKE_RESTORE;
        }
      }
    }
  }

  if (registerDisconnect) {
    req->onDisconnect([activeSid]() {
      bool aborted = false;
      {
        std::lock_guard<std::mutex> lock(g_otaMutex);
        if (g_otaActive && !g_otaRebootPending && g_otaSessionId == activeSid) {
          if (Update.isRunning()) {
            Update.abort();
          }
          g_otaActive = false;
          g_otaReq = nullptr;
          g_otaSessionId = 0;
          g_pendingOtaWakeOp = OTA_WAKE_RESTORE;
          aborted = true;
        }
      }
      if (aborted) {
        Serial.println("[OTA ] client disconnected mid-upload; aborted and wake resumed");
      }
    });
  }
}

// --- Lifecycle ---

static bool g_routesRegistered = false;
static bool g_serverStarted = false;

static void registerRoutes() {
  if (g_routesRegistered)
    return;
  g_routesRegistered = true;

  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/devices", HTTP_GET, handleDevices);
  server.on("/api/bt/devices", HTTP_GET, handleDevices);
  server.on("/api/ble/devices", HTTP_GET, handleDevices);
  server.on("/api/finish", HTTP_POST, handleFinish);
  server.on("/api/reset", HTTP_POST, handleReset);
  server.on("/api/update", HTTP_POST, handleUpdateResponse, handleUpdateUpload);
  server.on("/api/listener/start", HTTP_POST, handleListenerStart);
  server.on("/api/listener/stop", HTTP_POST, handleListenerStop);
  server.on("/api/listener/status", HTTP_GET, handleListenerStatus);
  server.addHandler(
      new AsyncCallbackJsonWebHandler("/api/password", handlePassword));
  server.addHandler(new AsyncCallbackJsonWebHandler("/api/login", handleLogin));
  server.addHandler(new AsyncCallbackJsonWebHandler("/api/host", handleHost));
  server.addHandler(
      new AsyncCallbackJsonWebHandler("/api/bt/host", handleHost));
  server.addHandler(
      new AsyncCallbackJsonWebHandler("/api/bt/settings", handleBtSettings));
  server.addHandler(new AsyncCallbackJsonWebHandler("/api/bt/blocklist/add",
                                                    handleBlocklistAdd));
  server.addHandler(new AsyncCallbackJsonWebHandler("/api/bt/blocklist/remove",
                                                    handleBlocklistRemove));
  server.addHandler(
      new AsyncCallbackJsonWebHandler("/api/select", handleSelect));
  server.addHandler(
      new AsyncCallbackJsonWebHandler("/api/bt/select", handleSelect));
  server.addHandler(
      new AsyncCallbackJsonWebHandler("/api/ble/select", handleSelect));
  server.addHandler(new AsyncCallbackJsonWebHandler("/api/controllers/add",
                                                    handleControllersAdd));
  server.addHandler(new AsyncCallbackJsonWebHandler("/api/controllers/remove",
                                                    handleControllersRemove));
  server.addHandler(new AsyncCallbackJsonWebHandler("/api/controllers/rename",
                                                    handleControllersRename));
  server.addHandler(
      new AsyncCallbackJsonWebHandler("/api/network", handleNetwork));
  server.addHandler(new AsyncCallbackJsonWebHandler("/api/power", handlePower));

  server.on("/", HTTP_GET, serveIndex);
  server.on("/index.html", HTTP_GET, serveIndex);
  server.onNotFound([](AsyncWebServerRequest *req) {
    if (req->url().startsWith("/api/")) {
      sendJsonError(req, 404, "not found");
    } else {
      req->send(404, "text/plain", "Not Found");
    }
  });
}

void portalServerBegin() {
  if (g_serverStarted)
    return;
  if (WiFi.getMode() == WIFI_OFF) {
    return;
  }
  registerRoutes();
  server.begin();
  g_serverStarted = true;
  Serial.println("[PORTAL] web server up on port 80");
}

void portalServerStop() {
  portalPairingStop();
  bool otaAborted = false;
  {
    std::lock_guard<std::mutex> lock(g_otaMutex);
    if (!g_otaRebootPending && (g_otaActive || Update.isRunning())) {
      if (Update.isRunning()) {
        Update.abort();
      }
      g_otaActive = false;
      g_otaRebootPending = false;
      g_otaReq = nullptr;
      g_otaSessionId = 0;
      g_pendingOtaWakeOp = OTA_WAKE_NONE;
      otaAborted = true;
    }
  }
  {
    std::lock_guard<std::mutex> lock(g_portalMutex);
    g_token = "";
    g_deferredNetAction = NET_ACTION_NONE;
    g_deferredNetAt = 0;
    g_pendingHostSync = false;
  }
  if (g_serverStarted) {
    server.end();
    g_serverStarted = false;
    Serial.println("[PORTAL] web server stopped");
  }
  if (otaAborted) {
    Serial.println("[OTA ] aborted in-progress upload during portal shutdown");
    restoreWakeAfterOtaFailure();
  }
}

void portalCheckRestart() {
  unsigned long now = millis();
  unsigned long restartAt = 0;
  DeferredNetAction action = NET_ACTION_NONE;
  bool hostSync = false;
  {
    std::lock_guard<std::mutex> lock(g_portalMutex);
    restartAt = g_restartAt;
    hostSync = g_pendingHostSync;
    g_pendingHostSync = false;
    if (g_deferredNetAction != NET_ACTION_NONE &&
        (int32_t)(now - g_deferredNetAt) >= 0) {
      action = g_deferredNetAction;
      g_deferredNetAction = NET_ACTION_NONE;
      g_deferredNetAt = 0;
    }
  }
  if (restartAt && (int32_t)(now - restartAt) >= 0) {
    ESP.restart();
  }

  PendingOtaWakeOp otaWakeOp = OTA_WAKE_NONE;
  {
    std::lock_guard<std::mutex> lock(g_otaMutex);
    otaWakeOp = g_pendingOtaWakeOp;
    g_pendingOtaWakeOp = OTA_WAKE_NONE;
  }
  if (otaWakeOp == OTA_WAKE_PAUSE) {
    if (!isBoardPowered()) {
      wakeSetDiscovery(false);
    }
  } else if (otaWakeOp == OTA_WAKE_RESTORE) {
    restoreWakeAfterOtaFailure();
  }

  if (hostSync && !isBoardPowered()) {
    Config cfg = getConfigSnapshot();
    if (!cfg.hostAddr.isEmpty()) {
      wakeSetHostAddr(cfg.hostAddr);
    }
  }

  if (action == NET_ACTION_STOP_PORTAL) {
    portalServerStop();
  } else if (action == NET_ACTION_STOP_WIFI) {
    networkWakeStop();
  } else if (action == NET_ACTION_RECONNECT_WIFI) {
    networkWakeStop();
    if (!isBoardPowered()) {
      networkWakeBegin(true);
    }
  }
}

void portalBegin() {
  g_portalSetupMode = true;
  Serial.println("=== BC250 PSU controller : SETUP MODE ===");

  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char apSsid[32];
  snprintf(apSsid, sizeof(apSsid), "%s%02X%02X%02X", AP_SSID_PREFIX, mac[3],
           mac[4], mac[5]);

  bool ok = WiFi.softAP(apSsid); // open network
  // Must be set AFTER softAP().
  WiFi.setTxPower(AP_TX_POWER);
  Serial.printf("[PORTAL] softAP ret=%d ssid='%s' ip=%s txpwr=%d\n", ok, apSsid,
                WiFi.softAPIP().toString().c_str(), WiFi.getTxPower());

  // Start device discovery for the picker only while the host is powered off
  if (!isBoardPowered()) {
    wakeSetDiscovery(true);
  } else {
    wakeSetDiscovery(false);
  }

  portalServerBegin();
  Serial.println("[PORTAL] connect to AP and open http://192.168.4.1");
}
