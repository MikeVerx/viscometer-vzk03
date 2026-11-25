/*
 * ViscoMeter LC-RV — ВЗК.03+
 * ESP32 DevKit, Arduino IDE
 * 
 * Без тахометра, без нагревателя.
 * Ротор + подъём на TMC2209 через адаптеры Keyes.
 * Пины только правый ряд + кнопки/концевик слева.
 */

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <HX711.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <time.h>
#include "config.h"

// --- объекты ---
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
WebServer        server(80);
DNSServer        dnsServer;
HX711            scale;
OneWire          oneWire(ONE_WIRE_BUS);
DallasTemperature tempSensors(&oneWire);

// --- глобальное состояние ---
float g_forceGrams    = 0.0f;
float g_temperature   = NAN;
float g_rpmTarget     = 100.0f;
float g_shearRate     = 0.0f;
float g_shearStress   = 0.0f;
float g_viscosity     = 0.0f;

bool  g_motorOn       = false;
bool  g_stable        = false;
bool  g_liftUp        = false;
bool  g_liftDown      = false;
bool  g_bannerDismissed = false;
bool  g_staConnected  = false;
bool  g_apActive      = false;

unsigned long g_lastMeasureSave = 0;
unsigned long g_lastTelemetry = 0;

// --- структура конфига ---
struct Config {
  char     wifiSsid[33] = "";
  char     wifiPass[65] = "";
  float    scale = 420.0f;
  float    rb = RB_DEFAULT_MM;
  float    rc = RC_DEFAULT_MM;
  float    h  = H_DEFAULT_MM;
  float    targetRpm = 100.0f;
  long     tzOffsetSec = 3 * 3600L;
  char     telemetryUrl[128] = "";
  char     telemetryToken[64] = "";
  char     lastDate[9] = "";
  uint16_t dailyCounter = 0;
  uint16_t offlineCounter = 0;
};
Config cfg;

struct Hist { char id[20]; char dt[20]; float visc; float rpm; };
Hist g_hist[MAX_HIST];
int g_histCount = 0;
int g_histPos = 0;

// --- прототипы ---
void setupPins();
void setupMotor();
void setupSensors();
void setupDisplay();
void setupStorage();
void setupWiFi();
void setupWeb();
void loadConfig();
void saveConfig();
String generateId();
void saveMeasurement();
void loadHistory();
void sendTelemetryMeasurement(const String& id, const String& dt);
void computeRheology();
void loopSensors();
void loopMotor();
void loopButtons();
void loopDisplay();
void loopWiFi();
void loopWeb();
void loopTelemetry();

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== ViscoMeter LC-RV " FW_VERSION " ===");

  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS fail!");
  }

  setupPins();
  setupMotor();
  setupSensors();
  setupDisplay();
  setupStorage();
  setupWiFi();
  setupWeb();

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println(F("ViscoMeter LC-RV"));
  display.println(F(FW_VERSION));
  display.println(F("Init OK"));
  display.display();
  delay(800);
}

void loop() {
  dnsServer.processNextRequest();
  server.handleClient();
  loopButtons();
  loopSensors();
  loopMotor();
  loopDisplay();
  loopWiFi();
  loopTelemetry();
  delay(10);
}

// ==================== SETUP ====================

void setupPins() {
  // Ротор
  pinMode(ROTOR_STEP_PIN, OUTPUT);
  pinMode(ROTOR_DIR_PIN,  OUTPUT);
  pinMode(ROTOR_ENABLE_PIN, OUTPUT);
  
  // Подъём
  pinMode(LIFT_STEP_PIN,  OUTPUT);
  pinMode(LIFT_DIR_PIN,   OUTPUT);
  pinMode(LIFT_ENABLE_PIN, OUTPUT);

  // Концевик
  pinMode(LIFT_ENDSTOP_PIN, INPUT_PULLUP);

  // Кнопки
  pinMode(BTN_UP,   INPUT_PULLUP);
  pinMode(BTN_DOWN, INPUT_PULLUP);
  pinMode(BTN_OK,   INPUT_PULLUP);
  pinMode(BTN_BACK, INPUT_PULLUP);

  // Сразу выключаем моторы (HIGH = выключено для TMC2209)
  digitalWrite(ROTOR_ENABLE_PIN, HIGH);
  digitalWrite(LIFT_ENABLE_PIN, HIGH);
}

void setupMotor() {
  ledcSetup(PWM_CHANNEL, PWM_FREQ, PWM_RES);
  ledcAttachPin(ROTOR_STEP_PIN, PWM_CHANNEL);
  ledcWrite(PWM_CHANNEL, 0);
}

void setupSensors() {
  scale.begin(HX711_DT, HX711_SCK);
  scale.set_scale(cfg.scale);
  scale.tare();
  tempSensors.begin();
  tempSensors.setResolution(12);
}

void setupDisplay() {
  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED fail");
  }
  display.clearDisplay();
  display.display();
}

void setupStorage() {
  loadConfig();
  loadHistory();
}

void setupWiFi() {
  WiFi.mode(WIFI_AP_STA);
  String apName = "ViscoMeter-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  WiFi.softAP(apName.c_str(), AP_PASSWORD);
  g_apActive = true;
  dnsServer.start(53, "*", WiFi.softAPIP());
  if (strlen(cfg.wifiSsid) > 0) {
    WiFi.begin(cfg.wifiSsid, cfg.wifiPass);
  }
}

// ==================== STORAGE ====================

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
    strlcpy(cfg.telemetryUrl, d["telemetryUrl"] | "", sizeof(cfg.telemetryUrl));
    strlcpy(cfg.telemetryToken, d["telemetryToken"] | "", sizeof(cfg.telemetryToken));
    strlcpy(cfg.lastDate, d["lastDate"] | "", sizeof(cfg.lastDate));
    cfg.dailyCounter = d["dailyCounter"] | 0;
    cfg.offlineCounter = d["offlineCounter"] | 0;
  }
  f.close();
  g_rpmTarget = cfg.targetRpm;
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

String generateId() {
  char buf[20];
  if (g_staConnected && time(nullptr) > 1609459200) {
    time_t now = time(nullptr) + cfg.tzOffsetSec;
    struct tm *t = gmtime(&now);
    char today[9];
    snprintf(today, sizeof(today), "%04d%02d%02d", t->tm_year+1900, t->tm_mon+1, t->tm_mday);
    if (strcmp(cfg.lastDate, today) != 0) {
      strlcpy(cfg.lastDate, today, sizeof(cfg.lastDate));
      cfg.dailyCounter = 0;
    }
    cfg.dailyCounter++;
    snprintf(buf, sizeof(buf), "%s-%04d", today, cfg.dailyCounter);
  } else {
    cfg.offlineCounter++;
    snprintf(buf, sizeof(buf), "OFF-%04d", cfg.offlineCounter);
  }
  saveConfig();
  return String(buf);
}

void saveMeasurement() {
  String id = generateId();
  char dt[20];
  time_t now = time(nullptr) + cfg.tzOffsetSec;
  struct tm *t = gmtime(&now);
  if (g_staConnected && now > 1609459200)
    snprintf(dt, sizeof(dt), "%02d.%02d.%04d %02d:%02d:%02d",
             t->tm_mday, t->tm_mon+1, t->tm_year+1900, t->tm_hour, t->tm_min, t->tm_sec);
  else
    strlcpy(dt, "--.--.---- --:--:--", sizeof(dt));

  bool exists = LittleFS.exists(DATA_PATH);
  File f = LittleFS.open(DATA_PATH, "a");
  if (f) {
    if (!exists) f.println("id,datetime,rpm,shear_rate,shear_stress,viscosity_pa_s,temp_c,force_g");
    f.printf("%s,%s,%.1f,%.3f,%.3f,%.4f,%.2f,%.2f\n",
             id.c_str(), dt, g_rpmTarget, g_shearRate, g_shearStress,
             g_viscosity, g_temperature, g_forceGrams);
    f.close();
  }

  int idx = g_histPos % MAX_HIST;
  strlcpy(g_hist[idx].id, id.c_str(), sizeof(g_hist[idx].id));
  strlcpy(g_hist[idx].dt, dt, sizeof(g_hist[idx].dt));
  g_hist[idx].visc = g_viscosity;
  g_hist[idx].rpm = g_rpmTarget;
  g_histPos++;
  if (g_histCount < MAX_HIST) g_histCount++;

  sendTelemetryMeasurement(id, String(dt));
}

void loadHistory() {
  if (!LittleFS.exists(DATA_PATH)) return;
  File f = LittleFS.open(DATA_PATH, "r");
  if (!f) return;
  String header = f.readStringUntil('\n');
  g_histCount = 0; g_histPos = 0;
  while (f.available() && g_histCount < MAX_HIST) {
    String line = f.readStringUntil('\n');
    if (line.length() < 10) continue;
    int p1 = line.indexOf(',');
    int p2 = line.indexOf(',', p1+1);
    int p6 = line.lastIndexOf(',');
    int p5 = line.lastIndexOf(',', p6-1);
    strlcpy(g_hist[g_histCount].id, line.substring(0, p1).c_str(), sizeof(g_hist[0].id));
    strlcpy(g_hist[g_histCount].dt, line.substring(p1+1, p2).c_str(), sizeof(g_hist[0].dt));
    g_hist[g_histCount].visc = line.substring(p5+1, p6).toFloat();
    g_hist[g_histCount].rpm  = line.substring(p2+1, line.indexOf(',', p2+1)).toFloat();
    g_histCount++;
  }
  g_histPos = g_histCount;
  f.close();
}