/*
 * web.ino — веб-интерфейс и REST API
 *
 *   /            — дашборд
 *   /wifi        — портал выбора внешней WiFi-сети (captive portal)
 *   /api/live    — текущие значения (JSON)
 *   /api/history — история промеров (JSON)
 *   /api/control — POST {action: start|stop|liftUp|liftDown|liftStop|tare|save|setSpeed, rpm}
 *   /export.csv  — выгрузка журнала
 */

const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="ru"><head><meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ViscoMeter VZK03+</title>
<style>
body{font-family:Arial;margin:16px;background:#1a1a2e;color:#eee}
.card{background:#16213e;border-radius:10px;padding:16px;margin:10px 0}
.value{font-size:44px;color:#00d4ff}
.btn{background:#0f3460;color:#fff;border:0;border-radius:6px;padding:10px 14px;margin:4px;font-size:15px;cursor:pointer}
table{width:100%;border-collapse:collapse;font-size:13px}
th,td{padding:6px;border-bottom:1px solid #333;text-align:left}th{background:#0f3460}
input{padding:8px;border-radius:6px;border:1px solid #444;background:#0f3460;color:#fff}
a{color:#00d4ff}.small{font-size:12px;color:#9aa}
</style></head><body>
<h2>ViscoMeter VZK03+</h2>
<div class="card">
  <div class="value" id="visc">--</div><div>Па·с (вязкость)</div>
  <div id="sub" class="small">--</div>
</div>
<div class="card">
  <button class="btn" onclick="ctrl('start')">Пуск</button>
  <button class="btn" onclick="ctrl('stop')">Стоп</button>
  <button class="btn" onclick="ctrl('tare')">Тара</button>
  <button class="btn" onclick="ctrl('save')">Сохранить промер</button>
  <div style="margin-top:8px">Скорость: <input id="rpm" type="number" min="5" max="400" step="5" style="width:80px"> об/мин
  <button class="btn" onclick="setSpd()">Задать</button></div>
  <div>
    Подъём: <button class="btn" onmousedown="ctrl('liftUp')" onmouseup="ctrl('liftStop')" ontouchstart="ctrl('liftUp')" ontouchend="ctrl('liftStop')">▲ держать</button>
    <button class="btn" onmousedown="ctrl('liftDown')" onmouseup="ctrl('liftStop')" ontouchstart="ctrl('liftDown')" ontouchend="ctrl('liftStop')">▼ держать</button>
  </div>
  <div id="ctl" class="small"></div>
</div>
<div class="card"><h3>Последние промеры</h3><table id="hist">
<tr><th>№</th><th>Дата</th><th>Па·с</th><th>об/мин</th></tr></table></div>
<div class="card small">
  <a href="/export.csv">Скачать CSV</a> ·
  <a href="/wifi">Настройка WiFi</a> ·
  <span id="wifi"></span>
</div>
<script>
function ctrl(a){fetch('/api/control',{method:'POST',headers:{'Content-Type':'application/json'},
  body:JSON.stringify({action:a})}).then(r=>r.json()).then(refresh);}
function setSpd(){fetch('/api/control',{method:'POST',headers:{'Content-Type':'application/json'},
  body:JSON.stringify({action:'setSpeed',rpm:document.getElementById('rpm').value})}).then(r=>r.json()).then(refresh);}
function refresh(){
 fetch('/api/live').then(r=>r.json()).then(d=>{
  document.getElementById('visc').innerText=(d.viscosity>0?d.viscosity.toFixed(4):'--');
  document.getElementById('sub').innerText='RPM '+d.target_rpm.toFixed(0)+
   ' | γ̇ '+d.shear_rate.toFixed(1)+' 1/с | τ '+d.shear_stress.toFixed(3)+' Па | '+
   (d.motor?(d.stable?'СТАБИЛЬНО':'разгон'):'остановлен');
  document.getElementById('rpm').value=d.target_rpm.toFixed(0);
  document.getElementById('ctl').innerText='Промер: '+d.last_id+' | '+(d.time_synced?'время синхронизировано':'время НЕ синхронизировано — нумерация OFF-XXXX');
  document.getElementById('wifi').innerText=d.wifi;
 });
 fetch('/api/history').then(r=>r.json()).then(h=>{
  var t=document.getElementById('hist');
  t.innerHTML='<tr><th>№</th><th>Дата</th><th>Па·с</th><th>об/мин</th></tr>';
  h.slice(-10).reverse().forEach(x=>{var r=t.insertRow(-1);
   r.insertCell(0).innerText=x.id; r.insertCell(1).innerText=x.dt;
   r.insertCell(2).innerText=(x.viscosity>0?x.viscosity.toFixed(4):'--');
   r.insertCell(3).innerText=x.rpm.toFixed(0);});
 });
}
setInterval(refresh,1000); refresh();
</script></body></html>)rawliteral";

void handleApiLive() {
  JsonDocument d;
  d["viscosity"] = g_viscosity;
  d["rpm"] = g_rpmTarget;
  d["target_rpm"] = g_rpmTarget;
  d["shear_rate"] = g_shearRate;
  d["shear_stress"] = g_shearStress;
  d["force_g"] = g_forceGrams;
  d["motor"] = g_motorOn;
  d["stable"] = g_stable;
  d["last_id"] = g_lastMeasurementId;
  d["time_synced"] = g_timeSynced;
  d["wifi"] = g_staConnected ? ("STA: " + WiFi.SSID() + " " + WiFi.localIP().toString())
                             : ("AP: " + apName() + " 192.168.4.1");
  String out;
  serializeJson(d, out);
  server.send(200, "application/json", out);
}

void handleApiControl() {
  JsonDocument d;
  deserializeJson(d, server.arg("plain"));
  String a = d["action"] | "";
  if      (a == "start")     setMotor(true);
  else if (a == "stop")      setMotor(false);
  else if (a == "liftUp")    g_liftUp = true;
  else if (a == "liftDown")  g_liftDown = true;
  else if (a == "liftStop")  { g_liftUp = false; g_liftDown = false; }
  else if (a == "tare")      scale.tare(20);
  else if (a == "save")      saveMeasurement();
  else if (a == "setSpeed")  setTargetRpm(d["rpm"] | g_rpmTarget);
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleApiHistory() {
  JsonDocument d;
  JsonArray arr = d.to<JsonArray>();
  int from = (g_histPos - g_histCount + MAX_HIST) % MAX_HIST;
  for (int i = 0; i < g_histCount; i++) {
    Hist& h = g_hist[(from + i) % MAX_HIST];
    JsonObject o = arr.add<JsonObject>();
    o["id"] = h.id;
    o["dt"] = h.dt;
    o["viscosity"] = h.visc;
    o["rpm"] = h.rpm;
  }
  String out;
  serializeJson(d, out);
  server.send(200, "application/json", out);
}

void handleExportCsv() {
  if (!LittleFS.exists(DATA_PATH)) { server.send(200, "text/plain", "no data"); return; }
  File f = LittleFS.open(DATA_PATH, "r");
  server.streamFile(f, "text/csv");
  f.close();
}

void handleWifiPage() {
  String html = F("<!DOCTYPE html><html><head><meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>WiFi — ViscoMeter</title><style>"
    "body{font-family:Arial;margin:16px;background:#1a1a2e;color:#eee}"
    ".card{background:#16213e;border-radius:10px;padding:16px;margin:10px 0}"
    ".btn{background:#0f3460;color:#fff;border:0;border-radius:6px;padding:10px 14px;margin:4px;font-size:15px;cursor:pointer}"
    "input{padding:8px;border-radius:6px;border:1px solid #444;background:#0f3460;color:#fff}"
    "a{color:#00d4ff}</style></head><body><h2>Подключение к WiFi</h2><div class='card'>");
  html += "Статус: " + wifiStatusText() + "<br><br>";
  int n = WiFi.scanNetworks();
  if (n == 0) {
    html += F("Сети не найдены.<br>");
  } else {
    html += F("<form method='POST' action='/wifi/connect'><b>Выберите сеть:</b><br>");
    for (int i = 0; i < n; i++) {
      html += "<label><input type='radio' name='ssid' value='" + WiFi.SSID(i) + "'";
      if (WiFi.SSID(i) == String(cfg.wifiSsid)) html += " checked";
      html += "> " + WiFi.SSID(i) + " (" + WiFi.RSSI(i) + " dBm)</label><br>";
    }
    html += F("Пароль: <input type='password' name='pass'><br>"
              "<button class='btn'>Подключиться</button></form>");
  }
  html += F("</div><div class='card'>"
            "<form method='POST' action='/wifi/forget'><button class='btn'>Забыть сеть</button></form>"
            "<p><a href='/'>← На главную</a></p></div></body></html>");
  server.send(200, "text/html", html);
}

void handleWifiConnect() {
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  String html = F("<!DOCTYPE html><html><head><meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<style>body{font-family:Arial;margin:16px;background:#1a1a2e;color:#eee}"
    ".card{background:#16213e;border-radius:10px;padding:16px;margin:10px 0}"
    "a{color:#00d4ff}</style></head><body><div class='card'><h3>");
  if (ssid.length() > 0 && wifiConnect(ssid, pass)) {
    html += F("Подключено!</h3>Сеть сохранена.<br>IP прибора: ");
    html += WiFi.localIP().toString();
    html += F("<br>Время синхронизировано, промеры получают номера по дате."
              "<br>Точка доступа прибора продолжает работать: ");
    html += apName() + F(" / " AP_PASSWORD);
  } else {
    html += F("Не удалось подключиться</h3>Проверьте пароль и попробуйте снова.");
  }
  html += F("<br><br><a href='/wifi'>← Назад к списку сетей</a> · <a href='/'>На главную</a>"
            "</div></body></html>");
  server.send(200, "text/html", html);
}

void handleWifiForget() {
  wifiForget();
  server.sendHeader("Location", "/wifi", true);
  server.send(302, "text/plain", "");
}

void redirectToPortal() {
  server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/wifi", true);
  server.send(302, "text/plain", "");
}

void handleNotFound() {
  if (g_apActive && server.hostHeader() != WiFi.softAPIP().toString()) {
    redirectToPortal();
    return;
  }
  server.send(404, "text/plain", "Not found");
}

void webInit() {
  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", INDEX_HTML); });
  server.on("/api/live", HTTP_GET, handleApiLive);
  server.on("/api/control", HTTP_POST, handleApiControl);
  server.on("/api/history", HTTP_GET, handleApiHistory);
  server.on("/export.csv", HTTP_GET, handleExportCsv);
  server.on("/wifi", HTTP_GET, handleWifiPage);
  server.on("/wifi/connect", HTTP_POST, handleWifiConnect);
  server.on("/wifi/forget", HTTP_POST, handleWifiForget);

  // captive-зонды операционных систем
  server.on("/generate_204", redirectToPortal);        // Android
  server.on("/gen_204", redirectToPortal);
  server.on("/hotspot-detect.html", redirectToPortal); // iOS/macOS
  server.on("/library/test/success.html", redirectToPortal);
  server.on("/connecttest.txt", redirectToPortal);     // Windows
  server.on("/ncsi.txt", redirectToPortal);
  server.on("/success.txt", redirectToPortal);
  server.on("/canonical.html", redirectToPortal);

  server.onNotFound(handleNotFound);
  server.begin();
  Serial.println(F("Веб-сервер запущен"));
}
