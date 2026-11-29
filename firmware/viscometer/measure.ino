/*
 * measure.ino — тензодатчик HX711 и расчёт реологии
 *
 * Теория (LC-RV, J.Chem.Educ. 2025):
 *   скорость сдвига  γ̇ = Rb * ω / G ,  ω = 2π*RPM/60 ,  G = Rc - Rb
 *   напряжение сдвига τ = F / (2π * Rc * h)
 *   вязкость         μ = τ / γ̇   (μ_прил = τ/γ̇ для неньютоновских)
 */

void readSensors() {
  if (scale.is_ready()) {
    float g = scale.get_units(10);                 // среднее из 10, граммы
    if (fabsf(g) < 0.02f) g = 0.0f;              // мёртвая зона
    g_forceGrams = 0.5f * g_forceGrams + 0.5f * g;
  }
  computeRheology();
}

void computeRheology() {
  float rpm = g_motorOn ? g_rpmTarget : 0.0f;

  float rb = cfg.rb / 1000.0f;   // м
  float rc = cfg.rc / 1000.0f;   // м
  float h  = cfg.h  / 1000.0f;   // м
  float gap = rc - rb;

  if (gap <= 0.0005f) { g_shearRate = 0; g_shearStress = 0; g_viscosity = 0; return; }

  float omega = rpm * 2.0f * PI / 60.0f;
  g_shearRate = (rpm > 0.5f) ? rb * omega / gap : 0.0f;

  float fN = fabsf(g_forceGrams) * 9.80665f / 1000.0f;   // г -> Н
  float area = 2.0f * PI * rc * h;
  g_shearStress = (area > 0.0f) ? fN / area : 0.0f;

  g_viscosity = (g_shearRate > 0.1f) ? g_shearStress / g_shearRate : 0.0f;

  // стабильность: ±5% вязкости 3 секунды подряд
  static float prevVisc = 0;
  static unsigned long stableSince = 0;
  if (g_motorOn && fabsf(g_viscosity - prevVisc) <= g_viscosity * 0.05f) {
    if (stableSince == 0) stableSince = millis();
    g_stable = (millis() - stableSince > 3000);
  } else {
    stableSince = 0;
    g_stable = false;
  }
  prevVisc = g_viscosity;
}
