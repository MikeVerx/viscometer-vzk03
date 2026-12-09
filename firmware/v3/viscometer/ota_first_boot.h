#pragma once
#include <stdint.h>

enum class OtaFirstBoot { Wait, Confirm, Rollback };

constexpr OtaFirstBoot otaFirstBootDecision(uint32_t elapsedMs,bool setupReady,bool transportReady,bool scaleReady){
 if(elapsedMs>=20000)return OtaFirstBoot::Rollback;
 if(elapsedMs>=1000&&setupReady&&transportReady&&scaleReady)return OtaFirstBoot::Confirm;
 return OtaFirstBoot::Wait;
}
