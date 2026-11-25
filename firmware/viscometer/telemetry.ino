/* telemetry.ino */

void loopTelemetry() {
  if (millis() - g_lastTelemetry < 60000) return;
  g_lastTelemetry = millis();
  if (g_staConnected) sendTelemetryLive();
}

void sendTelemetryJson(JsonDocument& doc) {
  if (!g_staConnected || strlen(cfg.telemetryUrl) == 0) return;
  HTTPClient http;
  http.setTimeout(4000);
  if (!http.begin(cfg.telemetryUrl)) return;
  http.addHeader("Content-Type", "application/json");
  if (strlen(cfg.telemetryToken) > 0) http.addHeader("Authorization", String("Bearer ") + cfg.telemetryToken);
  String body; serializeJson(doc, body);
  http.POST(body);
  http.end();
}

void sendTelemetryLive() {
  JsonDocument d;
  d["type"] = "live";
  d["fw"] = FW_VERSION;
  d["rpm"] = g_rpmTarget;
  d["target_rpm"] = g_rpmTarget;
  d["viscosity"] = g_viscosity;
  d["temp_c"] = isnan(g_temperature) ? -999.0f : g_temperature;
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
  d["device"] = "ViscoMeter-LC-RV";
  d["fw"] = FW_VERSION;
  d["viscosity_pa_s"] = g_viscosity;
  d["shear_rate"] = g_shearRate;
  d["shear_stress"] = g_shearStress;
  d["rpm"] = g_rpmTarget;
  d["temp_c"] = isnan(g_temperature) ? -999.0f : g_temperature;
  d["force_g"] = g_forceGrams;
  sendTelemetryJson(d);
}