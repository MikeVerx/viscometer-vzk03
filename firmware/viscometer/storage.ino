/*
 * storage.ino — config.json и data.csv в LittleFS
 * (struct Config объявлена в config.h — порядок вкладок Arduino IDE:
 *  главная вкладка компилируется первой, config.h подключается из неё)
 */

void loadConfig() {
  if (!LittleFS.exists(CFG_PATH)) { saveConfig(); return; }
  File f = LittleFS.open(CFG_PATH, "r");
  if (!f) return;
  JsonDocument d;
  if (deserializeJson(d, f) == DeserializationError::Ok) {
    strlcpy(cfg.wifiSsid, d["wifiSsid"] | "", sizeof(cfg.wifiSsid));
    strlcpy(cfg.wifiPass, d["wifiPass"] | "", sizeof(cfg.wifiPass));
    cfg.scale = d["scale"] | 420.0f;
    cfg.rb = d["rb"] | RB_DEFAULT_MM;
    cfg.rc = d["rc"] | RC_DEFAULT_MM;
    cfg.h  = d["h"]  | H_DEFAULT_MM;
    cfg.targetRpm = d["targetRpm"] | 100.0f;
    cfg.tzOffsetSec = d["tzOffsetSec"] | (3*3600L);
    strlcpy(cfg.telemetryUrl,   d["telemetryUrl"]   | "", sizeof(cfg.telemetryUrl));
    strlcpy(cfg.telemetryToken, d["telemetryToken"] | "", sizeof(cfg.telemetryToken));
    strlcpy(cfg.lastDate, d["lastDate"] | "", sizeof(cfg.lastDate));
    cfg.dailyCounter   = d["dailyCounter"]   | 0;
    cfg.offlineCounter = d["offlineCounter"] | 0;
  }
  f.close();
}

void saveConfig() {
  JsonDocument d;
  d["wifiSsid"] = cfg.wifiSsid;
  d["wifiPass"] = cfg.wifiPass;
  d["scale"] = cfg.scale;
  d["rb"] = cfg.rb; d["rc"] = cfg.rc; d["h"] = cfg.h;
  d["targetRpm"] = cfg.targetRpm;
  d["tzOffsetSec"] = cfg.tzOffsetSec;
  d["telemetryUrl"] = cfg.telemetryUrl;
  d["telemetryToken"] = cfg.telemetryToken;
  d["lastDate"] = cfg.lastDate;
  d["dailyCounter"] = cfg.dailyCounter;
  d["offlineCounter"] = cfg.offlineCounter;
  File f = LittleFS.open(CFG_PATH, "w");
  if (f) { serializeJson(d, f); f.close(); }
}

String dateTimeString() {
  if (!timeValid()) return "--.--.---- --:--:--";
  time_t now = time(nullptr) + cfg.tzOffsetSec;
  struct tm *t = gmtime(&now);
  char buf[20];
  snprintf(buf, sizeof(buf), "%02d.%02d.%04d %02d:%02d:%02d",
           t->tm_mday, t->tm_mon + 1, t->tm_year + 1900, t->tm_hour, t->tm_min, t->tm_sec);
  return String(buf);
}

String makeMeasurementId() {
  char buf[20];
  if (g_staConnected && timeValid()) {
    time_t now = time(nullptr) + cfg.tzOffsetSec;
    struct tm *t = gmtime(&now);
    char today[9];
    snprintf(today, sizeof(today), "%04d%02d%02d", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
    if (strcmp(cfg.lastDate, today) != 0) {
      strlcpy(cfg.lastDate, today, sizeof(cfg.lastDate));
      cfg.dailyCounter = 0;
    }
    cfg.dailyCounter++;
    snprintf(buf, sizeof(buf), "%s-%03d", today, cfg.dailyCounter);
  } else {
    cfg.offlineCounter++;
    snprintf(buf, sizeof(buf), "OFF-%04d", cfg.offlineCounter);
  }
  saveConfig();
  return String(buf);
}

void appendCsvLine(const String& id, const String& dt) {
  bool exists = LittleFS.exists(DATA_PATH);
  File f = LittleFS.open(DATA_PATH, "a");
  if (f) {
    if (!exists) f.println("id,datetime,rpm,shear_rate,shear_stress,viscosity_pa_s,force_g");
    f.printf("%s,%s,%.1f,%.3f,%.3f,%.4f,%.2f\n",
             id.c_str(), dt.c_str(), g_rpmTarget, g_shearRate, g_shearStress,
             g_viscosity, g_forceGrams);
    f.close();
  }
}

void pushHistory(const char* id, const char* dt, float visc, float rpm) {
  int idx = g_histPos % MAX_HIST;
  strlcpy(g_hist[idx].id, id, sizeof(g_hist[idx].id));
  strlcpy(g_hist[idx].dt, dt, sizeof(g_hist[idx].dt));
  g_hist[idx].visc = visc;
  g_hist[idx].rpm  = rpm;
  g_histPos++;
  if (g_histCount < MAX_HIST) g_histCount++;
}

void loadHistoryFromCsv() {
  if (!LittleFS.exists(DATA_PATH)) return;
  File f = LittleFS.open(DATA_PATH, "r");
  if (!f) return;
  f.readStringUntil('\n');   // шапка
  g_histCount = 0; g_histPos = 0;
  while (f.available() && g_histCount < MAX_HIST) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() < 10) continue;
    // поля: id,datetime,rpm,shear_rate,shear_stress,viscosity_pa_s,force_g
    int p1 = line.indexOf(',');
    int p2 = line.indexOf(',', p1 + 1);
    int p5 = line.lastIndexOf(',');              // перед force_g
    int p4 = line.lastIndexOf(',', p5 - 1);    // перед viscosity
    if (p1 < 0 || p2 < 0 || p4 < 0 || p5 < 0) continue;
    strlcpy(g_hist[g_histCount].id, line.substring(0, p1).c_str(), sizeof(g_hist[0].id));
    strlcpy(g_hist[g_histCount].dt, line.substring(p1 + 1, p2).c_str(), sizeof(g_hist[0].dt));
    g_hist[g_histCount].visc = line.substring(p4 + 1, p5).toFloat();
    g_hist[g_histCount].rpm  = line.substring(p2 + 1, line.indexOf(',', p2 + 1)).toFloat();
    g_histCount++;
  }
  g_histPos = g_histCount;
  f.close();
}
