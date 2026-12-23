#include "network_wake.h"

#include "board.h"
#include "config.h"
#include "portal.h"
#include "version.h"
#include <ESPmDNS.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_mac.h>
#include <esp_wifi.h>

static WiFiUDP udpPort9;
static WiFiUDP udpPort7;
static bool udpStarted = false;
static bool g_mdnsStarted = false;
static bool g_networkActive = false;
static uint8_t g_cachedTargetMac[6] = {0};
static bool g_cachedTargetMacValid = false;

static volatile bool g_wolSeenEver = false;
static volatile unsigned long g_wolLastSeen = 0;

static unsigned long g_lastReconnectCheck = 0;
static const unsigned long RECONNECT_INTERVAL_MS = 10000;
static bool g_wasConnected = false;

static uint8_t g_defaultMac[6] = {0};
static bool g_defaultMacCached = false;

static void cacheDefaultMac() {
  if (!g_defaultMacCached) {
    esp_read_mac(g_defaultMac, ESP_MAC_WIFI_STA);
    g_defaultMacCached = true;
    Serial.printf(
        "[WOL ] Factory ESP32 STA MAC: %02x:%02x:%02x:%02x:%02x:%02x\n",
        g_defaultMac[0], g_defaultMac[1], g_defaultMac[2], g_defaultMac[3],
        g_defaultMac[4], g_defaultMac[5]);
  }
}

static bool parseMac(const String &str, uint8_t mac[6]) {
  int values[6];
  if (sscanf(str.c_str(), "%x:%x:%x:%x:%x:%x", &values[0], &values[1],
             &values[2], &values[3], &values[4], &values[5]) != 6) {
    if (sscanf(str.c_str(), "%x-%x-%x-%x-%x-%x", &values[0], &values[1],
               &values[2], &values[3], &values[4], &values[5]) != 6) {
      return false;
    }
  }
  for (int i = 0; i < 6; i++) {
    mac[i] = (uint8_t)values[i];
  }
  return true;
}

static bool checkMagicPacket(WiFiUDP &udp, const uint8_t targetMac[6]) {
  int packetSize = udp.parsePacket();
  if (packetSize < 102)
    return false;

  uint8_t buf[128];
  int readLen = udp.read(buf, sizeof(buf));
  if (readLen < 102)
    return false;

  // Header must be 6 bytes of 0xFF
  for (int i = 0; i < 6; i++) {
    if (buf[i] != 0xFF)
      return false;
  }

  // Followed by 16 repetitions of the target MAC
  for (int rep = 0; rep < 16; rep++) {
    if (memcmp(buf + 6 + (rep * 6), targetMac, 6) != 0) {
      return false;
    }
  }

  return true;
}

static void startUdpListeners() {
  if (udpStarted)
    return;
  udpPort9.begin(9);
  udpPort7.begin(7);
  udpStarted = true;
  Serial.println("[WOL ] UDP listeners started on ports 9 and 7");
}

static void stopUdpListeners() {
  if (!udpStarted)
    return;
  udpPort9.stop();
  udpPort7.stop();
  udpStarted = false;
  Serial.println("[WOL ] UDP listeners stopped");
}

static void stopMdns() {
  if (!g_mdnsStarted)
    return;
  MDNS.end();
  g_mdnsStarted = false;
  Serial.println("[MDNS] Responder stopped");
}

static void startMdns() {
  stopMdns();
  Config cfg = getConfigSnapshot();
  const char *host =
      cfg.hostname.isEmpty() ? "bc-awake" : cfg.hostname.c_str();
  if (MDNS.begin(host)) {
    if (!MDNS.addService("http", "tcp", 80)) {
      Serial.println("[MDNS] Warning: failed to register _http._tcp service");
    }
    g_mdnsStarted = true;
    Serial.printf("[MDNS] Responding at http://%s.local\n", host);
  } else {
    MDNS.end();
    Serial.printf("[MDNS] Warning: failed to start responder for '%s.local'\n",
                  host);
  }
}

void networkWakeStopMdns() { stopMdns(); }

void networkWakeStop() {
  g_networkActive = false;
  g_cachedTargetMacValid = false;
  stopMdns();
  if (!isPortalSetupMode()) {
    portalServerStop();
  }
  stopUdpListeners();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  g_wasConnected = false;
  Serial.println("[WOL ] Wi-Fi station stopped and radio powered off");
}

bool networkWakeBegin(bool isOff) {
  stopMdns();
  cacheDefaultMac();
  Config cfg = getConfigSnapshot();

  if (!cfg.wolEnabled) {
    Serial.println("[WOL ] Network wake disabled; Wi-Fi station off");
    g_networkActive = false;
    g_cachedTargetMacValid = false;
    WiFi.mode(WIFI_OFF);
    return false;
  }

  if (cfg.wifiSsid.isEmpty()) {
    Serial.println("[WOL ] Network wake enabled but no Wi-Fi SSID configured");
    g_networkActive = false;
    g_cachedTargetMacValid = false;
    WiFi.mode(WIFI_OFF);
    return false;
  }

  g_networkActive = true;
  g_cachedTargetMacValid = parseMac(cfg.bc250Mac, g_cachedTargetMac);
  WiFi.mode(WIFI_STA);
  esp_wifi_set_max_tx_power((int8_t)AP_TX_POWER);
  WiFi.setAutoReconnect(true);
  const char *host =
      cfg.hostname.isEmpty() ? "bc-awake" : cfg.hostname.c_str();
  WiFi.setHostname(host);

  uint8_t targetMac[6];
  memcpy(targetMac, g_defaultMac, 6);
  if (isOff && !cfg.bc250Mac.isEmpty() && g_cachedTargetMacValid) {
    memcpy(targetMac, g_cachedTargetMac, 6);
    Serial.printf("[WOL ] Adopting Wi-Fi dongle MAC for STATE_OFF: %s\n",
                  cfg.bc250Mac.c_str());
  } else {
    Serial.printf(
        "[WOL ] Using factory ESP32 MAC: %02x:%02x:%02x:%02x:%02x:%02x\n",
        g_defaultMac[0], g_defaultMac[1], g_defaultMac[2], g_defaultMac[3],
        g_defaultMac[4], g_defaultMac[5]);
  }

  esp_err_t err = esp_wifi_set_mac(WIFI_IF_STA, targetMac);
  if (err != ESP_OK) {
    Serial.printf("[WOL ] esp_wifi_set_mac failed: %d\n", err);
  }

  Serial.printf("[WOL ] Initializing Wi-Fi station: SSID='%s'%s\n",
                cfg.wifiSsid.c_str(),
                cfg.wifiPassword.isEmpty() ? " (open network)" : "");

  if (cfg.wifiPassword.isEmpty()) {
    WiFi.begin(cfg.wifiSsid.c_str());
  } else {
    WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str());
  }
  WiFi.setTxPower(AP_TX_POWER);

  g_wasConnected = false;
  return true;
}

void networkWakeLoop() {
  if (!g_networkActive) {
    return;
  }

  unsigned long now = millis();
  bool connected = (WiFi.status() == WL_CONNECTED);

  if (connected && !g_wasConnected) {
    g_wasConnected = true;
    String ip = WiFi.localIP().toString();
    Serial.printf("[WOL ] Wi-Fi connected! IP: %s\n", ip.c_str());
    startUdpListeners();
    if (!isPortalSetupMode() && isStandbyPortalEnabled()) {
      portalServerBegin();
      startMdns();
      Serial.printf("[PORTAL] standby portal reachable at http://%s\n",
                    ip.c_str());
    }
  } else if (!connected && g_wasConnected) {
    g_wasConnected = false;
    Serial.println("[WOL ] Wi-Fi disconnected");
    stopMdns();
    if (!isPortalSetupMode()) {
      portalServerStop();
    }
    stopUdpListeners();
  }

  if (!connected) {
    if (now - g_lastReconnectCheck >= RECONNECT_INTERVAL_MS) {
      g_lastReconnectCheck = now;
      if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[WOL ] Attempting non-blocking Wi-Fi reconnect...");
        WiFi.reconnect();
      }
    }
    return;
  }

  if (!udpStarted) {
    startUdpListeners();
  }

  if (!g_cachedTargetMacValid) {
    return;
  }

  if (checkMagicPacket(udpPort9, g_cachedTargetMac) ||
      checkMagicPacket(udpPort7, g_cachedTargetMac)) {
    Serial.println("[WOL ] Valid Magic Packet received for BC250!");
    g_wolLastSeen = now;
    g_wolSeenEver = true;
  }
}

bool networkWakeSeen(unsigned long *lastSeenMs) {
  if (lastSeenMs)
    *lastSeenMs = g_wolLastSeen;
  if (g_wolSeenEver) {
    g_wolSeenEver = false;
    return true;
  }
  return false;
}

bool networkWakeIsConnected() { return (WiFi.status() == WL_CONNECTED); }

String networkWakeIp() {
  if (WiFi.status() == WL_CONNECTED) {
    return WiFi.localIP().toString();
  }
  return "";
}
