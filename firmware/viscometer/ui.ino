/*
 * ui.ino — OLED 128x64 и 4 кнопки
 *
 * Главный экран:
 *   [OK]        — меню
 *   [UP]/[DOWN] — скорость ротора ±5 об/мин
 *   [BACK]      — сохранить промер
 * Подъём: меню → «Подъём ^» / «Опускание v» — кнопка работает, пока удерживается.
 */

enum Screen { SCR_MAIN, SCR_MENU, SCR_HISTORY, SCR_INFO };
Screen g_scr = SCR_MAIN;
int    g_menuIdx = 0;
int    g_histScroll = 0;

const char* const MENU_ITEMS[] = {
  "Пуск / Стоп", "Тара датчика", "Подъем ^",
  "Опускание v", "История", "WiFi и сеть", "Назад"
};
const int MENU_COUNT = 7;

void waitRelease(uint8_t pin) {
  while (digitalRead(pin) == LOW) {
    server.handleClient();
    dnsServer.processNextRequest();
    liftUpdate();          // подъём не замирает, пока ждём отпускания
    delay(10);
  }
}

void onButton(uint8_t btn) {
  switch (g_scr) {
    case SCR_MAIN:
      if (btn == BTN_OK)   { g_scr = SCR_MENU; g_menuIdx = 0; }
      if (btn == BTN_UP)   setTargetRpm(g_rpmTarget + 5);
      if (btn == BTN_DOWN) setTargetRpm(g_rpmTarget - 5);
      if (btn == BTN_BACK) {
        saveMeasurement();
        display.invertDisplay(true);
        delay(150);
        display.invertDisplay(false);
      }
      break;
    case SCR_MENU:
      if (btn == BTN_UP)   g_menuIdx = (g_menuIdx + MENU_COUNT - 1) % MENU_COUNT;
      if (btn == BTN_DOWN) g_menuIdx = (g_menuIdx + 1) % MENU_COUNT;
      if (btn == BTN_BACK) g_scr = SCR_MAIN;
      if (btn == BTN_OK) {
        switch (g_menuIdx) {
          case 0: setMotor(!g_motorOn); g_scr = SCR_MAIN; break;
          case 1: scale.tare(20);       g_scr = SCR_MAIN; break;
          case 2: g_liftUp = true;      break;   // ждём отпускания в waitRelease
          case 3: g_liftDown = true;    break;
          case 4: g_histScroll = 0;     g_scr = SCR_HISTORY; break;
          case 5:                       g_scr = SCR_INFO; break;
          case 6:                       g_scr = SCR_MAIN; break;
        }
      }
      break;
    case SCR_HISTORY:
      if (btn == BTN_UP)   g_histScroll--;
      if (btn == BTN_DOWN) g_histScroll++;
      if (btn == BTN_OK || btn == BTN_BACK) g_scr = SCR_MAIN;
      break;
    case SCR_INFO:
      if (btn == BTN_OK || btn == BTN_BACK) g_scr = SCR_MAIN;
      break;
  }
}

void handleButtons() {
  static uint32_t lastMs = 0;
  uint32_t now = millis();
  if (now - lastMs < 130) return;   // антидребезг

  const uint8_t pins[4] = {BTN_UP, BTN_DOWN, BTN_OK, BTN_BACK};
  for (int i = 0; i < 4; i++) {
    if (digitalRead(pins[i]) == LOW) {
      if (pins[i] == BTN_BACK && !g_staConnected && !g_bannerDismissed && g_scr == SCR_MAIN) {
        g_bannerDismissed = true;          // крестик на баннере WiFi
      } else {
        onButton(pins[i]);
      }
      waitRelease(pins[i]);
      // отпустили кнопку — подъём останавливается (в меню)
      g_liftUp = false;
      g_liftDown = false;
      lastMs = millis();
      return;
    }
  }
}

void drawScreen() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  if (!g_staConnected && !g_bannerDismissed && g_scr == SCR_MAIN) {
    display.setCursor(0, 0);  display.println(F("! Нет WiFi-сети"));
    display.println("Точка: " + apName());
    display.println(F("Пароль: " AP_PASSWORD));
    display.println(F("Откройте 192.168.4.1"));
    display.println(F("и выберите сеть WiFi"));
    display.println(F("[BACK]=X офлайн-режим"));
    display.display();
    return;
  }

  switch (g_scr) {
    case SCR_MAIN: {
      display.setCursor(0, 0);
      display.print(F("RPM ")); display.print(g_rpmTarget, 0);
      display.print(g_staConnected ? F(" W") : F(" AP"));

      display.setCursor(0, 12);
      display.print(F("F=")); display.print(g_forceGrams, 2); display.println(F(" g"));

      display.setTextSize(2);
      display.setCursor(0, 22);
      if (g_viscosity > 0) display.print(g_viscosity, 4);
      else                 display.print(F("--.--"));
      display.setTextSize(1);
      display.setCursor(0, 40);
      display.print(F("Pa.s"));

      display.setCursor(0, 48);
      display.print(F("g.=")); display.print(g_shearRate, 1);
      display.print(F(" 1/s t=")); display.print(g_shearStress, 3); display.print(F("Pa"));

      display.setCursor(0, 56);
      display.print(g_motorOn ? (g_stable ? F("> RUN stable") : F("> RUN...")) : F("STOP"));
      break;
    }
    case SCR_MENU: {
      display.setCursor(0, 0);
      display.println(F("=== МЕНЮ ==="));
      for (int i = 0; i < MENU_COUNT; i++) {
        display.setCursor(0, 9 + i * 8);
        display.print(i == g_menuIdx ? F(">") : F(" "));
        display.println(MENU_ITEMS[i]);
      }
      break;
    }
    case SCR_HISTORY: {
      display.setCursor(0, 0);
      display.println(F("=== ПРОМЕРЫ ==="));
      if (g_histCount == 0) {
        display.println(F("нет данных"));
      } else {
        if (g_histScroll < 0) g_histScroll = 0;
        if (g_histScroll > g_histCount - 1) g_histScroll = g_histCount - 1;
        int from = (g_histPos - g_histCount + MAX_HIST) % MAX_HIST; // самый старый
        for (int r = 0; r < 5; r++) {
          int idx = g_histScroll + r;
          if (idx >= g_histCount) break;
          int bi = (from + idx) % MAX_HIST;
          display.setCursor(0, 9 + r * 9);
          display.print(g_hist[bi].id);
          display.print(F(" "));
          display.print(g_hist[bi].visc, 4);
          display.println(F(" Pa.s"));
        }
        display.setCursor(0, 54);
        display.print(g_histScroll + 1);
        display.print(F("/"));
        display.print(g_histCount);
        display.print(F(" [UP/DN] листать"));
      }
      break;
    }
    case SCR_INFO: {
      display.setCursor(0, 0);
      display.println(F("=== СЕТЬ ==="));
      if (g_staConnected) {
        display.print(F("WiFi: ")); display.println(WiFi.SSID());
        display.print(F("IP: "));   display.println(WiFi.localIP());
      } else {
        display.println(F("Внешняя сеть: НЕТ"));
      }
      display.print(F("Точка: ")); display.println(apName());
      display.print(F("Пароль: " AP_PASSWORD "\n"));
      display.print(F("Портал: ")); display.println(WiFi.softAPIP());
      break;
    }
  }
  display.display();
}
