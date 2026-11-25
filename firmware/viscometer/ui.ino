/* ui.ino — OLED SSD1306 и 4 кнопки */

enum Screen { SCR_MAIN, SCR_MENU, SCR_HISTORY, SCR_INFO, SCR_CAL };
Screen g_scr = SCR_MAIN;
int g_menuIdx = 0;
int g_histScroll = 0;

const char* const MENU_ITEMS[] = {
  "Пуск / Стоп", "Тара", "История",
  "WiFi", "Калибровка", "Назад"
};
const int MENU_COUNT = 6;

unsigned long btnLast = 0;

void loopButtons() {
  if (millis() - btnLast < 180) return;
  bool up = !digitalRead(BTN_UP);
  bool down = !digitalRead(BTN_DOWN);
  bool ok = !digitalRead(BTN_OK);
  bool back = !digitalRead(BTN_BACK);
  if (!up && !down && !ok && !back) return;
  btnLast = millis();

  if (!g_staConnected && !g_bannerDismissed && g_scr == SCR_MAIN) {
    if (back) { g_bannerDismissed = true; return; }
    if (ok) { g_scr = SCR_MENU; return; }
    return;
  }

  switch (g_scr) {
    case SCR_MAIN:
      if (ok) g_scr = SCR_MENU;
      else if (up) { g_rpmTarget += 5; if (g_rpmTarget > 300) g_rpmTarget = 300; cfg.targetRpm = g_rpmTarget; saveConfig(); }
      else if (down) { g_rpmTarget -= 5; if (g_rpmTarget < 5) g_rpmTarget = 5; cfg.targetRpm = g_rpmTarget; saveConfig(); }
      else if (back) { saveMeasurement(); }
      break;
    case SCR_MENU:
      if (up) { g_menuIdx--; if (g_menuIdx < 0) g_menuIdx = MENU_COUNT-1; }
      else if (down) { g_menuIdx++; if (g_menuIdx >= MENU_COUNT) g_menuIdx = 0; }
      else if (ok) handleMenu();
      else if (back) g_scr = SCR_MAIN;
      break;
    case SCR_HISTORY:
      if (up) g_histScroll--;
      else if (down) g_histScroll++;
      else if (back) g_scr = SCR_MAIN;
      break;
    case SCR_INFO:
      if (back) g_scr = SCR_MAIN;
      break;
    case SCR_CAL:
      if (ok) calibrateScale();
      else if (back) g_scr = SCR_MENU;
      break;
  }
}

void handleMenu() {
  switch (g_menuIdx) {
    case 0: g_motorOn = !g_motorOn; g_scr = SCR_MAIN; break;
    case 1: scale.tare(); g_scr = SCR_MAIN; break;
    case 2: g_histScroll = max(0, g_histCount-4); g_scr = SCR_HISTORY; break;
    case 3: g_scr = SCR_INFO; break;
    case 4: g_scr = SCR_CAL; break;
    case 5: g_scr = SCR_MAIN; break;
  }
}

void calibrateScale() {
  scale.set_scale();
  scale.tare();
  display.clearDisplay();
  display.setCursor(0,0); display.println(F("Положи эталон"));
  display.println(F("[OK] когда готово"));
  display.display();
  while (digitalRead(BTN_OK)) delay(50);
  float raw = scale.get_units(10);
  if (raw != 0) cfg.scale = raw / 100.0f; // эталон 100 г
  scale.set_scale(cfg.scale);
  saveConfig();
  g_scr = SCR_MAIN;
}

void loopDisplay() {
  static unsigned long last = 0;
  if (millis() - last < 250) return;
  last = millis();

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  if (!g_staConnected && !g_bannerDismissed && g_scr == SCR_MAIN) {
    display.setCursor(0,0); display.println(F("! Нет WiFi"));
    display.println(WiFi.softAPIP());
    display.println(F("192.168.4.1"));
    display.println(F("[BACK]=X офлайн"));
    display.display();
    return;
  }

  switch (g_scr) {
    case SCR_MAIN: drawMain(); break;
    case SCR_MENU: drawMenu(); break;
    case SCR_HISTORY: drawHistory(); break;
    case SCR_INFO: drawInfo(); break;
    case SCR_CAL: drawCal(); break;
  }
  display.display();
}

void drawMain() {
  display.setCursor(0,0);
  display.print(F("RPM ")); display.print(g_rpmTarget,0);
  display.print(F(" T "));
  if (isnan(g_temperature)) display.print(F("--"));
  else display.print(g_temperature,1);
  display.println(F("C"));
  
  display.print(F("Visc ")); display.print(g_viscosity,3);
  display.println(F(" Pa.s"));
  
  display.print(F("F ")); display.print(g_forceGrams,1);
  display.print(F("g "));
  display.print(g_motorOn ? F("ON ") : F("OFF "));
  display.println(g_stable ? F("STAB") : F("    "));
  
  display.println(g_staConnected ? F("WiFi: NET") : F("WiFi: AP"));
  display.println(F("[OK]меню [^v]RPM [*]save"));
}

void drawMenu() {
  display.setCursor(0,0); display.println(F("= МЕНЮ ="));
  for (int i=0; i<MENU_COUNT; i++) {
    display.print(i==g_menuIdx ? F("> ") : F("  "));
    display.println(MENU_ITEMS[i]);
  }
}

void drawHistory() {
  display.setCursor(0,0); display.println(F("= ИСТОРИЯ ="));
  int start = max(0, min(g_histScroll, g_histCount-4));
  for (int i=start; i<min(g_histCount, start+4); i++) {
    display.print(g_hist[i].id); display.print(F(" "));
    display.println(g_hist[i].visc, 3);
  }
}

void drawInfo() {
  display.setCursor(0,0);
  display.println(F("= WiFi ="));
  if (g_staConnected) {
    display.print(F("STA: ")); display.println(WiFi.SSID());
    display.println(WiFi.localIP());
  } else {
    display.println(WiFi.softAPIP());
    display.println(F(AP_PASSWORD));
  }
  display.print(F("[BACK]"));
}

void drawCal() {
  display.setCursor(0,0);
  display.println(F("= КАЛИБРОВКА ="));
  display.println(F("Эталон: 100 г"));
  display.println(F("[OK] — тара+калибр"));
  display.println(F("[BACK] — отмена"));
}