/*
 * ViscoMeter VZK03+ — низкостоимостный ротационный вискозиметр
 * Контроллер: ESP32 DevKit (Arduino IDE, ядро ESP32 3.x)
 * Основано на: J. Chem. Educ. 2025, 102, 1138−1145 (LC-RV)
 *
 * Состав проекта (вкладки Arduino IDE):
 *   viscometer.ino  — setup/loop, моторы, глобальное состояние, хранение
 *   config.h        — пины, геометрия, константы, struct Config
 *   measure.ino     — датчик силы и расчёт реологии
 *   ui.ino          — OLED-экран и 4 кнопки
 *   web.ino         — веб-интерфейс и REST API
 *   wifi_mgr.ino    — WiFi, точка доступа, NTP
 *   telemetry.ino   — HTTP POST JSON на внешний ресурс (опционально)
 *
 * Библиотеки (Менеджер библиотек Arduino IDE):
 *   Adafruit SSD1306 (+ Adafruit GFX), HX711 (bogde), ArduinoJson (v7)
 *
 * БЕЗ тахометра, БЕЗ термодатчика: ротор + подъём + тензодатчик + OLED.
 */

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <HX711.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <time.h>
#include "config.h"

// ----------------------------- ОБЪЕКТЫ ----------------------------------------
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
WebServer        server(80);
DNSServer        dnsServer;
HX711            scale;

// ----------------------------- СОСТОЯНИЕ --------------------------------------
float   g_forceGrams = 0.0f;
float   g_shearRate = 0.0f;        // 1/с
float   g_shearStress = 0.0f;      // Па
float   g_viscosity = 0.0f;        // Па·с
float   g_rpmTarget = 100.0f;

bool    g_motorOn = false;
bool    g_stable = false;
bool    g_liftUp = false;
bool    g_liftDown = false;
bool    g_bannerDismissed = false;
bool    g_staConnected = false;
bool    g_apActive = false;
bool    g_timeSynced = false;

String  g_lastMeasurementId = "-";
uint32_t g_lastSensorMs = 0;
uint32_t g_lastDisplayMs = 0;
uint32_t g_lastTelemetryMs = 0;
float   g_lastRotorPps = -1.0f;    // частота STEP ротора (не перенастраивать без нужды)

// история промеров
struct Hist { char id[20]; char dt[20]; float visc; float rpm; };
Hist    g_hist[MAX_HIST];
int     g_histCount = 0;
int     g_histPos = 0;

// ----------------------------- ПРОТОТИПЫ ---------------------------------------
void loadConfig();
void saveConfig();
void loadHistoryFromCsv();
void appendCsvLine(const String& id, const String& dt);
void pushHistory(const char* id, const char* dt, float visc, float rpm);
String makeMeasurementId();
String dateTimeString();
bool   timeValid();
void readSensors();
void computeRheology();
void rotorUpdate();
void liftUpdate();
void handleButtons();
void drawScreen();
void wifiInit();
void startNtp();
String apName();
String wifiStatusText();
void webInit();
void sendTelemetryLive();
void sendTelemetryMeasurement(const String& id, const String& dt);
void saveMeasurement();

// ----------------------------- SETUP ------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println(F("=== ViscoMeter VZK03+ ==="));

  // кнопки
  pinMode(BTN_OK,   INPUT_PULLUP);
  pinMode(BTN_UP,   INPUT_PULLUP);
  pinMode(BTN_DOWN, INPUT_PULLUP);
  pinMode(BTN_BACK, INPUT_PULLUP);
  // концевик
  pinMode(LIFT_ENDSTOP_PIN, INPUT_PULLUP);
  // моторы — сразу выключены
  pinMode(ROTOR_STEP_PIN, OUTPUT);
  pinMode(ROTOR_DIR_PIN,  OUTPUT);
  pinMode(ROTOR_ENABLE_PIN, OUTPUT);
  pinMode(LIFT_STEP_PIN,  OUTPUT);
  pinMode(LIFT_DIR_PIN,   OUTPUT);
  pinMode(LIFT_ENABLE_PIN, OUTPUT);
  digitalWrite(ROTOR_ENABLE_PIN, HIGH);  // TMC2209: HIGH = выключено
  digitalWrite(LIFT_ENABLE_PIN, HIGH);
  digitalWrite(ROTOR_DIR_PIN, LOW);

  // OLED
  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("OLED не найден — проверь SDA=21/SCL=22"));
  }
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println(F("ViscoMeter VZK03+"));
  display.println(F("Загрузка..."));
  display.display();

  LittleFS.begin(true);
  loadConfig();
  g_rpmTarget = cfg.targetRpm;

  scale.begin(HX711_DT, HX711_SCK);
  scale.set_scale(cfg.scale);
  scale.tare(20);

  wifiInit();
  webInit();
  loadHistoryFromCsv();

  Serial.println(F("Готов. IP точки доступа: 192.168.4.1"));
}

// ----------------------------- LOOP -------------------------------------------
void loop() {
  server.handleClient();
  dnsServer.processNextRequest();

  uint32_t now = millis();

  // сенсоры, раз в 300 мс
  if (now - g_lastSensorMs >= 300) {
    g_lastSensorMs = now;
    readSensors();
  }

  rotorUpdate();
  liftUpdate();
  handleButtons();

  // экран, раз в 500 мс
  if (now - g_lastDisplayMs >= 500) {
    g_lastDisplayMs = now;
    drawScreen();
  }

  // live-телеметрия, раз в 60 с
  if (now - g_lastTelemetryMs >= 60000) {
    g_lastTelemetryMs = now;
    sendTelemetryLive();
  }
}

// ----------------------------- РОТОР ------------------------------------------
// STEP генерируется аппаратным PWM (LEDC) ядра 3.x:
//   ledcAttach(pin, freq, res) — вместо старых ledcSetup/ledcAttachPin
//   ledcWrite(pin, duty)       — вместо ledcWrite(channel, duty)
void rotorUpdate() {
  float pps = g_rpmTarget * PULSES_PER_REV / 60.0f;  // импульсов/с на STEP
  if (g_motorOn && pps > 0) {
    digitalWrite(ROTOR_ENABLE_PIN, LOW);               // EN активен LOW
    if (fabsf(pps - g_lastRotorPps) > 0.5f) {          // перенастройка только при смене скорости
      ledcAttach(ROTOR_STEP_PIN, (uint32_t)(pps + 0.5f), PWM_RES);
      g_lastRotorPps = pps;
    }
    ledcWrite(ROTOR_STEP_PIN, 128);                    // меандр 50%
  } else {
    ledcWrite(ROTOR_STEP_PIN, 0);
    digitalWrite(ROTOR_ENABLE_PIN, HIGH);
    g_lastRotorPps = -1.0f;
  }
}

void setMotor(bool on) {
  g_motorOn = on;
  g_stable = false;
  rotorUpdate();
}

void setTargetRpm(float rpm) {
  if (rpm < 5.0f)  rpm = 5.0f;
  if (rpm > 400.0f) rpm = 400.0f;
  g_rpmTarget = rpm;
  cfg.targetRpm = rpm;
  saveConfig();
  rotorUpdate();
}

// ----------------------------- ПОДЪЁМ -----------------------------------------
void liftUpdate() {
  static unsigned long lastLiftStep = 0;
  if (g_liftUp && !g_liftDown) {
    if (digitalRead(LIFT_ENDSTOP_PIN) == HIGH) {   // концевик не нажат
      digitalWrite(LIFT_ENABLE_PIN, LOW);
      digitalWrite(LIFT_DIR_PIN, HIGH);
      if (micros() - lastLiftStep >= 500) {          // 500 мкс = 1000 шаг/с
        lastLiftStep = micros();
        digitalWrite(LIFT_STEP_PIN, HIGH);
        delayMicroseconds(10);
        digitalWrite(LIFT_STEP_PIN, LOW);
      }
    } else {                                         // концевик сработал — стоп
      g_liftUp = false;
      digitalWrite(LIFT_ENABLE_PIN, HIGH);
    }
  } else if (g_liftDown && !g_liftUp) {
    digitalWrite(LIFT_ENABLE_PIN, LOW);
    digitalWrite(LIFT_DIR_PIN, LOW);
    if (micros() - lastLiftStep >= 500) {
      lastLiftStep = micros();
      digitalWrite(LIFT_STEP_PIN, HIGH);
      delayMicroseconds(10);
      digitalWrite(LIFT_STEP_PIN, LOW);
    }
  } else {
    digitalWrite(LIFT_ENABLE_PIN, HIGH);
  }
}

// ----------------------------- ПРОМЕР -------------------------------------------
void saveMeasurement() {
  String id = makeMeasurementId();
  String dt = dateTimeString();
  g_lastMeasurementId = id;
  appendCsvLine(id, dt);
  pushHistory(id.c_str(), dt.c_str(), g_viscosity, g_rpmTarget);
  sendTelemetryMeasurement(id, dt);
  Serial.println("Промер " + id + " сохранён, вязкость " + String(g_viscosity, 5) + " Pa.s");
}
