#include "wifi_link.h"
#include <WiFi.h>
#include <WiFiManager.h>
#include <atomic>
#include <esp_wifi.h>
#include <ping/ping_sock.h>

static const char* const AP_NAME = "Radio-ESP32";
static const char* const AP_PASS = "radio1234";  // hasło sieci do konfiguracji, pokazywane na ekranie

static constexpr uint32_t RETRY_MS = 15000;      // co tyle ponawiamy od zera, gdy samo nie wróci
static constexpr uint32_t FIRST_RETRY_MS = 10000; // tyle czasu ma wbudowane ponawianie; wcześniejsze disconnect() je przerywa
static constexpr uint32_t KICKED_RETRY_MS = 300;  // po rozłączeniu przez router
static constexpr uint8_t PING_FAILS = 2;          // tyle kolejnych serii pingów bez odpowiedzi = połączenie martwe

static std::atomic<bool> hasIp{false}, regained{false}, kicked{false};
static bool started = false;
static uint32_t retryAt = 0;  // 0 = połączone
static std::atomic<bool> pinging{false}, routerDead{false};

// Rozłączenia z woli routera (np. przy próbie przeniesienia na 5 GHz), których wbudowane ponawianie nie obsługuje
static bool kickedByRouter(uint8_t reason) {
  return reason == WIFI_REASON_AP_INITIATED || reason == WIFI_REASON_BSS_TRANSITION_DISASSOC;
}

static void onEvent(arduino_event_id_t e, arduino_event_info_t i) {
  if (e == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
    Serial.printf("[%lu] Wi-Fi: polaczono z %s, kanal %d, RSSI %d dBm\n", millis(), WiFi.BSSIDstr().c_str(),
                  WiFi.channel(), (int)WiFi.RSSI());
    // Ustawienia przepadają przy ponownym starcie interfejsu, więc za każdym razem od nowa
    esp_wifi_set_ps(WIFI_PS_NONE);                   // bez usypiania między pakietami
    esp_wifi_set_inactive_time(WIFI_IF_STA, 30);     // chwilowy zanik sygnału to jeszcze nie rozłączenie (domyślnie 6 s)
    if (!hasIp.exchange(true)) regained = true;
  } else if (e == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    const auto& d = i.wifi_sta_disconnected;
    // Szybko tylko raz po działającym połączeniu; gdy router dalej odmawia, obowiązuje zwykły odstęp
    if (hasIp.exchange(false) && kickedByRouter(d.reason)) kicked = true;
    Serial.printf("[%lu] Wi-Fi: rozlaczono od %02X:%02X:%02X:%02X:%02X:%02X, powod %d %s, RSSI %d dBm\n", millis(),
                  d.bssid[0], d.bssid[1], d.bssid[2], d.bssid[3], d.bssid[4], d.bssid[5], d.reason,
                  WiFi.disconnectReasonName((wifi_err_reason_t)d.reason), d.rssi);
  } else if (e == ARDUINO_EVENT_WIFI_STA_LOST_IP) {
    hasIp = false;
    Serial.printf("[%lu] Wi-Fi: utrata adresu IP\n", millis());
  }
}

void wifiConnect(bool forcePortal, MessageFn show) {
  WiFi.onEvent(onEvent);
  WiFi.mode(WIFI_STA);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);  // najsilniejszy nadajnik, a nie pierwszy znaleziony
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.setAutoReconnect(true);
  // Kanał 20 MHz: mniej podatny na zakłócenia niż 40 MHz, a radiu w zupełności wystarcza
  esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);

  WiFiManager wm;
  wm.setDebugOutput(false);
  wm.setConnectTimeout(20);
  if (wm.getWiFiIsSaved()) {  // router po zaniku prądu wstaje dłużej niż radio
    wm.setConnectRetries(4);
    wm.setConfigPortalTimeout(180);
  }
  wm.setAPCallback([show](WiFiManager*) {
    static const String net = String("1. Połącz telefon z siecią ") + AP_NAME, pass = String("    hasło: ") + AP_PASS;
    show("Konfiguracja Wi-Fi", {net.c_str(), pass.c_str(), "2. Otwórz w przeglądarce 192.168.4.1",
                                "3. Configure WiFi: wybierz sieć i wpisz hasło"});
    Serial.printf("Wi-Fi: portal konfiguracji, siec %s\n", AP_NAME);
  });
  show("Radio internetowe", {"Łączę z Wi-Fi…"});
  if (!(forcePortal ? wm.startConfigPortal(AP_NAME, AP_PASS) : wm.autoConnect(AP_NAME, AP_PASS))) {
    show("Brak połączenia z Wi-Fi", {"Uruchamiam ponownie…"});
    delay(2000);
    ESP.restart();
  }
  regained = false;
  started = true;
}

// Wynik pingowania; w zadaniu esp_ping
static void onPingEnd(esp_ping_handle_t h, void*) {
  uint32_t sent = 0, got = 0;
  esp_ping_get_profile(h, ESP_PING_PROF_REQUEST, &sent, sizeof(sent));
  esp_ping_get_profile(h, ESP_PING_PROF_REPLY, &got, sizeof(got));
  Serial.printf("[%lu] Wi-Fi: router odpowiedzial na %lu z %lu pingow, RSSI %d dBm\n", millis(), (unsigned long)got,
                (unsigned long)sent, WiFi.RSSI());
  static uint8_t fails = 0;
  fails = got ? 0 : fails + 1;
  if (fails >= PING_FAILS) {  // jedna seria bez odpowiedzi bywa też winą routera, nie łącza
    fails = 0;
    routerDead = true;
  }
  esp_ping_delete_session(h);
  pinging = false;
}

void wifiCheck() {
  static uint32_t last = 0;
  if (!hasIp || pinging || (last && millis() - last < 30000)) return;
  last = millis() | 1;
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  cfg.count = 4;
  cfg.interval_ms = 500;
  cfg.timeout_ms = 1000;
  const IPAddress gw = WiFi.gatewayIP();
  IP_ADDR4(&cfg.target_addr, gw[0], gw[1], gw[2], gw[3]);
  esp_ping_callbacks_t cb = {};
  cb.on_ping_end = onPingEnd;
  esp_ping_handle_t h;
  if (esp_ping_new_session(&cfg, &cb, &h) != ESP_OK) return;
  pinging = true;
  esp_ping_start(h);
}

bool wifiPoll() {
  if (!started) return false;
  if (routerDead.exchange(false) && hasIp) {
    Serial.printf("[%lu] Wi-Fi: polaczenie martwe, lacze od nowa\n", millis());
    WiFi.disconnect();
    WiFi.begin();
  }
  if (hasIp) {
    retryAt = 0;
    kicked = false;
    return regained.exchange(false);
  }
  if (kicked.exchange(false)) retryAt = (millis() + KICKED_RETRY_MS) | 1;
  if (!retryAt) retryAt = millis() + FIRST_RETRY_MS;  // najpierw szansa dla wbudowanego ponawiania
  if ((int32_t)(millis() - retryAt) >= 0) {
    Serial.printf("[%lu] Wi-Fi: lacze od nowa\n", millis());
    retryAt = millis() + RETRY_MS;
    WiFi.disconnect();
    WiFi.begin();  // sieć i hasło zapisane w płytce
  }
  return false;
}

bool wifiOnline() { return hasIp; }

int wifiRssi() { return hasIp ? WiFi.RSSI() : 0; }

int wifiBars() {
  if (!hasIp) return 0;
  const int r = WiFi.RSSI();
  return r > -55 ? 4 : r > -65 ? 3 : r > -75 ? 2 : 1;
}
