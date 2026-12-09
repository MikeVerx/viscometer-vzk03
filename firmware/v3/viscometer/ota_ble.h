#pragma once
#include <Update.h>
#include "ota_bench_crypto.h"

namespace OtaBle {
// Only the networking task accesses the transfer state, under stateMutex.
OtaManifest::Release release;
mbedtls_sha256_context sha;
uint32_t generation=0,lastPacket=0,restartAt=0;
size_t received=0;
bool writing=false;

size_t unhex(const String& input,uint8_t* out,size_t capacity){
 if(!input.length()||input.length()%2||input.length()/2>capacity)return 0;
 for(unsigned i=0;i<input.length();i+=2){
   const int high=OtaManifest::hexDigit(input[i]),low=OtaManifest::hexDigit(input[i+1]);
   if(high<0||low<0)return 0;
   out[i/2]=(high<<4)|low;
 }
 return input.length()/2;
}

void close(const char* reason){
 if(writing){Update.abort();mbedtls_sha256_free(&sha);}
 writing=false;generation=0;otaGo=otaCancel=false;
 if(state==OTA_CONFIRM||state==OTA_RUNNING){notice=reason;enter(IDLE);}
}

String command(const String& action){
 if(!otaBleSupported()||otaBootMotionLocked.load()||!rpcActive||!rpcBleGeneration||
    rpcBleGeneration!=bleActiveGeneration.load())return "BLE OTA недоступно";
 if(action=="bleOtaStart"){
   if(state!=IDLE||moving()||rotorActual>0||!boundsReady()||pos()!=0)
     return "Остановите прибор и поднимите головку в Set Up";
   uint8_t manifest[OtaManifest::MAX_TEXT],signature[OtaManifest::MAX_SIGNATURE];
   const size_t bytes=unhex(apiArg("manifest"),manifest,sizeof(manifest));
   const size_t sig=unhex(apiArg("signature"),signature,sizeof(signature));
   if(!OtaManifest::verifiedRelease(manifest,bytes,signature,sig,OTA_HARDWARE,OtaBench::verifyReleaseSignature,release))
     return "Неверная подпись или манифест";
   unsigned long incoming,current;
   if(!OtaManifest::versionCode(release.version,strlen(release.version),incoming)||
      !OtaManifest::versionCode(VERSION,strcspn(VERSION,"-"),current)||incoming<=current)
     return "Требуется более новая версия";
   const auto* part=esp_ota_get_next_update_partition(nullptr);
   if(!part||release.bytes>part->size)return "Размер превышает второй слот";
   generation=rpcBleGeneration;received=0;otaPct=0;otaCancel=false;
   enter(OTA_CONFIRM);notice="Подтвердите BLE OTA кнопкой OK";return "";
 }
 if(!generation||generation!=rpcBleGeneration||restartAt)return "Сеанс BLE OTA недоступен";
 if(action=="bleOtaStatus"&&state==OTA_CONFIRM)return "Ожидание OK на приборе";
 if(state!=OTA_RUNNING||otaCancel)return "Обновление отменено или не подтверждено";
 if(action=="bleOtaStatus")return "";
 if(action=="bleOtaChunk"){
   uint8_t chunk[320];
   const size_t n=unhex(apiArg("value"),chunk,sizeof(chunk));
   double position;
   if(!argNum("position",position,0,release.bytes)||position!=received||!n||n>release.bytes-received)
     return "Неверный размер или позиция пакета";
   if(!writing){
     if(!Update.begin(release.bytes,U_FLASH)){close("Ошибка раздела BLE OTA");return notice;}
     mbedtls_sha256_init(&sha);writing=true;
     if(mbedtls_sha256_starts(&sha,0)!=0){close("Ошибка SHA-256");return notice;}
   }
   if(mbedtls_sha256_update(&sha,chunk,n)!=0||Update.write(chunk,n)!=n){
     close("Ошибка записи BLE OTA");return notice;
   }
   received+=n;lastPacket=millis();otaPct=100*received/release.bytes;return "";
 }
 if(action=="bleOtaFinish"){
   uint8_t digest[32];
   if(!writing||mbedtls_sha256_finish(&sha,digest)!=0||!OtaManifest::imageMatches(release,received,digest)||
      bleActiveGeneration.load()!=generation||bleStopRequested.load()||!Update.end(false)){
     close("Образ BLE OTA не активирован");return notice;
   }
   mbedtls_sha256_free(&sha);writing=false;restartAt=millis()+1200;return "";
 }
 return "Неизвестная команда BLE OTA";
}

void service(){
 Guard guard;
 if(restartAt){if((int32_t)(millis()-restartAt)>=0)ESP.restart();return;}
 if(!generation)return;
 if(state==OTA_RUNNING&&otaGo){otaGo=false;lastPacket=millis();}
 if(bleActiveGeneration.load()!=generation||otaCancel||
    (state!=OTA_CONFIRM&&state!=OTA_RUNNING)||
    (state==OTA_RUNNING&&millis()-lastPacket>30000))close("Сеанс BLE OTA прерван");
}
}
