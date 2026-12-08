# Попытки сборки прошивки ВЗК.03

Архив исходников и диагностических скетчей. **Это не релизы и не пакеты OTA.** Старые варианты отличаются распиновкой и рассчитаны на разные драйверы. Не устанавливайте их поверх рабочей версии без проверки совместимости.

В архиве 33 уникальных снимка (324 файлов с учётом повторяющихся файлов разных версий). Дубликаты пакетов с одинаковым содержимым исключены. Личные варианты, дампы флеш-памяти, калибровки и материалы не по прошивке не включены.

Контрольный USB-архив 3.3.0 уже хранится в [GitHub Actions](https://github.com/MikeVerx/viscometer-vzk03/actions/runs/47914171029/artifacts/16102203990); его исходники — [b6d87aa](https://github.com/MikeVerx/viscometer-vzk03/tree/b6d87aa6e8c5552e4540cfd74373a4529f28fcfc/firmware/v3/viscometer). В архив не добавлены бинарники, не проверенные на происхождение.

## Состав

- `viscometer_repo (1).zip` (14 файлов)
- `vzk-esp32-build-integrated.patch` (1 файлов)
- `vzk-esp32-build.patch` (1 файлов)
- `VZK03-3.3.0-TMC2209-AP-ONLY.zip` (13 файлов)
- `VZK03-3.3.0-TMC2209-ArduinoIDE.zip` (13 файлов)
- `VZK03-3.3.0-TMC2209-BLE-DIAG.zip` (13 файлов)
- `VZK03-3.3.0-TMC2209-BLE-OFF.zip` (13 файлов)
- `VZK03.ino` (1 файлов)
- `VZK03_2.1.0_experimental_ArduinoIDE.zip` (7 файлов)
- `VZK03_2.1.1_experimental_ArduinoIDE.zip` (8 файлов)
- `VZK03_3.1.0_TMC2209_ArduinoIDE.zip` (8 файлов)
- `VZK03_3.2.0_TMC2209_ArduinoIDE.zip` (25 файлов)
- `VZK03_3.2.1_TMC2209_ArduinoIDE.zip` (25 файлов)
- `VZK03_3.2.2_TMC2209_ArduinoIDE.zip` (27 файлов)
- `VZK03_3.2.3_TMC2209_ArduinoIDE.zip` (27 файлов)
- `VZK03_3.2.4_TMC2209_ArduinoIDE.zip` (27 файлов)
- `VZK03_3.3.0_TMC2209_ArduinoIDE.zip` (51 файлов)
- `VZK03_3_0_0.zip` (4 файлов)
- `VZK03_3_0_0_mechanics.zip` (4 файлов)
- `VZK03_3_0_0_pinmap.zip` (4 файлов)
- `VZK03_3_0_1_manual.zip` (4 файлов)
- `VZK03_3_0_2_A4988.zip` (4 файлов)
- `VZK03_A4988_motor_test.zip` (2 файлов)
- `VZK03_Firmware_2.0.0_ArduinoIDE.zip` (4 файлов)
- `VZK03_Firmware_2.0.1_MotorMapping_ArduinoIDE.zip` (5 файлов)
- `VZK03_Firmware_2.0.2_ArduinoIDE.zip` (5 файлов)
- `VZK03_GPIO_test.zip` (2 файлов)
- `VZK03_motor_test.zip` (2 файлов)
- `VZK03_Motor_Test.zip` (2 файлов)
- `VZK03_MotorTest.zip` (2 файлов)
- `VZK03_OfflineFrequencyTest.zip` (2 файлов)
- `VZK03_OfflineFrequencyTest_fix1.zip` (2 файлов)
- `VZK03_OfflineTest.zip` (2 файлов)

SHA-256 архива: `588917564d11db48c36894c47375398084a33a4c9b2aa0a854e76e3da52ab2d5`
