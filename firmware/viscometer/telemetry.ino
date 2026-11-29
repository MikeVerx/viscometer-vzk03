/*
 * telemetry.ino — отправка данных на внешний ресурс (HTTP POST JSON)
 * Если URL в настройках пуст — отправка выключена (полностью офлайн).
 */

void sendTelemetryJson(JsonDocument& doc) {
  if (!g_staConnected || strlen(cfg.telemetryUrl) == 0) return;
  HTTPClient http;
  http.setTimeout(4000);
  if (!http.begin(cfg.telemetryUrl)) return;
  http.addHeader("Content-Type", "application/json");
  if (strlen(cfg.telemetryToken) > 0) {
    http.addHeader("Authorization", String("Bearer ") + cfg.telemetryToken);
  }
  String body;
  serializeJson(doc, body);
  int code = http.POST(body);
  Serial.printf("Телеметрия: HTTP %d\n", code);
  http.end();
}

void sendTelemetryLive() {
  JsonDocument d;
  d["type"] = "live";
  d["fw"] = FW_VERSION;
  d["rpm"] = g_rpmTarget;
  d["viscosity"] = g_viscosity;
  d["shear_rate"] = g_shearRate;
  d["shear_stress"] = g_shearStress;
  d["motor"] = g_motorOn;
  d["stable"] = g_stable;
  d["ip"] = WiFi.localIP().toString();
  sendTelemetryJson(d);
}

void sendTelemetryMeasurement(const String& id, const String& dt) {
  JsonDocument d;
  d["type"] = "measurement";
  d["id"] = id;
  d["dt"] = dt;
  d["device"] = "ViscoMeter-VZK03+";
  d["fw"] = FW_VERSION;
  d["viscosity_pa_s"] = g_viscosity;
  d["shear_rate_1s"] = g_shearRate;
  d["shear_stress_pa"] = g_shearStress;
  d["force_g"] = g_forceGrams;
  d["rpm"] = g_rpmTarget;
  d["wifi_ssid"] = g_staConnected ? WiFi.SSID() : String("offline");
  sendTelemetryJson(d);
}
