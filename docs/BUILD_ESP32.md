# Сборка прошивки ВЗК.03 3.3.0 для ESP32

Workflow **VZK03 ESP32 build** собирает экспериментальную версию **3.3.0 для TMC2209**. Это фиксированная сборка исходников репозитория, а не компилятор произвольного кода на сайте. Прежняя прошивка в `firmware/viscometer` в этот прогон не входит.

## GitHub Actions

1. Открой **Actions → VZK03 ESP32 build → Run workflow** и выбери ветку с нужной версией. Изменения скетча и сборки также запускают проверку в PR.
2. После успешного прогона скачай артефакт **vzk03-build-results**. Внутри `ota-candidate/` — бинарник приложения, манифест с версией, размером и SHA-256 и предупреждение о статусе. Остальные файлы содержат журналы.
3. Проверь бинарник командой `sha256sum vzk03-3.3.0.bin` из папки `ota-candidate` и сравни с третьей строкой `manifest.txt`.

Артефакт не публикуется на сайте и не прошивает прибор. Это **не полный образ флеш-памяти**, не подтверждение на реальном устройстве и не замена аппаратной проверке. Если на плате ещё старая таблица разделов, один этот бинарник её не обновит. Для **A4988** этот артефакт не предназначен.

## Локальный повтор компиляции

Понадобятся Arduino CLI 1.3.1 и доступ к индексам и пакетам Arduino и Espressif:

```sh
esp_index=https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index --additional-urls "$esp_index"
arduino-cli core install esp32:esp32@3.3.10 --additional-urls "$esp_index"
arduino-cli lib update-index
arduino-cli lib install 'U8g2@2.36.12' 'HX711 Arduino Library@0.7.5'
arduino-cli compile --fqbn esp32:esp32:esp32:FlashSize=4M,PartitionScheme=min_spiffs \
  --output-dir /tmp/vzk03-build firmware/v3/viscometer
```

Эта настройка платы задаёт предел размера приложения 1 966 080 байт. При сборке используется собственная `partitions.csv` рядом со скетчем; workflow проверяет адреса и размеры NVS и обоих OTA-слотов в собранной таблице.

Исходники скетча перенесены без изменения из `VZK03_3.3.0_TMC2209_ArduinoIDE.zip`. SHA-256 архива: `3e73fc69f8da664c6e1989e8d851c2abcc157a9fa2d5660c9a5abd6efe3e5e2b`.
