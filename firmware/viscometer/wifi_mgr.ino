/* wifi_mgr.ino */

void loopWiFi() {
  static unsigned long last = 0;
  if (millis() - last < 2000) return;
  last = millis();
  g_staConnected = (WiFi.status() == WL_CONNECTED);
  if (g_staConnected && time(nullptr) < 1609459200) {
    configTime(cfg.tzOffsetSec, 0, NTP_SERVER);
  }
}