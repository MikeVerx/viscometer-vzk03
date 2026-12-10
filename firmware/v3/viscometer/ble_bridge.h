#pragma once
// Included once after the shared HTTP API. Arduino ESP32 Core 3.3.10 BLE API.
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLESecurity.h>
#include <esp_gatt_defs.h>
#include <esp_attr.h>
#include <esp32-hal-bt.h>
#include <esp_bt_main.h>
#include <esp_heap_caps.h>

namespace BleBridge {
constexpr char SERVICE[]="4a3e0300-9508-45fa-a65f-1cc89d030001";
constexpr char RX[]="4a3e0300-9508-45fa-a65f-1cc89d030002";
constexpr char STOP[]="4a3e0300-9508-45fa-a65f-1cc89d030004";
constexpr char TX[]="4a3e0300-9508-45fa-a65f-1cc89d030003";
constexpr unsigned MAX_FRAME=768,CHUNK=240;
SemaphoreHandle_t mutex=nullptr;BLECharacteristic *tx=nullptr;BLEServer* device=nullptr;
String input,pending,output,header;uint32_t queuedAt=0,generation=0;bool busy=false,ready=false,advertise=false;
struct Lock{Lock(){xSemaphoreTake(mutex,portMAX_DELAY);}~Lock(){xSemaphoreGive(mutex);}};
int hex(char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;}
String decode(const String& s){String out;out.reserve(s.length());for(unsigned i=0;i<s.length();++i){char c=s[i];if(c=='+' ){out+=' ';continue;}if(c=='%'&&i+2<s.length()){int a=hex(s[i+1]),b=hex(s[i+2]);if(a>=0&&b>=0){char v=(char)(a*16+b);if(v==0)return "";out+=v;i+=2;continue;}}out+=c;}return out;}
bool params(const String& s){rpcParamCount=0;int a=0;while(a<(int)s.length()){if(rpcParamCount>=20)return false;int b=s.indexOf('&',a);if(b<0)b=s.length();int eq=s.indexOf('=',a);if(eq<a||eq>=b)return false;String k=decode(s.substring(a,eq)),v=decode(s.substring(eq+1,b));if(!k.length())return false;for(unsigned i=0;i<rpcParamCount;++i)if(rpcParams[i].key==k)return false;rpcParams[rpcParamCount++]={k,v};a=b+1;}return true;}
void handle(const String& frame,uint32_t age,uint32_t requestGeneration){
 rpcCapture.reset(0);rpcActive=true;rpcParamCount=0;rpcBleGeneration=requestGeneration;
 int space=frame.indexOf(' '),q=frame.indexOf('?');String method=space>0?frame.substring(0,space):String("");String path=space>0?frame.substring(space+1,q<0?frame.length():q):String("");
 bool valid=space>0&&(q<0||q>space)&&params(q<0?String(""):frame.substring(q+1));double off=0;
 if(valid&&apiHasArg("offset"))valid=argNum("offset",off,0,2000000)&&floor(off)==off;rpcCapture.reset((size_t)off);
 if(!valid)apiSend(400,"text/plain","Malformed request");
 else if(method=="POST"&&(age>600||bleStopRequested.load()))apiSend(408,"text/plain","Expired command; retry explicitly");
 else if(method=="POST"&&path=="/api/control"&&off==0)command();
 else if(method=="POST"&&path=="/wifi"&&off==0)wifiCommand();
 else if(method=="GET"&&path=="/api/live")live();
 else if(method=="GET"&&path=="/api/tick")liveTick();
 else if(method=="GET"&&path=="/api/history")hist();
 else if(method=="GET"&&path=="/api/report")reportMeta();
 else if(method=="GET"&&path=="/trace.csv")traceCsv();
 else if(method=="GET"&&path=="/reference.csv")refCsv();
 else if(method=="GET"&&path=="/export.csv")csv();
 else apiSend(404,"text/plain","Unknown RPC route");
 rpcActive=false;rpcParamCount=0;rpcBleGeneration=0;
}
struct RxCallbacks:BLECharacteristicCallbacks{
 void onWrite(BLECharacteristic* c) override {
  String msg=c->getValue();if(!msg.length()||msg.length()>244)return;Lock g;
  if(msg=="!"){if(busy)return;input="";output="";ready=false;tx->setValue("P");return;}
  if(msg[0]=='+'){if(!busy&&input.length()+msg.length()-1<=MAX_FRAME)input+=msg.substring(1);return;}
  if(msg=="="){if(busy||!input.length())return;pending=input;input="";queuedAt=millis();busy=true;ready=false;tx->setValue("P");return;}
  if(msg[0]=='?'&&ready){if(msg=="?"){tx->setValue(header);return;}if(msg=="?c"){uint32_t hash=2166136261u;for(unsigned i=0;i<output.length();++i)hash=(hash^(uint8_t)output[i])*16777619u;char checksum[10];snprintf(checksum,sizeof(checksum),"C%08lx",(unsigned long)hash);tx->setValue((const uint8_t*)checksum,9);return;}int comma=msg.indexOf(',');if(comma<2)return;double off,len;if(!parseNum(msg.substring(1,comma),off)||!parseNum(msg.substring(comma+1),len)||off<0||len<1||len>CHUNK||floor(off)!=off||floor(len)!=len||off>output.length())return;size_t n=min((size_t)len,(size_t)(output.length()-(size_t)off));tx->setValue((const uint8_t*)output.c_str()+(size_t)off,n);}
 }
};
struct StopCallbacks:BLECharacteristicCallbacks{void onWrite(BLECharacteristic* c) override{if(c->getValue()=="!"){Lock g;++generation;if(bleActiveGeneration.load())bleActiveGeneration.store(generation);pending="";input="";busy=ready=false;bleStopRequested.store(true);}}};
struct ServerCallbacks:BLEServerCallbacks{
 void onConnect(BLEServer*) override {Lock g;bleActiveGeneration.store(++generation);input="";pending="";output="";busy=ready=false;tx->setValue("P");}
 void onDisconnect(BLEServer*) override {Lock g;++generation;bleActiveGeneration.store(0);input="";pending="";output="";busy=ready=false;advertise=true;}
};
}
namespace BleBridge {
constexpr uint32_t STARTUP_MAGIC = 0x565A4B00;
constexpr uint32_t STARTUP_WINDOW_MS = 10000;
enum StartupStage : uint8_t {
 Mutex, Controller, Authentication, Capability, KeySize, InitKey, RespKey, PassKey, Encryption, Server, Service, Stop, Rx, Tx, Permissions, ServiceStart, Advertiser, AdvertisingConfig, AdvertisingStart, StartupWindow, BtControllerStart, BluedroidInit, BluedroidEnable, WifiStartup, BleOnlyBoot, StageCount
};
constexpr const char* STAGE_NAMES[] = {
 "mutex create",
 "BLEDevice::init",
 "security authentication mode",
 "security IO capability",
 "security key size",
 "security initiator keys",
 "security responder keys",
 "security passkey",
 "security encryption level",
 "GATT server create",
 "GATT service create",
 "STOP characteristic create",
 "RX characteristic create",
 "TX characteristic create",
 "GATT permissions and callbacks",
 "GATT service start",
 "advertiser get",
 "advertising configure",
 "advertising start",
 "post-advertising startup window",
 "btStart before Wi-Fi",
 "esp_bluedroid_init before Wi-Fi",
 "esp_bluedroid_enable before Wi-Fi",
 "Wi-Fi setup after BLE stack init",
 "BLE-only boot before GATT setup"
};
static_assert(sizeof(STAGE_NAMES) / sizeof(STAGE_NAMES[0]) == StageCount);
// A single RTC word keeps the marker and last entered stage together across resets.
RTC_NOINIT_ATTR volatile uint32_t startupMarker;
uint32_t advertisingSince = 0;
bool started = false;
bool stackReady = false;

void recordStage(StartupStage stage) {
 startupMarker = STARTUP_MAGIC | stage;
 __sync_synchronize();
 Serial.printf("BLE: enter %u %s\n", static_cast<unsigned>(stage), STAGE_NAMES[stage]);
}

const char* begin() {
 recordStage(Mutex);
 mutex = xSemaphoreCreateMutex();
 if (!mutex) return "mutex";
 recordStage(Authentication);
 BLESecurity::setAuthenticationMode(ESP_LE_AUTH_REQ_SC_MITM_BOND);
 recordStage(Capability);
 BLESecurity::setCapability(ESP_IO_CAP_OUT);
 recordStage(KeySize);
 BLESecurity::setKeySize(16);
 recordStage(InitKey);
 BLESecurity::setInitEncryptionKey();
 recordStage(RespKey);
 BLESecurity::setRespEncryptionKey();
 recordStage(PassKey);
 BLESecurity::setPassKey(true,pairPin);
 recordStage(Encryption);
 BLESecurity::setEncryptionLevel(ESP_BLE_SEC_ENCRYPT_MITM);
 recordStage(Server);
 device = BLEDevice::createServer();
 if (!device) return "server";
 recordStage(Service);
 BLEService* service = device->createService(SERVICE);
 if (!service) return "service";
 recordStage(Stop);
 auto* stop = service->createCharacteristic(STOP, BLECharacteristic::PROPERTY_WRITE);
 recordStage(Rx);
 auto* rx = service->createCharacteristic(BleBridge::RX, BLECharacteristic::PROPERTY_WRITE);
 recordStage(Tx);
 tx = service->createCharacteristic(BleBridge::TX, BLECharacteristic::PROPERTY_READ);
 if (!stop || !rx || !tx) return "characteristics";
 recordStage(Permissions);
 stop->setAccessPermissions(ESP_GATT_PERM_WRITE_ENC_MITM);
 stop->setCallbacks(new StopCallbacks());
 rx->setAccessPermissions(ESP_GATT_PERM_WRITE_ENC_MITM);tx->setAccessPermissions(ESP_GATT_PERM_READ_ENC_MITM);
 rx->setCallbacks(new RxCallbacks());
 tx->setValue("P");
 recordStage(ServiceStart);
 if (!service->start()) return "service start";
 device->setCallbacks(new ServerCallbacks());
 recordStage(Advertiser);
 auto* ad = BLEDevice::getAdvertising();
 if (!ad) return "advertiser";
 recordStage(AdvertisingConfig);
 ad->addServiceUUID(SERVICE);
 ad->setScanResponse(true);
 recordStage(AdvertisingStart);
 return ad->start() ? nullptr : "advertising start";
}
}

void prepareBleBeforeWifi() {
 using namespace BleBridge;
 const auto reset = esp_reset_reason();
 const uint32_t previous = startupMarker;
 const unsigned stage = previous & 0xff;
 if (reset != ESP_RST_POWERON && reset != ESP_RST_BROWNOUT &&
     (previous & 0xffffff00U) == STARTUP_MAGIC && stage < StageCount) {
  Serial.printf("BLE: startup skipped after reset (%d); last entered stage=%u %s; power-cycle to retry\n",
                static_cast<int>(reset), stage, STAGE_NAMES[stage]);
  return;
 }
 constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
 Serial.printf("BLE: before Wi-Fi; core=%d internal heap=%u largest block=%u\n",
               static_cast<int>(xPortGetCoreID()),
               static_cast<unsigned>(heap_caps_get_free_size(caps)),
               static_cast<unsigned>(heap_caps_get_largest_free_block(caps)));
 // These are the same guarded ESP32/Bluedroid calls used by Arduino-ESP32 3.3.10.
 recordStage(BtControllerStart);
 if (!btStart()) {
  startupMarker = 0;
  Serial.println("BLE: btStart returned false");
  return;
 }
 recordStage(BluedroidInit);
 auto error = esp_bluedroid_init();
 if (error == ESP_OK) {
  recordStage(BluedroidEnable);
  error = esp_bluedroid_enable();
 }
 if (error != ESP_OK) {
  startupMarker = 0;
  Serial.printf("BLE: Bluedroid startup returned %s\n", esp_err_to_name(error));
  return;
 }
 recordStage(Controller);
 if (!BLEDevice::init(apName)) {
  startupMarker = 0;
  Serial.println("BLE: BLEDevice::init returned false");
  return;
 }
 stackReady = true;
 recordStage(BleOnlyBoot);
}

void startBle() {
 using namespace BleBridge;
 if (!stackReady) return;
 constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
 Serial.printf("BLE: before GATT; core=%d internal heap=%u largest block=%u\n",
               static_cast<int>(xPortGetCoreID()),
               static_cast<unsigned>(heap_caps_get_free_size(caps)),
               static_cast<unsigned>(heap_caps_get_largest_free_block(caps)));
 if (const char* error = begin()) {
  startupMarker = 0;
  Serial.printf("BLE: startup failed at %s\n", error);
  return;
 }
 recordStage(StartupWindow);
 advertisingSince = millis();
 started = true;
 Serial.println("BLE: advertising requested");
}
void bleServiceLoop(){using namespace BleBridge;if(!started)return;
 if (startupMarker && millis() - advertisingSince >= STARTUP_WINDOW_MS) {
  startupMarker = 0;
  Serial.println("BLE: startup window completed");
 }
 String frame;uint32_t stamp=0,gen=0;bool adv=false;{Lock g;if(advertise){advertise=false;adv=true;}if(busy&&pending.length()){frame=pending;pending="";stamp=queuedAt;gen=generation;}}
 if(adv)BLEDevice::startAdvertising();if(!frame.length())return;handle(frame,millis()-stamp,gen);{Lock g;if(gen==generation){output=rpcCapture.body;
 if(rpcCapture.failed||output.length()!=rpcCapture.body.length()){
   output="BLE response allocation failed";
   rpcCapture.status=503;rpcCapture.total=output.length();
 }
 header=String("R")+String(rpcCapture.status)+","+String((unsigned)rpcCapture.total)+","+String(output.length());ready=true;busy=false;tx->setValue(header);}}
}
