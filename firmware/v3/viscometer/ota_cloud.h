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
namespace OtaCloud {
constexpr char BASE[]="https://mikeverx.github.io/viscometer-vzk03/firmware/";
constexpr size_t SLOT=0x1f0000;
bool canceled(){Guard g;return otaCancel||state!=OTA_RUNNING;}
void progress(unsigned p){Guard g;otaPct=p;}
void otaResult(const String& message){Guard g;otaGo=false;otaCancel=false;notice=message;enter(IDLE);}
bool version(const String& v,unsigned long& code){int a,b,c;char tail;if(sscanf(v.c_str(),"%d.%d.%d%c",&a,&b,&c,&tail)!=3||a<0||a>999||b<0||b>999||c<0||c>999)return false;code=(unsigned long)a*1000000UL+(unsigned long)b*1000UL+c;return true;}
bool hashValid(const String& s){if(s.length()!=64)return false;for(unsigned i=0;i<64;i++){char c=s[i];if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;}return true;}
bool downloadManifest(String& v,size_t& bytes,String& digest){
 WiFiClientSecure tls;tls.setCACert(OTA_ROOTS);HTTPClient http;http.setConnectTimeout(8000);http.setTimeout(8000);http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);http.useHTTP10(true);
 if(!http.begin(tls,String(BASE)+"manifest.txt"))return false;int rc=http.GET(),size=http.getSize();if(rc!=200||size<=0||size>200){http.end();return false;}String s=http.getString();http.end();if((int)s.length()!=size)return false;
 int a=s.indexOf('\n'),b=s.indexOf('\n',a+1),c=s.indexOf('\n',b+1);if(a<1||b<=a||c<=b)return false;v=s.substring(0,a);v.trim();String n=s.substring(a+1,b);n.trim();digest=s.substring(b+1,c);digest.trim();String target=s.substring(c+1);target.trim();if(target!=OTA_HARDWARE)return false;double d;unsigned long ver;if(!version(v,ver)||!parseNum(n,d)||floor(d)!=d||d<65536||d>SLOT||!hashValid(digest))return false;bytes=(size_t)d;return true;
}
String flash(const String& v,size_t bytes,const String& digest){
 const esp_partition_t* part=esp_ota_get_next_update_partition(nullptr);if(!part||bytes>part->size)return "OTA: нет подходящего второго раздела";
 WiFiClientSecure tls;tls.setCACert(OTA_ROOTS);HTTPClient http;http.setConnectTimeout(8000);http.setTimeout(8000);http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);http.useHTTP10(true);
 if(!http.begin(tls,String(BASE)+"vzk03-"+v+".bin"))return "OTA: HTTPS недоступен";int rc=http.GET();if(rc!=200||http.getSize()!=(int)bytes){http.end();return "OTA: файл или размер не совпадает с манифестом";}
 if(canceled()||!Update.begin(bytes,U_FLASH)){http.end();return "OTA: отмена или ошибка раздела";}
 mbedtls_sha256_context sha;mbedtls_sha256_init(&sha);bool ok=mbedtls_sha256_starts(&sha,0)==0;uint8_t buf[1024],hash[32];size_t done=0;uint32_t last=millis(),start=last;auto* stream=http.getStreamPtr();
 while(ok&&done<bytes&&!canceled()&&millis()-last<10000&&millis()-start<300000){int available=stream?stream->available():0;if(available<=0){if(!http.connected())break;delay(5);continue;}size_t wanted=min(min((size_t)available,sizeof(buf)),bytes-done);int n=stream->read(buf,wanted);if(n<=0){delay(1);continue;}last=millis();ok=mbedtls_sha256_update(&sha,buf,n)==0&&Update.write(buf,n)==(size_t)n;done+=n;progress((unsigned)(done*100/bytes));delay(1);}
 ok=ok&&done==bytes&&!canceled()&&mbedtls_sha256_finish(&sha,hash)==0;mbedtls_sha256_free(&sha);http.end();char computed[65];if(ok){for(unsigned i=0;i<32;++i)snprintf(computed+i*2,3,"%02x",hash[i]);ok=digest==computed;}
 if(!ok){Update.abort();return "OTA: обрыв, отмена или SHA-256 не совпадает; старая прошивка сохранена";}
 // The final confirmation/activation is short and no motor operation can start.
 if(canceled()){Update.abort();return "OTA отменено";}if(!Update.end(false))return "OTA: образ не активирован";
 return "";
}
}
void otaServiceLoop(){using namespace OtaCloud;{Guard g;if(!otaGo||state!=OTA_RUNNING)return;otaGo=false;}
 if(!otaReleaseSupported()){otaResult("OTA отключено: требуется проверка подписи и отката");return;}
 if(canceled()){otaResult("OTA отменено");return;}if(WiFi.status()!=WL_CONNECTED){otaResult("OTA: подключите домашний Wi-Fi");return;}
 // A valid clock is required for TLS certificate dates. No insecure TLS fallback.
 configTime(0,0,"pool.ntp.org","time.cloudflare.com");uint32_t start=millis();while(time(nullptr)<1700000000&&millis()-start<20000&&!canceled())delay(100);
 if(canceled()||time(nullptr)<1700000000){otaResult("OTA: время TLS не синхронизировано или отменено");return;}
 String v,sha;size_t bytes;if(!downloadManifest(v,bytes,sha)){otaResult("OTA: манифест не опубликован или недоступен по HTTPS");return;}unsigned long remote=0,current=0;String currentVersion(VERSION);int dash=currentVersion.indexOf('-');if(dash>0)currentVersion=currentVersion.substring(0,dash);
 if(!version(v,remote)||!version(currentVersion,current)||remote<=current){otaResult("OTA: новая версия не найдена");return;}
 String e=flash(v,bytes,sha);if(e.length()){otaResult(e);return;}delay(300);ESP.restart();
}
