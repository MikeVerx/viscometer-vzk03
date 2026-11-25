/* measure.ino — датчики и управление моторами */

void loopSensors() {
  // HX711
  if (scale.is_ready()) {
    float g = scale.get_units(5);
    if (fabsf(g) < 0.02f) g = 0.0f;
    g_forceGrams = 0.7f * g_forceGrams + 0.3f * g;
  }

  // DS18B20 (раз в секунду)
  static unsigned long lastTemp = 0;
  if (millis() - lastTemp > 1000) {
    lastTemp = millis();
    tempSensors.requestTemperatures();
    float t = tempSensors.getTempCByIndex(0);
    if (t > -50.0f && t < 150.0f) g_temperature = t;
  }

  computeRheology();
}

void computeRheology() {
  float rpm = g_motorOn ? g_rpmTarget : 0.0f;

  float rb = cfg.rb / 1000.0f;
  float rc = cfg.rc / 1000.0f;
  float h  = cfg.h  / 1000.0f;
  float gap = rc - rb;

  if (gap <= 0.0005f) { g_shearRate = 0; g_shearStress = 0; g_viscosity = 0; return; }

  float omega = rpm * 2.0f * PI / 60.0f;
  g_shearRate = (rpm > 0.5f) ? rb * omega / gap : 0.0f;

  float fN = fabsf(g_forceGrams) * 9.80665f / 1000.0f;
  float area = 2.0f * PI * rc * h;
  g_shearStress = (area > 0.0f) ? fN / area : 0.0f;
  g_viscosity   = (g_shearRate > 0.1f) ? g_shearStress / g_shearRate : 0.0f;

  // Стабильность: ±5% вязкости в течение 3 сек
  static float prevVisc = 0;
  static unsigned long stableSince = 0;
  if (g_motorOn
      && fabsf(g_viscosity - prevVisc) <= g_viscosity * 0.05f) {
    if (stableSince == 0) stableSince = millis();
    g_stable = (millis() - stableSince > 3000);
  } else {
    stableSince = 0;
    g_stable = false;
  }
  prevVisc = g_viscosity;
}

void loopMotor() {
  // --- Ротор (PWM на STEP) ---
  if (g_motorOn) {
    digitalWrite(ROTOR_DIR_PIN, LOW);
    digitalWrite(ROTOR_ENABLE_PIN, LOW); // LOW = включено
    int freq = (int)(g_rpmTarget * (float)MICROSTEPS * (float)TACH_SLOTS / 60.0f);
    if (freq < 10) freq = 10;
    ledcSetup(PWM_CHANNEL, freq, PWM_RES);
    ledcWrite(PWM_CHANNEL, 128); // 50% duty
  } else {
    ledcWrite(PWM_CHANNEL, 0);
    digitalWrite(ROTOR_ENABLE_PIN, HIGH); // HIGH = выключено
  }

  // --- Подъём (шаговые импульсы вручную) ---
  static unsigned long lastLiftStep = 0;
  if (g_liftUp && !g_liftDown) {
    if (digitalRead(LIFT_ENDSTOP_PIN) == HIGH) {
      digitalWrite(LIFT_ENABLE_PIN, LOW);
      digitalWrite(LIFT_DIR_PIN, HIGH);
      if (micros() - lastLiftStep >= 500) { // 500 мкс = 1000 шаг/с
        lastLiftStep = micros();
        digitalWrite(LIFT_STEP_PIN, HIGH);
        delayMicroseconds(10);
        digitalWrite(LIFT_STEP_PIN, LOW);
      }
    } else {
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