/* web.ino — веб-интерфейс и API */

void setupWeb() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/wifi", HTTP_GET, handleWiFiPage);
  server.on("/api/live", HTTP_GET, handleApiLive);
  server.on("/api/history", HTTP_GET, handleApiHistory);
  server.on("/api/control", HTTP_POST, handleApiControl);
  server.on("/api/config", HTTP_POST, handleApiConfig);
  server.on("/export.csv", HTTP_GET, handleExportCsv);
  server.onNotFound(handleRoot);
  server.begin();
}

void loopWeb() {}

void handleRoot() {
  String html = F("<!DOCTYPE html><html><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>ViscoMeter</title><style>"
    "body{font-family:sans-serif;background:#1a1a2e;color:#eee;margin:16px}"
    ".card{background:#16213e;border-radius:10px;padding:16px;margin:10px 0}"
    ".big{font-size:48px;color:#00d4ff}"
    ".btn{background:#0f3460;color:#fff;border:0;border-radius:6px;padding:12px 16px;margin:4px;font-size:15px}"
    "table{width:100%;border-collapse:collapse;font-size:13px}th,td{padding:6px;border-bottom:1px solid #333}"
    "input,select{padding:8px;border-radius:6px;border:1px solid #444;background:#0f3460;color:#fff}"
    "a{color:#00d4ff}</style></head><body>"
    "<h2>ViscoMeter LC-RV</h2>"
    "<div class='card'><div class='big' id='v>--</div><div>Па·с</div>"
    "<div>RPM: <span id='t>--</span></div>"
    "<div>T: <span id='T>--</span> C | F: <span id='f>--</span> g</div>"
    "<div><button class='btn' onclick='c(\"start\")'>Пуск</button>"
    "<button class='btn' onclick='c(\"stop\")'>Стоп</button>"
    "<button class='btn' onclick='c(\"tare\")'>Тара</button>"
    "<button class='btn' onclick='c(\"save\")'>Сохранить</button></div>"
    "<div><input type='number' id='sr' value='100' style='width:70px'><button class='btn' onclick='sets()'>RPM</button></div></div>"
    "<div class='card'><h3>История</h3><table><thead><tr><th>ID</th><th>Время</th><th>Па·с</th><th>RPM</th></tr></thead><tbody id='h></tbody></table></div>"
    "<div class='card'><a href='/wifi'>WiFi настройки</a></div>"
    "<script>let tm;function u(){fetch('/api/live').then(r=>r.json()).then(d=>{"
    "document.getElementById('v').innerText=d.viscosity.toFixed(3);"
    "document.getElementById('t').innerText=d.target_rpm.toFixed(0);"
    "document.getElementById('T').innerText=d.temp.toFixed(1);"
    "document.getElementById('f').innerText=d.force.toFixed(1);});"
    "fetch('/api/history').then(r=>r.json()).then(d=>{"
    "document.getElementById('h').innerHTML=d.map(x=>'<tr><td>'+x.id+'</td><td>'+x.dt+'</td><td>'+x.visc.toFixed(3)+'</td><td>'+x.rpm.toFixed(0)+'</td></tr>').join('');});}"
    "function c(a){let b={action:a};if(a=='setSpeed')b.rpm=+document.getElementById('sr').value;"
    "fetch('/api/control',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)});}"
    "function sets(){c('setSpeed');}u();tm=setInterval(u,1000);</script></body></html>");
  server.send(200, "text/html", html);
}

void handleWiFiPage() {
  String html = F("<html><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>WiFi</title><style>"
    "body{font-family:sans-serif;background:#1a1a2e;color:#eee;margin:16px}"
    "input{padding:10px;border-radius:6px;border:1px solid #444;background:#0f3460;color:#fff;width:90%;margin:6px 0}"
    ".btn{background:#0f3460;color:#fff;border:0;border-radius:6px;padding:12px 20px;margin-top:10px;font-size:15px}</style></head><body>"
    "<h2>WiFi</h2><form method='POST' action='/api/config'>"
    "SSID:<br><input name='wifiSsid' value='"); html += cfg.wifiSsid;
  html += F("'><br>Пароль:<br><input type='password' name='wifiPass' value='"); html += cfg.wifiPass;
  html += F("'><br><input type='submit' class='btn' value='Сохранить и перезагрузить'></form></body></html>");
  server.send(200, "text/html", html);
}

void handleApiLive() {
  JsonDocument d;
  d["rpm"] = g_rpmTarget;
  d["target_rpm"] = g_rpmTarget;
  d["viscosity"] = g_viscosity;
  d["shear_rate"] = g_shearRate;
  d["shear_stress"] = g_shearStress;
  d["temp"] = isnan(g_temperature) ? -999.0f : g_temperature;
  d["force"] = g_forceGrams;
  d["motor"] = g_motorOn;
  d["stable"] = g_stable;
  d["ip"] = g_staConnected ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
  String out; serializeJson(d, out);
  server.send(200, "application/json", out);
}

void handleApiHistory() {
  JsonDocument d;
  JsonArray a = d.to<JsonArray>();
  int start = max(0, g_histCount - 20);
  for (int i = start; i < g_histCount; i++) {
    JsonObject o = a.add<JsonObject>();
    o["id"] = g_hist[i].id;
    o["dt"] = g_hist[i].dt;
    o["visc"] = g_hist[i].visc;
    o["rpm"] = g_hist[i].rpm;
  }
  String out; serializeJson(d, out);
  server.send(200, "application/json", out);
}

void handleApiControl() {
  String body = server.arg("plain");
  JsonDocument d;
  deserializeJson(d, body);
  String a = d["action"] | "";
  if (a == "start") g_motorOn = true;
  else if (a == "stop") g_motorOn = false;
  else if (a == "tare") scale.tare();
  else if (a == "save") saveMeasurement();
  else if (a == "setSpeed") { g_rpmTarget = d["rpm"] | g_rpmTarget; cfg.targetRpm = g_rpmTarget; saveConfig(); }
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleApiConfig() {
  if (server.hasArg("wifiSsid")) strlcpy(cfg.wifiSsid, server.arg("wifiSsid").c_str(), sizeof(cfg.wifiSsid));
  if (server.hasArg("wifiPass")) strlcpy(cfg.wifiPass, server.arg("wifiPass").c_str(), sizeof(cfg.wifiPass));
  saveConfig();
  server.send(200, "text/html", "<html><body>Saved. Rebooting...</body></html>");
  delay(500); ESP.restart();
}

void handleExportCsv() {
  File f = LittleFS.open(DATA_PATH, "r");
  if (!f) { server.send(404, "text/plain", "No data"); return; }
  server.streamFile(f, "text/csv");
  f.close();
}