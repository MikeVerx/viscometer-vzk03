/*
 * wifi_mgr.ino — WiFi-логика прибора
 *
 * 1. Прибор ВСЕГДА держит точку доступа ViscoMeter-XXXX / visco1234 (192.168.4.1).
 * 2. Если в config.json есть внешняя сеть — пробуем подключиться (15 с).
 * 3. DNS-хайджек всех запросов на портал выбора WiFi (как в отеле/кафе).
 * 4. После подключения: NTP, промеры получают номера по дате (20261130-001 и т.д.).
 */

bool timeValid() { return time(nullptr) > 1609459200; }

String apName() {
  uint32_t id = (uint32_t)(ESP.getEfuseMac() & 0xFFFF);
  return "ViscoMeter-" + String(id, HEX);
}

void startNtp() {
  configTime(cfg.tzOffsetSec, 0, NTP_SERVER, "time.nist.gov");
  uint32_t t0 = millis();
  while (millis() - t0 < 6000) {
    if (timeValid()) { g_timeSynced = true; break; }
    delay(250);
  }
  Serial.println(g_timeSynced ? F("NTP: время синхронизировано") : F("NTP: нет ответа"));
}

void wifiInit() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(IPAddress(192,168,4,1), IPAddress(192,168,4,1), IPAddress(255,255,255,0));
  WiFi.softAP(apName(), AP_PASSWORD);
  delay(300);
  dnsServer.start(53, "*", WiFi.softAPIP());

  g_staConnected = false;
  g_apActive = true;

  if (strlen(cfg.wifiSsid) > 0) {
    Serial.print(F("Подключение к ")); Serial.println(cfg.wifiSsid);
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(apName(), AP_PASSWORD);   // повторно: mode() сбрасывает AP
    WiFi.begin(cfg.wifiSsid, cfg.wifiPass);
    uint32_t t0 = millis();
    while (millis() - t0 < WIFI_TIMEOUT_MS) {
      if (WiFi.status() == WL_CONNECTED) break;
      delay(250);
    }
    g_staConnected = (WiFi.status() == WL_CONNECTED);
    Serial.println(g_staConnected ? String("Подключено, IP ") + WiFi.localIP().toString()
                                  : String(F("Не удалось, работаем в режиме AP")));
  }
  if (g_staConnected) startNtp();
}

// Попытка подключения из веб-портала. Возвращает true при успехе.
bool wifiConnect(const String& ssid, const String& pass) {
  WiFi.disconnect();
  delay(200);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apName(), AP_PASSWORD);
  WiFi.begin(ssid.c_str(), pass.c_str());
  uint32_t t0 = millis();
  while (millis() - t0 < 15000) {
    if (WiFi.status() == WL_CONNECTED) break;
    delay(250);
  }
  if (WiFi.status() == WL_CONNECTED) {
    strlcpy(cfg.wifiSsid, ssid.c_str(), sizeof(cfg.wifiSsid));
    strlcpy(cfg.wifiPass, pass.c_str(), sizeof(cfg.wifiPass));
    saveConfig();
    g_staConnected = true;
    g_bannerDismissed = true;
    startNtp();
    return true;
  }
  return false;
}

void wifiForget() {
  memset(cfg.wifiSsid, 0, sizeof(cfg.wifiSsid));
  memset(cfg.wifiPass, 0, sizeof(cfg.wifiPass));
  saveConfig();
  WiFi.disconnect(true);
  g_staConnected = false;
}

String wifiStatusText() {
  if (g_staConnected) return "подключено к «" + WiFi.SSID() + "», IP " + WiFi.localIP().toString();
  return "не подключено (работает точка доступа " + apName() + ")";
}
