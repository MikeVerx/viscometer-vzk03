#pragma once
// OTA is explicitly authorized on the physical panel. Only the fixed project
// origin is trusted; no URL supplied by a remote client is ever downloaded.
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include <time.h>
#include "ota_roots.h"
#include "ota_bench_crypto.h"
namespace OtaCloud {
constexpr char BASE[]="https://mikeverx.github.io/viscometer-vzk03/firmware/signed/";
String releaseUrl(const char* file){return String(BASE)+OTA_HARDWARE+"/"+file;}
bool canceled(){Guard g;return otaCancel||state!=OTA_RUNNING;}
void progress(unsigned p){Guard g;otaPct=p;}
void otaResult(const String& message){Guard g;otaGo=false;otaCancel=false;otaPendingVersion="";otaPendingDigest="";notice=message;enter(IDLE);}
size_t download(const char* file,uint8_t* data,size_t capacity){
 WiFiClientSecure tls;tls.setCACert(OTA_ROOTS);HTTPClient http;
 http.setConnectTimeout(8000);http.setTimeout(8000);
 http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);http.useHTTP10(true);
 if(!http.begin(tls,releaseUrl(file)))return 0;
 const int rc=http.GET(),size=http.getSize();
 const size_t read=rc==200&&size>0&&static_cast<size_t>(size)<=capacity?
   http.getStream().readBytes(data,size):0;
 http.end();
 return read==static_cast<size_t>(size)?read:0;
}

bool downloadManifest(OtaManifest::Release& release){
 uint8_t text[OtaManifest::MAX_TEXT],signature[OtaManifest::MAX_SIGNATURE];
 const size_t size=download("manifest.txt",text,sizeof(text));
 if(!size||canceled())return false;
 const size_t signatureSize=download("manifest.sig",signature,sizeof(signature));
 return OtaManifest::verifiedRelease(text,size,signature,signatureSize,OTA_HARDWARE,
                                     OtaBench::verifyReleaseSignature,release);
}
String flash(const OtaManifest::Release& release){
 const auto bytes=release.bytes;
 const esp_partition_t* part=esp_ota_get_next_update_partition(nullptr);if(!part||bytes>part->size)return "OTA: нет подходящего второго раздела";
 WiFiClientSecure tls;tls.setCACert(OTA_ROOTS);HTTPClient http;http.setConnectTimeout(8000);http.setTimeout(8000);http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);http.useHTTP10(true);
 const String filename=String("vzk03-")+release.version+".bin";
 if(!http.begin(tls,releaseUrl(filename.c_str())))return "OTA: HTTPS недоступен";int rc=http.GET();if(rc!=200||http.getSize()!=(int)bytes){http.end();return "OTA: файл или размер не совпадает с манифестом";}
 if(canceled()||!Update.begin(bytes,U_FLASH)){http.end();return "OTA: отмена или ошибка раздела";}
 mbedtls_sha256_context sha;mbedtls_sha256_init(&sha);bool ok=mbedtls_sha256_starts(&sha,0)==0;uint8_t buf[1024],hash[32];size_t done=0;uint32_t last=millis(),start=last;auto* stream=http.getStreamPtr();
 while(ok&&done<bytes&&!canceled()&&millis()-last<10000&&millis()-start<300000){int available=stream?stream->available():0;if(available<=0){if(!http.connected())break;delay(5);continue;}size_t wanted=min(min((size_t)available,sizeof(buf)),bytes-done);int n=stream->read(buf,wanted);if(n<=0){delay(1);continue;}last=millis();ok=mbedtls_sha256_update(&sha,buf,n)==0&&Update.write(buf,n)==(size_t)n;done+=n;progress((unsigned)(done*100/bytes));delay(1);}
 ok=ok&&done==bytes&&!canceled()&&mbedtls_sha256_finish(&sha,hash)==0;mbedtls_sha256_free(&sha);http.end();
 if(ok)ok=OtaManifest::imageMatches(release,done,hash);
 if(!ok){Update.abort();return "OTA: обрыв, отмена или SHA-256 не совпадает; старая прошивка сохранена";}
 // The final confirmation/activation is short and no motor operation can start.
 if(canceled()){Update.abort();return "OTA отменено";}if(!Update.end(false))return "OTA: образ не активирован";
 return "";
}
}
void otaServiceLoop(){
 using namespace OtaCloud;
 String authorizedVersion,authorizedDigest;
 {Guard g;if(!otaGo||state!=OTA_RUNNING)return;otaGo=false;authorizedVersion=otaPendingVersion;authorizedDigest=otaPendingDigest;}
 if(!otaReleaseSupported()){otaResult("OTA отключено: требуется проверка подписи и отката");return;}
 if(canceled()){otaResult("OTA отменено");return;}if(WiFi.status()!=WL_CONNECTED){otaResult("OTA: подключите домашний Wi-Fi");return;}
 // A valid clock is required for TLS certificate dates. No insecure TLS fallback.
 configTime(0,0,"pool.ntp.org","time.cloudflare.com");uint32_t start=millis();while(time(nullptr)<1700000000&&millis()-start<20000&&!canceled())delay(100);
 if(canceled()||time(nullptr)<1700000000){otaResult("OTA: время TLS не синхронизировано или отменено");return;}
 OtaManifest::Release release;
 if(!downloadManifest(release)){otaResult("OTA: подпись или манифест недействительны");return;}
 if(authorizedVersion!=release.version||!OtaManifest::digestMatchesHex(release,authorizedDigest.c_str(),authorizedDigest.length())){
  otaResult("OTA: выпуск изменился, подтвердите новый выпуск");return;
 }
 unsigned long remote=0,current=0;String currentVersion(VERSION);int dash=currentVersion.indexOf('-');if(dash>0)currentVersion=currentVersion.substring(0,dash);
 if(!OtaManifest::versionCode(release.version,strlen(release.version),remote)||
    !OtaManifest::versionCode(currentVersion.c_str(),currentVersion.length(),current)||remote<=current){otaResult("OTA: новая версия не найдена");return;}
 String e=flash(release);if(e.length()){otaResult(e);return;}delay(300);ESP.restart();
}
