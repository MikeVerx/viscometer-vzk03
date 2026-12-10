#pragma once
// Unchanged wiring from the tested 3.1.0 / 3.0.2 archives.
constexpr int ROTOR_S=23, ROTOR_D=19, ROTOR_E=18;
constexpr int LIFT_S=5, LIFT_D=17, LIFT_E=2;
constexpr int KEY_BACK=26, KEY_UP=25, KEY_DOWN=33, KEY_OK=32;
constexpr int ENDSTOP=13, HX_DT=16, HX_SCK=4, OLED_SDA=21, OLED_SCL=22;
constexpr int UP_LEVEL=HIGH, ROTOR_DIR=LOW;
constexpr unsigned FULL_STEPS=400, MICROSTEPS=16;
constexpr unsigned STEPS_PER_REV=FULL_STEPS*MICROSTEPS;
constexpr float SCREW_LEAD_MM=2.0f; // nominal, not independently measured
constexpr long MAX_TRAVEL=320000; // count ceiling, NOT a physical endstop
constexpr float ROTOR_MAX=300, LIFT_SETUP_MAX=37.5f, LIFT_MAX=150.0f;
constexpr float DEFAULT_SETUP_RPM=37.5f, DEFAULT_WORK_RPM=150.0f;
constexpr uint32_t TICK_HZ=40000, JOG_LEASE_MS=700, LOCAL_LEASE_MS=150;
constexpr uint32_t LIFT_ACCEL=24000; // steps/s^2; validate mechanically
constexpr float RB_MM=11.25f, RC_MM=12.5f, VOLUME_ML=1.6f;
constexpr bool HOLD_LIFT=true;
constexpr long DEFAULT_SCALE_OFFSET=1218902L;
constexpr float DEFAULT_SCALE_FACTOR=28333.0703125f;
constexpr unsigned MAX_POINTS=16;
constexpr char VERSION[]="3.3.10-TMC2209-REPORT-SERIES-DEV";
constexpr char OTA_HARDWARE[]="vzk03-esp32-tmc2209-4m";
// Temporary, operator-confirmed HTTPS channel. It verifies a checksum, not a signature.
constexpr bool otaLegacySupported(){return false;}
#if __has_include("ota_release_public_key.h")
#include "ota_release_public_key.h"
#define VZK_OTA_RELEASE_KEY 1
#else
#define VZK_OTA_RELEASE_KEY 0
#endif
#if VZK_OTA_RELEASE_KEY && (!defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE) || !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE)
#error "A release public key requires a bootloader build with app rollback enabled"
#endif
constexpr bool otaBleSupported(){
#if defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE) && CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
 return VZK_OTA_RELEASE_KEY==1;
#else
 return false;
#endif
}
