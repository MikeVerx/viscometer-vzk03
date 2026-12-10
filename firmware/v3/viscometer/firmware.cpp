#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <HX711.h>
#include <esp_arduino_version.h>
#include <soc/gpio_reg.h>
#include <soc/soc.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <math.h>
#include <stdlib.h>
#include <atomic>
#include <initializer_list>
#include <utility>
#include <new>
#include "config.h"
#include "motion_core.h"
#include "revolution_diagnostics.h"
#include "viscosity.h"
#include "page.h"
#include "wifi_qr.h"
#include "rpc_capture.h"
#ifndef VZK_ENABLE_BLE
#define VZK_ENABLE_BLE 1
#endif
#ifndef VZK_HOST_TEST
#include <esp_system.h>
#include <driver/pulse_cnt.h>
#include <driver/gpio.h>
#include <esp_ota_ops.h>
#include "ota_first_boot.h"

// Override the Arduino core's weak hook; do not mark a pending image valid in initArduino().
extern "C" bool verifyRollbackLater(){return true;}
#endif

U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0,U8X8_PIN_NONE);
HX711 scale; Preferences prefs; WebServer server(80); DNSServer dns;
SemaphoreHandle_t stateMutex=nullptr;
struct Guard {Guard(){xSemaphoreTake(stateMutex,portMAX_DELAY);}~Guard(){xSemaphoreGive(stateMutex);}};
enum State { WIFI_CHECK,WIFI_BANNER,IDLE,MENU,INFO,CAL_EMPTY,CAL_LOAD,CAL_HOME,CAL_HEIGHT,CUP,LOWER,ZERO,RAMP,SETTLE,MEASURE,RETURN_HOME,FAULT,REF_HOME,ROTOR_TEST,TEST_HOLD,OTA_CONFIRM,OTA_RUNNING };
const char* names[]={"wifi_check","wifi","idle","menu","info","cal_empty","cal_load","cal_home","cal_height","cup","lower","zero","ramp","settle","measure","return","fault","ref_home","rotor_test","test_hold","ota_confirm","ota_running"};
State state=IDLE;
String apName,errorText,notice;String apPass="visco1234";
bool localWebEnabled=true;
uint8_t wifiMatrix[WifiQR::N][WifiQR::N];bool qrReady=false;
constexpr uint32_t TARE_WAIT_MS=5000,TARE_SAMPLE_MS=5000;
uint32_t peakLiftRate=0,lastReturnMs=0;uint32_t returnStarted=0;
unsigned netErrors=0;uint32_t pairPin=123456;
std::atomic<bool> bleStopRequested{false};
std::atomic<uint32_t> bleActiveGeneration{0};
uint32_t rpcBleGeneration=0,finiteJogGeneration=0;
FiniteJogTicket finiteJogTicket;
#ifndef VZK_HOST_TEST
std::atomic<bool> otaBootMotionLocked{false},otaBootTransportReady{false};
bool otaBootPending=false,otaBootSetupReady=false;
uint32_t otaBootStarted=0;
#endif
bool otaGo=false,otaCancel=false;unsigned otaPct=0;
uint32_t stateAt=0,lastDraw=0,lastRaw=0,sampleSeq=0,usedSeq=0;
float rotorTarget=100,testRPM=10,setupRPM=DEFAULT_SETUP_RPM,workRPM=DEFAULT_WORK_RPM,rotorActual=0,mass=NAN,deltaGrams=NAN,result=NAN;
long raw=0,emptyRaw=0,workHeight=0,setupLowerAt=0;
bool homed=false,setupLowerKnown=false,heightValid=false,settingLower=false,reverseRotor=false,storageOK=false;
int32_t scaleOffset=DEFAULT_SCALE_OFFSET;float scaleFactor=DEFAULT_SCALE_FACTOR;
struct ScaleCal{int32_t offset;float factor;};
struct FluidCal {uint32_t magic;double k,noise;float lo,hi,ref,temp,residual;int32_t height;uint8_t reverse,pointsCount;uint16_t settle,duration;RefPoint points[MAX_POINTS];};
constexpr uint32_t CAL_MAGIC=0x565A3204, PREVIOUS_CAL_MAGIC=0x565A3203, LEGACY_CAL_MAGIC=0x565A3202;
FluidCal fluid={};bool fluidValid=false,refRun=false;unsigned fluidWarnings=0;
String qualityText(unsigned w){String s="";if(w&1)s+=" слабый/шумный сигнал;";if(w&2)s+=" немонотонность;";if(w&4)s+=" нелинейность;";if(w&8)s+=" неполные окна;";return s;}
float refVisc=378,refTemp=22,measurementTemp=22;float speeds[MAX_POINTS]={10,25,50,100,150};unsigned pointCount=5,pointIndex=0,refCount=0;uint32_t settleMs=5000,measureMs=10000;
constexpr uint32_t SAMPLE_MEASUREMENT_MS=10000;
uint32_t pointDuration(){return refRun?measureMs:SAMPLE_MEASUREMENT_MS;}
RefPoint refPoints[MAX_POINTS]={};Stats tareStats,pointStats,secondStats,blockStats,tareBlock,tareBlocks,telemetryStats;double zeroRaw=0,zeroNoise=0;float low=NAN,high=NAN;unsigned secondSlot=0,tareSlot=0;bool missingBlock=false,tareMissing=false;uint32_t telemetryAt=0;double displayMass=NAN;float rampFrom=0,rampTo=0;uint32_t rampMs=0,lastRotorUpdate=0;
struct RawSample{int32_t value;uint16_t ms;uint8_t point,pad;};
RawSample* refSamples=nullptr;size_t rawCapacity=0,rawCount=0;bool rawComplete=false,rawTruncated=false;double refZeroRaw=0;
// Snapshots are taken at the start of each run, not reconstructed from later settings.
struct RunMeta {uint32_t id=0;int32_t height=0,offset=0;float factor=0,ref=0,temp=0,refTemp=0,rpm=0;double zero=NAN,zeroSD=NAN,k=NAN,residual=NAN;float lo=0,hi=0;uint16_t settle=0,duration=0;bool reverse=false,accepted=false,finished=false;};
RunMeta refMeta,measureMeta;uint32_t runId=0;String refReason,measureReason;
constexpr unsigned MAX_SERIES=10;
constexpr unsigned ZERO_WINDOWS=TARE_SAMPLE_MS/1000;
struct ZeroWindow { double mean=NAN; unsigned count=0; };
struct SeriesPoint {
 double before=NAN,after=NAN,raw=NAN,span=NAN,turnMean=NAN,estimate=NAN;
 unsigned turns=0,beforeN=0,afterN=0,rawN=0;
 bool beforeComplete=false,afterComplete=false,stepCounted=false;
 ZeroWindow zero[2][2][ZERO_WINDOWS]; // before/after × attempt × second
 unsigned attempts[2]={};
 String reason;

};
SeriesPoint series[MAX_SERIES];
// Two most recent completed series in RAM; the working series is independent.
constexpr unsigned SERIES_HISTORY=2;
struct SavedSeries {
 RunMeta meta;
 unsigned requested=0;
 SeriesPoint points[MAX_SERIES];
};
SavedSeries* savedSeries=nullptr;
unsigned nextSavedSeries=0;
unsigned seriesSize=0,seriesDone=0,zeroRetry=0;
bool seriesActive=false,afterStop=false;
RevolutionDiagnostics::Accumulator rotation(STEPS_PER_REV,1);
void finishSeries(const String& reason);
void recordInterruptedSeries(const String& reason);
FluidCal measureCal={};
struct BlockSample {float delta;uint16_t n;uint8_t point,second;};
BlockSample refBlocks[MAX_POINTS*15],measureBlocks[15];unsigned refBlockCount=0,measureBlockCount=0;
double refRawNoise[MAX_POINTS]={};unsigned refSeconds[MAX_POINTS]={};bool refIncomplete[MAX_POINTS]={};
RawSample measureSamples[15*90];size_t measureRawCount=0;
struct Result {unsigned id;float low,mean,high,rpm,temp;RunMeta meta;uint8_t secondsCount;float seconds[15];uint8_t quality;};constexpr unsigned HISTORY_MAX=200;Result history[HISTORY_MAX];unsigned count=0;
int menuIndex=0;String serialLine;
struct Key{Key(int p):pin(p){} int pin;bool stable=false,previous=false;uint32_t changed=0;bool pressed=false;};Key keys[]={{KEY_BACK},{KEY_UP},{KEY_DOWN},{KEY_OK}};

// Hardware timer: continuous STEP generation and a local (not HTTP polling) safety lease.
// ISR owns pulse edges and counted position. Network cannot generate or restart a pulse train.
portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;hw_timer_t* liftTimer=nullptr;
StepClock clockZ;volatile int liftDir=0;volatile int32_t position=0;
volatile uint32_t rotorLease=0;volatile bool rotorWatchdogFault=false;
uint32_t lastRamp=0,moveRate=0,targetRate=0;bool rotorAttached=false;
enum Owner{NONE,WEB_JOG,KEY_JOG,AUTO_MOVE,FINITE_JOG};Owner owner=NONE;uint32_t jogToken=0;
void IRAM_ATTR liftTick(){
  portENTER_CRITICAL_ISR(&mux);
  int edge=clockZ.tick(TICK_HZ);
  if(edge>0){REG_WRITE(GPIO_OUT_W1TS_REG,1UL<<LIFT_S);position+=liftDir;}
  else if(edge<0)REG_WRITE(GPIO_OUT_W1TC_REG,1UL<<LIFT_S);
  if(rotorLease && --rotorLease==0){REG_WRITE(GPIO_OUT_W1TS_REG,1UL<<ROTOR_E);rotorWatchdogFault=true;}
  portEXIT_CRITICAL_ISR(&mux);
}
long pos(){portENTER_CRITICAL(&mux);long p=position;portEXIT_CRITICAL(&mux);return p;}
long stepsLeft(){portENTER_CRITICAL(&mux);long p=clockZ.remaining;portEXIT_CRITICAL(&mux);return p;}
bool moving(){return stepsLeft()>0;}
void stopLift(){portENTER_CRITICAL(&mux);clockZ.remaining=0;clockZ.lease=0;clockZ.expired=false;portEXIT_CRITICAL(&mux);owner=NONE;jogToken=0;moveRate=0;if(!HOLD_LIFT)digitalWrite(LIFT_E,HIGH);}
void reanchor(){stopLift();portENTER_CRITICAL(&mux);position=0;portEXIT_CRITICAL(&mux);homed=true;}
void forgetZReferences(){homed=false;setupLowerKnown=false;}
uint32_t ticksFor(uint32_t ms){return ms*(TICK_HZ/1000);}
void renewLift(uint32_t ms){portENTER_CRITICAL(&mux);if(clockZ.remaining>0&&!clockZ.expired)clockZ.lease=ticksFor(ms);portEXIT_CRITICAL(&mux);}
bool liftMove(int dir,long steps,float rpm,Owner who,uint32_t token=0){
  if(!storageOK||!liftTimer||moving()||rotorActual>0||steps<=0||rpm<1||rpm>LIFT_MAX)return false;
  // Counted envelope. Before Set Up it is relative to power-on; it is not a physical limit.
  long p=pos();long minPos=homed?0:-MAX_TRAVEL,maxPos=setupLowerKnown?setupLowerAt:MAX_TRAVEL;
  long room=dir<0?p-minPos:maxPos-p;if(room<=0)return false;steps=min(steps,room);
  stopLift();delayMicroseconds(30);digitalWrite(LIFT_D,dir<0?UP_LEVEL:!UP_LEVEL);digitalWrite(LIFT_E,LOW);delayMicroseconds(10);
  targetRate=(uint32_t)lroundf(rpm*STEPS_PER_REV/60.0f);moveRate=min(targetRate,(uint32_t)200);peakLiftRate=moveRate;lastRamp=millis();
  owner=who;jogToken=token;
  portENTER_CRITICAL(&mux);liftDir=dir;clockZ.reset(steps,moveRate,ticksFor(who==WEB_JOG?JOG_LEASE_MS:who==KEY_JOG?LOCAL_LEASE_MS:300),true);portEXIT_CRITICAL(&mux);return true;
}
void advanceLift(){
  if(owner==NONE)return;
  bool expired;long left;portENTER_CRITICAL(&mux);expired=clockZ.expired;left=clockZ.remaining;portEXIT_CRITICAL(&mux);
  if(expired||left<=0)return;
  if(owner==AUTO_MOVE||owner==FINITE_JOG)renewLift(300);
  uint32_t now=millis(),dt=now-lastRamp;if(dt<10)return;lastRamp=now;dt=min(dt,(uint32_t)50);
  uint32_t goal=min(targetRate,max((uint32_t)150,(uint32_t)sqrt(2.0*LIFT_ACCEL*left)));
  uint32_t change=max((uint32_t)1,(uint32_t)(LIFT_ACCEL*dt/1000));if(moveRate<goal)moveRate=min(goal,moveRate+change);else if(moveRate>goal)moveRate=moveRate-goal>change?moveRate-change:goal;
  peakLiftRate=max(peakLiftRate,moveRate);portENTER_CRITICAL(&mux);clockZ.rate=moveRate;portEXIT_CRITICAL(&mux);
}
void rotorStop(){
  digitalWrite(ROTOR_E,HIGH);
  portENTER_CRITICAL(&mux);rotorLease=0;rotorWatchdogFault=false;portEXIT_CRITICAL(&mux);
  if(rotorAttached){
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(ROTOR_S,0);
#else
    ledcWrite(0,0);
#endif
  }
  rotorActual=0;
}
bool rotor(float rpm){
  if(rpm<=0){rotorStop();return true;}if(moving()||!isfinite(rpm)||rpm>ROTOR_MAX)return false;
  if(rotorActual>0&&fabsf(rotorActual-rpm)<0.02f)return true;
  digitalWrite(ROTOR_D,reverseRotor?!ROTOR_DIR:ROTOR_DIR);
  uint32_t hz=max((uint32_t)1,(uint32_t)lroundf(rpm*STEPS_PER_REV/60.0f));
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  if(!rotorAttached)rotorAttached=ledcAttach(ROTOR_S,hz,8);
  if(!rotorAttached||!ledcChangeFrequency(ROTOR_S,hz,8)||!ledcWrite(ROTOR_S,128)){rotorStop();return false;}
#else
  if(!ledcSetup(0,hz,8)){rotorStop();return false;}
  if(!rotorAttached){ledcAttachPin(ROTOR_S,0);rotorAttached=true;}ledcWrite(0,128);
#endif
  bool fault;portENTER_CRITICAL(&mux);fault=rotorWatchdogFault;if(!fault){rotorLease=ticksFor(500);digitalWrite(ROTOR_E,LOW);}portEXIT_CRITICAL(&mux);
  if(fault){rotorStop();return false;}rotorActual=rpm;return true;
}
void enter(State s){state=s;stateAt=millis();}
void halt(const String& reason,bool fault){
 if(refRun&&!refMeta.finished){refMeta.finished=true;refReason=reason+(fluidValid?String("; прежняя калибровка сохранена"):String("; активной калибровки нет"));}else if(!refRun&&measureMeta.id&&!measureMeta.finished&&(state==LOWER||state==ZERO||state==RAMP||state==SETTLE||state==MEASURE)){measureMeta.finished=true;measureReason=reason;}
 if(seriesActive){recordInterruptedSeries(reason);finishSeries(reason);}
 bool interruptedAuto=owner==AUTO_MOVE&&moving();rotorStop();stopLift();if(interruptedAuto)forgetZReferences();refRun=false;errorText=fault?reason:String("");notice=reason;enter(fault?FAULT:IDLE);}
void fail(const String& msg){halt(msg,true);}
void abortRun(){finiteJogTicket.invalidate();halt("Остановлено",false);}
void invalidateFluid(){fluidValid=false;fluidWarnings=0;result=NAN;if(storageOK)prefs.remove("fluid32");}
bool scaleFresh(){return sampleSeq>0&&millis()-lastRaw<=500;}
bool rawOK(){return raw>-8388600L&&raw<8388600L;}
bool scaleSafe(){return scaleFresh()&&rawOK()&&fabs(mass)<90.0f;}
void telemetrySample(uint32_t now,long value){
 if(!telemetryStats.n)telemetryAt=now;
 if(now-telemetryAt>=1000){displayMass=(telemetryStats.mean-scaleOffset)/scaleFactor;telemetryStats.clear();telemetryAt=now;}
 telemetryStats.push(value);
}
void readScale(){if(!scale.is_ready())return;raw=scale.read();lastRaw=millis();++sampleSeq;mass=(raw-scaleOffset)/scaleFactor;telemetrySample(lastRaw,raw);}
bool sample(Stats& s){if(sampleSeq==usedSeq||!rawOK())return false;usedSeq=sampleSeq;s.push(raw);return true;}
bool idleForSetup(){return state==IDLE||state==WIFI_CHECK||state==WIFI_BANNER||state==FAULT;}
static_assert(SETUP_JOG_MAX_RPM <= LIFT_SETUP_MAX, "Setup jog exceeds the setup lift speed limit");
ZReferences zReferences(){return {homed,setupLowerKnown,(int32_t)setupLowerAt};}
bool saveZSpan(long span,bool& changed){
 changed=!heightValid||workHeight!=span;
 if(!changed)return true;
 if(!storageOK||prefs.putLong("heightTMC",span)!=sizeof(long))return false;
 invalidateFluid();workHeight=span;heightValid=true;return true;
}
bool setUp(bool restore=false){
 if(!idleForSetup()&&state!=CAL_HOME&&state!=REF_HOME)return false;
 if(moving()||rotorActual>0)return false;
 auto refs=planSetUp(zReferences(),pos(),MAX_TRAVEL);
 if(!refs.ok)return false;
 // The legacy explicit restore command reuses the saved span, not a stored coordinate.
 if(!refs.next.lower&&restore&&heightValid){refs.next.lower=true;refs.next.lowerAt=workHeight;}
 bool changed=false;
 if(refs.next.lower&&!saveZSpan(refs.next.lowerAt,changed))return false;
 reanchor();setupLowerKnown=refs.next.lower;setupLowerAt=refs.next.lowerAt;settingLower=!setupLowerKnown;
 enter(IDLE);notice=changed?"Верх изменён; требуется калибровка вязкости":setupLowerKnown?"Верх сохранён, низ не изменён":"Верх сохранён. Выставьте низ.";return true;
}
bool setDown(){
 if((state!=IDLE&&state!=CAL_HEIGHT&&state!=WIFI_BANNER)||moving()||rotorActual>0||!storageOK)return false;
 const auto refs=planSetDown(zReferences(),pos(),MAX_TRAVEL);
 if(!refs.ok)return false;
 bool changed=false;
 if(refs.next.upper&&!saveZSpan(refs.next.lowerAt,changed))return false;
 setupLowerKnown=true;setupLowerAt=refs.next.lowerAt;settingLower=false;
 enter(IDLE);notice=!refs.next.upper?"Низ сохранён до выключения. Выставьте верх.":changed?"Низ изменён; требуется калибровка вязкости":"Низ сохранён, верх не изменён";return true;
}
bool boundsReady(){const auto p=pos();return homed&&setupLowerKnown&&heightValid&&!settingLower&&p>=0&&p<=workHeight;}
float jogRPM(){return boundsReady()?workRPM:setupRPM;}
bool jog(int d,Owner who,uint32_t token=0){if(!idleForSetup()&&state!=CAL_HOME&&state!=CAL_HEIGHT&&state!=REF_HOME)return false;if(rotorActual>0||moving())return false;if(idleForSetup())enter(IDLE);return liftMove(d,MAX_TRAVEL,jogRPM(),who,token);}
void startRamp(float target,State s){rampFrom=rotorActual;rampTo=target;rampMs=1000+(uint32_t)(10*fabsf(target-rampFrom));lastRotorUpdate=millis()-30;enter(s);}
void beginZero(){tareStats.clear();tareBlock.clear();tareBlocks.clear();tareSlot=0;tareMissing=false;usedSeq=sampleSeq;enter(ZERO);}
void returnTop(){float speed=workRPM;rotorStop();refRun=false;if(!boundsReady()){fail("Подъём: положение не подтверждено");return;}returnStarted=millis();enter(RETURN_HOME);if(pos()>0&&!liftMove(-1,pos(),speed,AUTO_MOVE))fail("Подъём недоступен");}
String runError(bool reference,float rpm){if(state!=IDLE||moving()||rotorActual>0)return "Прибор занят";if(!storageOK||!liftTimer)return "Ошибка памяти или таймера";if(!boundsReady())return "Задайте Set Up и Set Down";if(!scaleSafe())return "HX711: нет сигнала или перегрузка";if(!reference&&(!fluidValid||rpm<fluid.lo||rpm>fluid.hi||!isfinite(empiricalSensitivity(fluid.points,fluid.pointsCount,fluid.ref,rpm))||empiricalSensitivity(fluid.points,fluid.pointsCount,fluid.ref,rpm)==0))return "Нет калибровки для этих RPM";if(!reference&&count>=HISTORY_MAX)return "История заполнена: выгрузите CSV";return "";}
constexpr float AUTO_DESCENT_RPM = 100.0f;
static_assert(AUTO_DESCENT_RPM <= LIFT_MAX, "Automatic descent exceeds the lift speed limit");
bool beginRun(bool reference,unsigned runs=0){String e=runError(reference,rotorTarget);if(e.length()){notice=e;return false;}
  if(!reference&&runs&&!savedSeries){
    savedSeries=new(std::nothrow) SavedSeries[SERIES_HISTORY];
    if(!savedSeries){notice="Недостаточно памяти для архива серий";return false;}
  }
  refRun=reference;pointIndex=0;refCount=reference?0:refCount;result=NAN;deltaGrams=NAN;notice=reference?"Автокалибровка началась":"Промер начался";
  RunMeta m;m.id=++runId;m.height=workHeight;m.offset=scaleOffset;m.factor=scaleFactor;m.ref=reference?refVisc:fluid.ref;m.temp=reference?refTemp:measurementTemp;m.refTemp=reference?refTemp:fluid.temp;m.rpm=reference?0:rotorTarget;m.k=reference?NAN:empiricalSensitivity(fluid.points,fluid.pointsCount,fluid.ref,rotorTarget);m.residual=reference?NAN:fluid.residual;m.lo=reference?speeds[0]:fluid.lo;m.hi=reference?speeds[pointCount-1]:fluid.hi;m.settle=settleMs/1000;m.duration=pointDuration()/1000;m.reverse=reverseRotor;
  if(reference){refMeta=m;refReason="В процессе";refBlockCount=0;for(unsigned i=0;i<MAX_POINTS;i++){refRawNoise[i]=NAN;refSeconds[i]=0;refIncomplete[i]=false;}}else{measureMeta=m;measureReason="В процессе";measureCal=fluid;measureRawCount=measureBlockCount=0;
    seriesSize=runs;seriesDone=zeroRetry=0;seriesActive=runs>0;afterStop=false;
    if(seriesActive)for(auto& item:series)item=SeriesPoint{};
  }
  enter(LOWER);long d=workHeight-pos();if(d>0){if(!liftMove(1,d,AUTO_DESCENT_RPM,AUTO_MOVE)){fail("Опускание недоступно");return false;}}else beginZero();return true;}
void startLocal(){String e=runError(false,rotorTarget);if(e.length()){notice=e;return;}enter(CUP);}
#ifndef VZK_HOST_TEST
pcnt_unit_handle_t rotorCounter=nullptr;
bool rotorCounterReady=false;
void setupRotorCounter(){
 pcnt_unit_config_t unit{};
 unit.high_limit=30000;unit.low_limit=-1;unit.flags.accum_count=true;
 if(pcnt_new_unit(&unit,&rotorCounter)!=ESP_OK)return;
 pcnt_channel_handle_t channel=nullptr;
 pcnt_chan_config_t config{};
 config.edge_gpio_num=ROTOR_S;config.level_gpio_num=-1;
 config.flags.virt_level_io_level=1;
 rotorCounterReady=pcnt_new_channel(rotorCounter,&config,&channel)==ESP_OK
   &&pcnt_channel_set_edge_action(channel,PCNT_CHANNEL_EDGE_ACTION_INCREASE,PCNT_CHANNEL_EDGE_ACTION_HOLD)==ESP_OK
   &&pcnt_unit_add_watch_point(rotorCounter,unit.high_limit)==ESP_OK
   &&pcnt_unit_add_watch_point(rotorCounter,unit.low_limit)==ESP_OK
   &&pcnt_unit_enable(rotorCounter)==ESP_OK&&pcnt_unit_start(rotorCounter)==ESP_OK;
}
#endif
bool startStepCount(){
#ifndef VZK_HOST_TEST
 return rotorCounterReady&&gpio_input_enable((gpio_num_t)ROTOR_S)==ESP_OK&&pcnt_unit_clear_count(rotorCounter)==ESP_OK;
#else
 return false;
#endif
}
uint64_t rotationPulse(unsigned elapsed,uint32_t hz){
#ifndef VZK_HOST_TEST
 if(series[seriesDone].stepCounted){
   int count;
   if(pcnt_unit_get_count(rotorCounter,&count)==ESP_OK&&count>=0&&(count>0||elapsed<200))return count;
   // Avoid mixing counted and estimated coordinates within a trace.
   series[seriesDone].stepCounted=false;
   rotation=RevolutionDiagnostics::Accumulator(STEPS_PER_REV,max(1UL,(unsigned long)hz/5));
 }
#endif
 return uint64_t(elapsed)*hz/1000;
}
void startPoint(){pointStats.clear();secondStats.clear();blockStats.clear();low=high=NAN;secondSlot=0;missingBlock=false;deltaGrams=NAN;usedSeq=sampleSeq;
 if(seriesActive){
   series[seriesDone].stepCounted=startStepCount();
   const uint32_t hz=lroundf(rotorActual*STEPS_PER_REV/60.0f);
   rotation=RevolutionDiagnostics::Accumulator(STEPS_PER_REV,max(1UL,(unsigned long)hz/5));
 }
 enter(MEASURE);}
// Equal-duration, non-overlapping 1 s windows. No auto-tare during rotation.
void flushSecond(){
 if(secondStats.n<5)missingBlock=true;
 if(!secondStats.n){secondStats.clear();return;}
 double d=secondStats.mean-zeroRaw;blockStats.push(d);deltaGrams=d/scaleFactor;
 BlockSample b={(float)d,(uint16_t)secondStats.n,(uint8_t)pointIndex,(uint8_t)secondSlot};
 if(refRun){if(refBlockCount<MAX_POINTS*15)refBlocks[refBlockCount++]=b;}
 else {if(measureBlockCount<15)measureBlocks[measureBlockCount++]=b;double v=d/(measureMeta.k*rotorTarget);if(isfinite(v)){low=isfinite(low)?min(low,(float)v):(float)v;high=isfinite(high)?max(high,(float)v):(float)v;}}
 secondStats.clear();
}
void flushTare(){
 if(tareBlock.n<5)tareMissing=true;
 if(seriesActive&&tareSlot<ZERO_WINDOWS){
   auto& item=series[seriesDone];
   const unsigned phase=afterStop?1:0;
   item.zero[phase][zeroRetry][tareSlot]={tareBlock.n?tareBlock.mean:NAN,tareBlock.n};
   item.attempts[phase]=zeroRetry+1;
 }
 if(tareBlock.n)tareBlocks.push(tareBlock.mean);
 tareBlock.clear();
}
void recordInterruptedSeries(const String& reason){
 auto& item=series[seriesDone];
 if(state==ZERO){
   flushTare();
   const double mean=tareStats.n?tareStats.mean:NAN;
   if(afterStop){item.after=mean;item.afterN=tareStats.n;}
   else{item.before=mean;item.beforeN=tareStats.n;}
 }else if(state==MEASURE&&pointStats.n){
   const auto d=rotation.summary();
   item.raw=pointStats.mean;item.rawN=pointStats.n;item.span=d.span;item.turnMean=d.mean;item.turns=d.turns;
 }
 item.estimate=NAN;item.reason=reason;++seriesDone;
}

void finishSeries(const String& reason){
 unsigned valid=0;
 for(unsigned i=0;i<seriesDone;++i)if(isfinite(series[i].estimate))++valid;
 measureMeta.accepted=valid>0;measureMeta.finished=true;
 measureReason="Экспериментальная серия: "+String(valid)+"/"+String(seriesSize);
 if(valid<seriesSize)measureReason+=" · неполная";
 if(reason.length())measureReason+=" · "+reason;
 seriesActive=false;afterStop=false;
}
void nextSeriesCycle(){
 ++seriesDone;zeroRetry=0;afterStop=false;
 if(seriesDone==seriesSize){
   finishSeries("");
   bool complete=true;
   for(unsigned i=0;i<seriesSize;++i)if(!isfinite(series[i].estimate))complete=false;
   if(complete){
     auto& saved=savedSeries[nextSavedSeries];
     saved.meta=measureMeta;saved.requested=seriesSize;
     for(unsigned i=0;i<seriesSize;++i)saved.points[i]=std::move(series[i]);
     nextSavedSeries=(nextSavedSeries+1)%SERIES_HISTORY;
   }
   notice=measureReason;returnTop();return;
 }
 measureRawCount=measureBlockCount=0;result=deltaGrams=NAN;
 beginZero();
}
void completePoint(){
  flushSecond();
  if(refRun&&!pointStats.n){fail("Нет отсчётов HX711 в точке калибровки");return;}
  if(seriesActive){
    auto& item=series[seriesDone];
    const auto diagnostic=rotation.summary();
    item.raw=pointStats.n?pointStats.mean:NAN;item.rawN=pointStats.n;
    item.span=diagnostic.span;item.turnMean=diagnostic.mean;item.turns=diagnostic.turns;
    if(!missingBlock&&blockStats.n==pointDuration()/1000&&pointStats.n>=20){
      const double delta=item.raw-item.before;
      if(goodSignal(delta,hypot(blockStats.sd(),zeroNoise))){
        const double estimated=measurementEstimate(delta,measureMeta.k,rotorTarget);
        if(isfinite(estimated)&&estimated>=0)item.estimate=estimated;
      }
    }
    if(!isfinite(item.estimate))item.reason="Неполный, слабый или знакопеременный отклик";
    rotorStop();afterStop=true;zeroRetry=0;beginZero();return;
  }
  if(!refRun&&!pointStats.n){measureMeta.finished=true;measureReason=notice="Нет отсчётов HX711 за 10 с; расчёт невозможен";returnTop();return;}
  // Every fresh valid ADC reading has equal weight in a measurement. Windows are for display and diagnostics.
  double d=pointStats.mean-zeroRaw,noise=hypot(blockStats.sd(),zeroNoise);deltaGrams=d/scaleFactor;
  if(refRun){refPoints[pointIndex]={speeds[pointIndex],d,noise,pointStats.n};refRawNoise[pointIndex]=pointStats.sd();refSeconds[pointIndex]=blockStats.n;refIncomplete[pointIndex]=missingBlock;refCount=pointIndex+1;
    if(pointIndex+1<pointCount){++pointIndex;startRamp(speeds[pointIndex],RAMP);return;}
    rotorStop();rawComplete=!rawTruncated;double k=0,worst=0;
    unsigned warnings=0;bool usable=empiricalFit(refPoints,pointCount,refVisc,k,worst,warnings);for(unsigned j=0;j<pointCount;++j)if(refIncomplete[j]||refSeconds[j]!=pointDuration()/1000||refPoints[j].n<20)warnings|=8;if(isfinite(k)&&k!=0){refMeta.k=k;refMeta.residual=worst;}
    if(!usable){refMeta.finished=true;refReason=notice=fluidValid?"Точки собраны, но нет однополярного ненулевого отклика. Действует прежняя калибровка.":"Точки собраны, но нет однополярного ненулевого отклика. Калибровка не активирована; выгрузите CSV.";returnTop();return;}
    double n=0;for(unsigned i=0;i<pointCount;++i)n=fmax(n,refPoints[i].noise);
    FluidCal c={};c.magic=CAL_MAGIC;c.k=k;c.noise=n;c.lo=speeds[0];c.hi=speeds[pointCount-1];c.ref=refVisc;c.temp=refTemp;c.residual=worst;c.height=workHeight;c.reverse=reverseRotor;c.pointsCount=pointCount;c.settle=settleMs/1000;c.duration=measureMs/1000;for(unsigned i=0;i<pointCount;++i)c.points[i]=refPoints[i];
    if(prefs.putBytes("fluid32",&c,sizeof(c))!=sizeof(c)){fail("Ошибка записи калибровки");return;}
    fluid=c;fluidValid=true;fluidWarnings=warnings;refMeta.accepted=refMeta.finished=true;refReason=notice=warnings?String("Калибровка сохранена (экспериментальная):")+qualityText(warnings):String("Калибровка сохранена");
  }else{
    // Preserve signed estimates; negative means opposite reaction, not physical negative viscosity.
    result=measurementEstimate(d,measureMeta.k,rotorTarget);
    if(!isfinite(result)){measureMeta.finished=true;measureReason=notice="Промер записан в CSV: нет конечного коэффициента расчёта";returnTop();return;}
    uint8_t quality=0;if(!goodSignal(d,noise))quality|=1;if(missingBlock||blockStats.n!=pointDuration()/1000||pointStats.n<20)quality|=2;if(result<0)quality|=4;if(fluidWarnings)quality|=8;
    if(!isfinite(low))low=result;if(!isfinite(high))high=result;
    measureMeta.accepted=measureMeta.finished=true;measureReason="Промер сохранён: среднее всех отсчётов за 10 с.";
    if(quality&1)measureReason+=" Слабый/шумный сигнал.";if(quality&2)measureReason+=" Неполные секундные окна.";if(quality&4)measureReason+=" Обратный знак: не физическая вязкость.";if(quality&8)measureReason+=" Экспериментальная калибровка.";
    history[count]={count+1,min(low,result),result,max(high,result),rotorTarget,measurementTemp,measureMeta,(uint8_t)measureBlockCount,{},quality};
    // Preserve actual second index in CSV even when a window is empty.
    for(unsigned i=0;i<15;++i)history[count].seconds[i]=NAN;
    for(unsigned i=0;i<measureBlockCount;++i)history[count].seconds[measureBlocks[i].second]=measureBlocks[i].delta;
    ++count;notice=measureReason;
  }
  returnTop();
}
void cycle(){
  if(bleStopRequested.exchange(false)){if(state==OTA_RUNNING)otaCancel=true;else abortRun();return;}
  if(state==OTA_CONFIRM){if(millis()-stateAt>60000){notice="Подтверждение OTA истекло";enter(IDLE);}return;}if(state==OTA_RUNNING)return;
  uint32_t elapsed=millis()-stateAt;bool expired,rotorFault;long remaining;portENTER_CRITICAL(&mux);expired=clockZ.expired;remaining=clockZ.remaining;rotorFault=rotorWatchdogFault;if(rotorActual>0&&!rotorFault)rotorLease=ticksFor(500);portEXIT_CRITICAL(&mux);
  if(rotorFault){fail("Контроллер: задержка ротора");return;}
  if(owner==FINITE_JOG){
    if(finiteJogGeneration!=bleActiveGeneration.load()){stopLift();notice="Ход по шагам остановлен: Bluetooth отключён";return;}
    if(expired){stopLift();notice="Ход по шагам остановлен: таймер";return;}
    if(remaining<=0){stopLift();notice="Ход по шагам завершён";return;}
  }
  if(owner!=NONE&&expired){bool automatic=owner==AUTO_MOVE;stopLift();if(automatic){forgetZReferences();fail("Задержка подъёмника");return;}notice="Движение остановлено: удержание потеряно";}
  if(owner!=NONE&&!moving())stopLift();advanceLift();
  if(state==LOWER&&!moving()){if(pos()!=workHeight){forgetZReferences();fail("Низ не достигнут");return;}beginZero();return;}
  if(state==RETURN_HOME&&!moving()){if(pos()!=0){forgetZReferences();fail("Верх не достигнут");return;}lastReturnMs=millis()-returnStarted;enter(IDLE);return;}
  if(state==ZERO||state==RAMP||state==SETTLE||state==MEASURE){if(!scaleSafe()){fail("HX711: сигнал/перегрузка");return;}}
  if(state==ZERO){if(elapsed<TARE_WAIT_MS){usedSeq=sampleSeq;return;}if(elapsed>=TARE_WAIT_MS+TARE_SAMPLE_MS){flushTare();
   if(seriesActive){
     auto& item=series[seriesDone];
     const bool complete=!tareMissing&&tareBlocks.n==TARE_SAMPLE_MS/1000;
     const double value=tareStats.n?tareStats.mean:NAN;
     if(afterStop){item.after=value;item.afterN=tareStats.n;item.afterComplete=complete;}
     else{item.before=value;item.beforeN=tareStats.n;item.beforeComplete=complete;}
     if(!complete&&zeroRetry++==0){beginZero();return;}
     if(afterStop||!complete){
       if(!complete){item.estimate=NAN;item.reason=afterStop?"Неполный ноль после остановки":"Неполный ноль перед запуском";}
       nextSeriesCycle();return;
     }
   }
   if(!tareStats.n){fail("Нет отсчётов нуля HX711");return;}zeroRaw=tareStats.mean;zeroNoise=tareBlocks.sd();auto& m=refRun?refMeta:measureMeta;m.zero=zeroRaw;m.zeroSD=zeroNoise;if(refRun)refZeroRaw=zeroRaw;startRamp(refRun?speeds[0]:rotorTarget,RAMP);return;}unsigned slot=(elapsed-TARE_WAIT_MS)/1000;if(slot!=tareSlot){flushTare();tareSlot=slot;}if(sample(tareStats))tareBlock.push(raw);return;}
  if(state==RAMP||state==ROTOR_TEST){float f=min(1.0f,elapsed/(float)rampMs);float rpm=max(1.0f,rampFrom+(rampTo-rampFrom)*f);if(f>=1||millis()-lastRotorUpdate>=30){lastRotorUpdate=millis();if(!rotor(rpm)){fail("Ротор не запущен");return;}}if(f>=1){enter(state==ROTOR_TEST?TEST_HOLD:SETTLE);}return;}
  if(state==TEST_HOLD){if(elapsed>=5000){rotorStop();notice="Тест ротора завершён";enter(IDLE);}return;}
  if(state==SETTLE){if(elapsed>=settleMs)startPoint();return;}
  if(state==MEASURE){if(elapsed>=pointDuration()){completePoint();return;}
    unsigned slot=elapsed/1000;if(slot!=secondSlot){if(slot!=secondSlot+1)missingBlock=true;flushSecond();secondSlot=slot;}
    if(sample(pointStats)){
      if(seriesActive){
        const uint32_t hz=lroundf(rotorActual*STEPS_PER_REV/60.0f);
        rotation.sample(rotationPulse(elapsed,hz),raw);
      }
      secondStats.push(raw);RawSample r={(int32_t)raw,(uint16_t)elapsed,(uint8_t)pointIndex,0};if(refRun){if(rawCount<rawCapacity)refSamples[rawCount++]=r;else rawTruncated=true;}else{if(measureRawCount<15*90)measureSamples[measureRawCount++]=r;}}return;}

}
bool weightCapture=false;
void weightCycle(){if((state!=CAL_EMPTY&&state!=CAL_LOAD)||!weightCapture)return;if(millis()-stateAt>10000||!scaleFresh()){weightCapture=false;fail("Весы: таймаут");return;}sample(tareStats);if(tareStats.n<20)return;weightCapture=false;long avg=lround(tareStats.mean);if(state==CAL_EMPTY){emptyRaw=avg;enter(CAL_LOAD);return;}float f=(avg-emptyRaw)/100.0f;if(!isfinite(f)||fabsf(f)<1||!storageOK){fail("Весы: ошибка коэффициента");return;}ScaleCal c={(int32_t)emptyRaw,f};if(prefs.putBytes("scale",&c,sizeof(c))!=sizeof(c)){fail("Ошибка записи весов");return;}scaleOffset=c.offset;scaleFactor=c.factor;telemetryStats.clear();displayMass=NAN;enter(MENU);}
void buttons(){
 for(auto& k:keys){bool v=!digitalRead(k.pin);k.pressed=false;if(v!=k.previous){k.previous=v;k.changed=millis();}if(v!=k.stable&&millis()-k.changed>=30){k.stable=v;k.pressed=v;}}
 bool back=keys[0].pressed,up=keys[1].pressed,down=keys[2].pressed,ok=keys[3].pressed;
 if(state==OTA_CONFIRM){if(back){enter(IDLE);notice="OTA отменено";}else if(ok){otaGo=true;otaCancel=false;otaPct=0;enter(OTA_RUNNING);}return;}if(state==OTA_RUNNING){if(back)otaCancel=true;return;}
 if(back){if(moving()||rotorActual>0){abortRun();return;}switch(state){case WIFI_CHECK:case WIFI_BANNER:case FAULT:enter(IDLE);break;case IDLE:startLocal();break;case MENU:enter(IDLE);break;case INFO:case CAL_EMPTY:case CAL_LOAD:weightCapture=false;enter(MENU);break;case CAL_HOME:case CAL_HEIGHT:case REF_HOME:stopLift();settingLower=false;homed=false;enter(MENU);break;default:abortRun();break;}return;}
 switch(state){case IDLE:if(up&&!moving())rotorTarget=constrain(rotorTarget+5,1.0f,ROTOR_MAX);if(down&&!moving())rotorTarget=constrain(rotorTarget-5,1.0f,ROTOR_MAX);if(ok&&!moving())enter(MENU);break;
 case MENU:if(up)menuIndex=(menuIndex+4)%5;if(down)menuIndex=(menuIndex+1)%5;if(ok){if(menuIndex==0){weightCapture=false;enter(CAL_EMPTY);}else if(menuIndex==1){settingLower=true;homed=false;enter(CAL_HOME);}else if(menuIndex==2){homed=false;enter(REF_HOME);}else if(menuIndex==3)enter(INFO);else enter(WIFI_BANNER);}break;
 case CAL_EMPTY:case CAL_LOAD:if(ok&&!weightCapture){weightCapture=true;tareStats.clear();usedSeq=sampleSeq;stateAt=millis();}break;
 case CAL_HOME:case CAL_HEIGHT:case REF_HOME:{int d=keys[1].stable==keys[2].stable?0:keys[1].stable?-1:1;if(owner==KEY_JOG){if(!d||d!=liftDir)stopLift();else renewLift(LOCAL_LEASE_MS);}if(ok){State was=state;stopLift();if(was==CAL_HEIGHT){if(!setDown())notice="Неверная высота";}else if(setUp(was==REF_HOME)&&was==CAL_HOME)enter(CAL_HEIGHT);}else if(d&&!moving())jog(d,KEY_JOG);break;}
 case CUP:if(ok){enter(IDLE);beginRun(false);}break;default:break;}
}
bool draw(){
 if(millis()-lastDraw<400)return false;lastDraw=millis();oled.clearBuffer();oled.setFont(u8g2_font_6x12_t_cyrillic);
 auto line=[&](int y,const String& s){oled.setClipWindow(0,0,110,64);oled.drawUTF8(0,y,s.c_str());oled.setMaxClipWindow();};
 if(state!=WIFI_BANNER)line(10,"ВЗК.03 3.3.0");
 switch(state){
 case OTA_CONFIRM:line(26,"OTA обновление");line(40,"OK - начать");line(54,"X - отмена");break;case OTA_RUNNING:line(26,"OTA: "+String(otaPct)+"%");line(40,"Не выключать");line(54,"X - отмена");break;case WIFI_CHECK:line(26,"Проверка Wi-Fi");break;
 case WIFI_BANNER:if(!localWebEnabled){line(12,"Bluetooth");line(27,apName);line(42,"PIN: "+String(pairPin));line(59,"X:выход");}else if(qrReady){oled.drawBox(0,0,64,64);oled.setDrawColor(0);for(int y=0;y<WifiQR::N;++y)for(int x=0;x<WifiQR::N;++x)if(wifiMatrix[y][x])oled.drawBox(3+2*x,3+2*y,2,2);oled.setDrawColor(1);oled.drawUTF8(67,10,"Wi-Fi");oled.drawUTF8(67,22,apPass.substring(0,6).c_str());oled.drawUTF8(67,34,apPass.substring(6).c_str());oled.drawUTF8(67,46,("BT:"+String(pairPin)).c_str());oled.drawUTF8(67,60,"X:выход");}else{line(24,apName);line(37,apPass);line(50,"192.168.4.1");}break;
 case IDLE:case RAMP:case SETTLE:case MEASURE:line(24,"RPM: "+String(rotorActual>0?rotorActual:rotorTarget,0));line(38,"Вес: "+String(displayMass,2)+" г");line(52,"мПа·с: "+(isfinite(result)?String(result,1):String("---")));if(state==MEASURE||state==SETTLE)line(63,refRun?String(pointIndex+1)+"/"+String(pointCount):String((millis()-stateAt)/1000)+" с");break;
 case MENU:{const char* items[]={"Весы","Высота","Подтв. верх","Версия","QR Wi-Fi"};int first=menuIndex==4?1:0;for(int i=0;i<4;i++){int j=i+first;line(23+13*i,String(menuIndex==j?">":" ")+items[j]);}break;}
 case INFO:line(30,VERSION);break;
 case ROTOR_TEST:case TEST_HOLD:line(28,"Тест ротора");line(44,String(testRPM,1)+" об/мин");break;
 case CAL_EMPTY:line(28,"Уберите груз");line(44,weightCapture?"Измерение...":"Подтвердите");break;
 case CAL_LOAD:line(28,"Груз 100 г");line(44,weightCapture?"Измерение...":"Подтвердите");break;
 case CAL_HEIGHT:line(28,"Задайте высоту");line(44,String(pos())+" шаг");break;
 case CUP:line(28,"Поставьте стакан");line(44,"Подтвердите");break;

 case LOWER:line(30,"Опускание");break;case ZERO:line(30,"Относит. ноль");break;
 case CAL_HOME:case REF_HOME:line(28,"Выставьте верх");line(44,"OK - принять");break;case RETURN_HOME:line(30,"Подъём домой");break;
 case FAULT:line(24,"Ошибка");line(38,errorText.substring(0,18));line(50,errorText.substring(min((unsigned int)18,(unsigned int)errorText.length())));break;
 }
 oled.drawVLine(111,0,64);
 // Draw symbols as geometry, independent of Cyrillic font coverage.
 bool main=state==IDLE, run=state==RAMP||state==SETTLE||state==MEASURE||state==TEST_HOLD||state==ROTOR_TEST;
 if(main)oled.drawTriangle(116,2,116,12,124,7);else if(run){oled.drawBox(116,2,2,10);oled.drawBox(122,2,2,10);}else{oled.drawLine(116,3,124,11);oled.drawLine(124,3,116,11);}
 oled.drawLine(116,24,120,19);oled.drawLine(120,19,124,24);oled.drawLine(120,19,120,29);
 oled.drawLine(116,39,120,44);oled.drawLine(120,44,124,39);oled.drawLine(120,34,120,44);
 if(main){oled.drawCircle(120,55,4);oled.drawCircle(120,55,1);oled.drawHLine(113,55,14);oled.drawVLine(120,48,14);}else{oled.drawLine(115,55,119,60);oled.drawLine(119,60,126,50);}
 return true;
}
// Only networkTask accesses RPC context. BLE callbacks never run motor code.
struct ApiParam {String key,value;};
ApiParam rpcParams[20];unsigned rpcParamCount=0;bool rpcActive=false;RpcCapture rpcCapture;
String apiArg(const char* key){if(!rpcActive)return server.arg(key);for(unsigned i=0;i<rpcParamCount;++i)if(rpcParams[i].key==key)return rpcParams[i].value;return "";}
bool apiHasArg(const char* key){if(!rpcActive)return server.hasArg(key);for(unsigned i=0;i<rpcParamCount;++i)if(rpcParams[i].key==key)return true;return false;}
void apiHeader(const char* k,const char* v){if(!rpcActive)server.sendHeader(k,v);}
void apiLength(size_t n){if(!rpcActive)server.setContentLength(n);}
void apiSend(int code,const char* type,const String& v){if(!rpcActive)server.send(code,type,v);else{rpcCapture.status=code;rpcCapture.append(v);}}
void apiContent(const String& v){if(!rpcActive)server.sendContent(v);else rpcCapture.append(v);}
bool apiConnected(){return rpcActive||server.client().connected();}
String numeric(double v){return isfinite(v)?String(v,6):String("null");}
String quoted(const String& v){String s="\"";for(unsigned i=0;i<v.length();i++){char c=v[i];if(c=='"'||c=='\\')s+='\\';if((unsigned char)c>=32)s+=c;}s+='"';return s;}
String jsonBool(bool b){return b?"true":"false";}
void live(){String s;{
 Guard g;s.reserve(2480);s="{\"firmwareVersion\":"+quoted(VERSION)+",\"seriesMax\":"+String(MAX_SERIES)+",\"otaBle\":"+jsonBool(otaBleSupported())+",\"hardwareVariant\":"+quoted(OTA_HARDWARE)+",\"otaVerified\":false,\"otaLegacy\":"+jsonBool(otaLegacySupported())+",\"finiteJogTicket\":"+String(finiteJogTicket.next)+",\"finiteSetupJog\":true,\"setupTop\":"+(homed?String("0"):String("null"))+",\"setupBottom\":"+(setupLowerKnown?String(setupLowerAt):String("null"))+",\"state\":"+quoted(names[state])+",\"notice\":"+quoted(notice)+",\"error\":"+quoted(state==FAULT?errorText:String(""))+
 ",\"rotor\":"+numeric(rotorActual)+",\"lift\":"+numeric(moving()?moveRate*60.0/STEPS_PER_REV:0)+",\"mass\":"+numeric(scaleFresh()?displayMass:NAN)+",\"delta_g\":"+numeric(deltaGrams)+",\"viscosity\":"+numeric(result)+",\"raw\":"+String(raw)+",\"scaleFresh\":"+jsonBool(scaleFresh())+
 ",\"homed\":"+jsonBool(homed)+",\"heightValid\":"+jsonBool(heightValid)+",\"bounds\":"+jsonBool(boundsReady())+",\"settingLower\":"+jsonBool(settingLower)+",\"position\":"+String(pos())+",\"height\":"+String(workHeight)+",\"moving\":"+jsonBool(moving())+
 ",\"fluidValid\":"+jsonBool(fluidValid)+",\"qualityWarnings\":"+String(fluidWarnings)+",\"reverse\":"+jsonBool(reverseRotor)+",\"refVisc\":"+numeric(refVisc)+",\"refTemp\":"+numeric(refTemp)+",\"target\":"+numeric(rotorTarget)+",\"testRPM\":"+numeric(testRPM)+",\"setupRPM\":"+numeric(setupRPM)+",\"workRPM\":"+numeric(workRPM)+",\"measurementTemp\":"+numeric(measurementTemp)+",\"count\":"+String(count)+",\"point\":"+String(pointIndex+1)+",\"refRun\":"+jsonBool(refRun)+",\"pointCount\":"+String(pointCount)+",\"refCount\":"+String(refCount)+",\"rawCount\":"+String((unsigned)rawCount)+",\"rawComplete\":"+jsonBool(rawComplete)+",\"sampleN\":"+String(pointStats.n)+",\"settle\":"+String(settleMs/1000)+",\"duration\":"+String(measureMs/1000)+",\"measurementDuration\":"+String(SAMPLE_MEASUREMENT_MS/1000)+",\"calLo\":"+numeric(fluidValid?fluid.lo:NAN)+",\"calHi\":"+numeric(fluidValid?fluid.hi:NAN)+",\"calResidual\":"+numeric(fluidValid?fluid.residual:NAN)+",\"calRef\":"+numeric(fluidValid?fluid.ref:NAN)+",\"calTemp\":"+numeric(fluidValid?fluid.temp:NAN)+",\"scaleFactor\":"+String((double)scaleFactor,10)+",\"scaleOffset\":"+String(scaleOffset)+",\"elapsed\":"+String(millis()-stateAt)+",\"speeds\":[";
 for(unsigned i=0;i<pointCount;i++){if(i)s+=',';s+=numeric(speeds[i]);}s+="],\"points\":[";
 for(unsigned i=0;i<refCount;i++){if(i)s+=',';auto&p=refPoints[i];s+="["+numeric(p.rpm)+","+numeric(p.delta)+","+numeric(p.noise)+","+String(p.n)+","+numeric(refMeta.id?refRawNoise[i]:NAN)+","+String(refMeta.id?refSeconds[i]:0)+"]";}s+="],\"refRunId\":"+String(refMeta.id)+",\"measureRunId\":"+String(measureMeta.id)+",\"refFinished\":"+jsonBool(refMeta.finished)+",\"measureFinished\":"+jsonBool(measureMeta.finished)+",\"measureAccepted\":"+jsonBool(measureMeta.accepted)+",\"measureSeconds\":"+String(measureBlockCount)+",\"measureReason\":"+quoted(measureReason)+",\"refReason\":"+quoted(refReason)+",\"refAccepted\":"+jsonBool(refMeta.accepted)+",\"peakLiftRPM\":"+numeric(peakLiftRate*60.0/STEPS_PER_REV)+",\"returnMs\":"+String(lastReturnMs)+",\"uptimeMs\":"+String(millis())+",\"otaPct\":"+String(otaPct)+"}";
 }
#ifndef VZK_HOST_TEST
 if(!s.startsWith("{\"firmwareVersion\":")||!s.endsWith("}")){
  apiSend(503,"text/plain","Телеметрия: неполный ответ контроллера");return;
 }
 s.remove(s.length()-1);s+=",\"heap\":"+String(ESP.getFreeHeap())+",\"minHeap\":"+String(ESP.getMinFreeHeap())+",\"resetReason\":"+String((int)esp_reset_reason())+",\"wifiConnected\":"+jsonBool(WiFi.status()==WL_CONNECTED)+",\"wifiRSSI\":"+String(WiFi.status()==WL_CONNECTED?WiFi.RSSI():0)+",\"lanIP\":"+quoted(WiFi.localIP().toString())+"}";
#endif
 if(!s.startsWith("{\"firmwareVersion\":")||!s.endsWith("}")){
  apiSend(503,"text/plain","Телеметрия: неполный ответ контроллера");return;
 }
 apiSend(200,"application/json",s);}
void liveTick(){String s;{Guard g;s="["+quoted(names[state])+","+quoted(notice)+","+quoted(state==FAULT?errorText:String(""))+","+numeric(rotorActual)+","+numeric(moving()?moveRate*60.0/STEPS_PER_REV:0)+","+numeric(scaleFresh()?displayMass:NAN)+","+numeric(deltaGrams)+","+numeric(result)+","+String(raw)+","+String(pos())+","+String(millis()-stateAt)+","+String(millis())+","+String(sampleSeq>0&&scaleFresh()?1:0)+","+String(moving()?1:0)+","+String(count)+","+String(refCount)+","+String(pointIndex+1)+","+String(pointStats.n)+","+String(measureBlockCount)+","+String(otaPct)+","+String(fluidValid?1:0)+","+String(boundsReady()?1:0)+","+String(refMeta.id)+","+String(measureMeta.id)+","+String(lastReturnMs)+","+numeric(peakLiftRate*60.0/STEPS_PER_REV);
#ifndef VZK_HOST_TEST
 if(apiArg("ota")=="1")s+=WiFi.status()==WL_CONNECTED?",1":",0";
#endif
 s+="]";}apiSend(200,"application/json",s);}
void hist(){unsigned n;{Guard g;n=count;}apiLength(CONTENT_LENGTH_UNKNOWN);apiSend(200,"application/json","[");for(unsigned i=0;i<n;++i){Result r;{Guard g;r=history[i];}String s=i?",[":"[";s+=String(r.id)+","+numeric(r.low)+","+numeric(r.mean)+","+numeric(r.high)+","+numeric(r.rpm)+","+numeric(r.temp)+","+String((unsigned)r.quality)+",[";for(unsigned j=0;j<10;++j){if(j)s+=',';s+=numeric(r.seconds[j]);}s+="],"+String(r.meta.k,12)+"]";apiContent(s);if(!apiConnected())return;}apiContent("]");apiContent("");}
String metaJson(const RunMeta& m){if(!m.id)return "null";return String("{\"id\":")+String(m.id)+",\"height\":"+String(m.height)+",\"factor\":"+String((double)m.factor,10)+",\"offset\":"+String(m.offset)+",\"zero\":"+numeric(m.zero)+",\"zeroSD\":"+numeric(m.zeroSD)+",\"ref\":"+numeric(m.ref)+",\"temp\":"+numeric(m.temp)+",\"refTemp\":"+numeric(m.refTemp)+",\"rpm\":"+numeric(m.rpm)+",\"k\":"+(isfinite(m.k)?String(m.k,12):String("null"))+",\"residual\":"+numeric(m.residual)+",\"lo\":"+numeric(m.lo)+",\"hi\":"+numeric(m.hi)+",\"settle\":"+String(m.settle)+",\"duration\":"+String(m.duration)+",\"reverse\":"+jsonBool(m.reverse)+",\"accepted\":"+jsonBool(m.accepted)+",\"finished\":"+jsonBool(m.finished)+"}";}
String finiteK(double v){return isfinite(v)?String(v,12):String("null");}
String csvMeta(const RunMeta& m){return String(m.id)+","+String(m.height)+","+String((double)m.factor,10)+","+String(m.offset)+","+numeric(m.zero)+","+numeric(m.zeroSD)+","+numeric(m.ref)+","+numeric(m.refTemp)+","+finiteK(m.k)+","+numeric(m.residual)+","+numeric(m.lo)+","+numeric(m.hi)+","+String(m.reverse?1:0)+","+String(m.settle)+","+String(m.duration);}
void csv(){unsigned n;bool idle;{Guard g;n=count;idle=(state==IDLE||state==FAULT||state==WIFI_BANNER)&&!moving()&&rotorActual==0;}if(!idle){apiSend(409,"text/plain","Выгрузка после завершения движения");return;}apiHeader("Content-Disposition","attachment; filename=vzk03.csv");apiLength(CONTENT_LENGTH_UNKNOWN);apiSend(200,"text/csv","number,min_mPa_s,mean_mPa_s,max_mPa_s,rpm,temp_C,run_id,height_steps,scale_adc_per_g,scale_offset_adc,tare_adc,tare_1s_sd_adc,ref_mPa_s,ref_temp_C,k,residual_fraction,cal_min_rpm,cal_max_rpm,reverse,settle_s,duration_s,seconds_count,delta_adc_1s,delta_adc_2s,delta_adc_3s,delta_adc_4s,delta_adc_5s,delta_adc_6s,delta_adc_7s,delta_adc_8s,delta_adc_9s,delta_adc_10s,delta_adc_11s,delta_adc_12s,delta_adc_13s,delta_adc_14s,delta_adc_15s,quality_flags\r\n");
 for(unsigned i=0;i<n;++i){Result r;{Guard g;r=history[i];}String row=String(r.id)+","+numeric(r.low)+","+numeric(r.mean)+","+numeric(r.high)+","+numeric(r.rpm)+","+numeric(r.temp)+","+csvMeta(r.meta)+","+String(r.secondsCount);for(unsigned j=0;j<15;++j){row+=",";if(isfinite(r.seconds[j]))row+=numeric(r.seconds[j]);}row+=","+String((unsigned)r.quality)+"\r\n";apiContent(row);if(!apiConnected())return;}apiContent("");}
String pointJson(const RefPoint& p){return "["+numeric(p.rpm)+","+numeric(p.delta)+","+numeric(p.noise)+","+String(p.n)+"]";}
void writeSeriesReport(const SeriesPoint* points,unsigned requested,unsigned recorded){
 apiContent(String("{\"requested\":")+String(requested)+",\"points\":[");
 for(unsigned i=0;i<recorded;++i){
   if(i)apiContent(",");
   const auto& p=points[i];
   apiContent(String("{\"before\":")+numeric(p.before)+",\"after\":"+numeric(p.after)
    +",\"shift\":"+numeric(p.after-p.before)+",\"raw\":"+numeric(p.raw)
    +",\"span\":"+numeric(p.span)+",\"turnMean\":"+numeric(p.turnMean)
    +",\"turns\":"+String(p.turns)+",\"stepCounted\":"+jsonBool(p.stepCounted)+",\"estimate\":"+numeric(p.estimate)
    +",\"beforeN\":"+String(p.beforeN)+",\"afterN\":"+String(p.afterN)+",\"rawN\":"+String(p.rawN)
    +",\"beforeComplete\":"+jsonBool(p.beforeComplete)+",\"afterComplete\":"+jsonBool(p.afterComplete)
    +",\"reason\":"+quoted(p.reason)+",\"windows\":[");
   for(unsigned phase=0;phase<2;++phase){
     if(phase)apiContent(",");
     apiContent("[");
     for(unsigned attempt=0;attempt<p.attempts[phase];++attempt){
       if(attempt)apiContent(",");
       apiContent("[");
       for(unsigned second=0;second<ZERO_WINDOWS;++second){
         if(second)apiContent(",");
         const auto& w=p.zero[phase][attempt][second];
         apiContent("["+numeric(w.mean)+","+String(w.count)+"]");
       }
       apiContent("]");
     }
     apiContent("]");
   }
   apiContent("]}");
 }
 apiContent("]}");
}
void reportMeta(){
 // A report is served only while the drives are idle. Keep the snapshot stable
 // across the bounded chunks. BLE commits an RPC page after this function returns.
 Guard g;
 if((state!=IDLE&&state!=FAULT)||moving()||rotorActual!=0){
   apiSend(409,"text/plain","Остановите движение и завершите цикл перед экспортом");return;
 }
 const SavedSeries* saved=nullptr;
 const String id=apiArg("series");
 const bool requestedAttempt=id=="attempt";
 if(apiHasArg("series")&&!requestedAttempt){
   if(savedSeries)for(unsigned i=0;i<SERIES_HISTORY;++i){
     const auto& entry=savedSeries[i];
     if(entry.meta.id&&String(entry.meta.id)==id)saved=&entry;
   }
   if(!saved){apiSend(404,"text/plain","Серия вытеснена или не найдена");return;}
 }else if(savedSeries){
   const auto& latest=savedSeries[(nextSavedSeries+SERIES_HISTORY-1)%SERIES_HISTORY];
   if(latest.meta.id)saved=&latest;
 }
 apiLength(CONTENT_LENGTH_UNKNOWN);
 apiSend(200,"application/json",String("{\"version\":")+quoted(VERSION)+",\"series\":");
 const bool working=requestedAttempt||(!saved&&seriesSize);
 if(working)writeSeriesReport(series,seriesSize,seriesDone);
 else writeSeriesReport(saved?saved->points:nullptr,saved?saved->requested:0,saved?saved->requested:0);
 apiContent(",\"seriesMeasure\":"+metaJson(working?measureMeta:saved?saved->meta:RunMeta{}));
 apiContent(",\"seriesHistory\":[");
 if(savedSeries)for(unsigned i=0;i<SERIES_HISTORY;++i){
   const auto& entry=savedSeries[(nextSavedSeries+SERIES_HISTORY-1-i)%SERIES_HISTORY];
   if(!entry.meta.id)break;
   if(i)apiContent(",");
   apiContent(String(entry.meta.id));
 }
 apiContent("]");
 apiContent(",\"runId\":"+String(runId)+",\"count\":"+String(count)+",\"height\":"+String(workHeight)+",\"homed\":"+jsonBool(homed)+",\"heightValid\":"+jsonBool(heightValid)+",\"bounds\":"+jsonBool(boundsReady())+",\"factor\":"+String((double)scaleFactor,10)+",\"offset\":"+String(scaleOffset)+",\"stepsPerRev\":"+String(STEPS_PER_REV)+",\"leadMM\":"+numeric(SCREW_LEAD_MM)+",\"ref\":"+metaJson(refMeta)+",\"measure\":"+metaJson(measureMeta)+",\"refReason\":"+quoted(refReason)+",\"measureReason\":"+quoted(measureReason)+",\"fluidValid\":"+jsonBool(fluidValid)+",\"activeK\":"+finiteK(fluidValid?fluid.k:NAN)+",\"activeRef\":"+numeric(fluidValid?fluid.ref:NAN)+",\"activeTemp\":"+numeric(fluidValid?fluid.temp:NAN)+",\"activeLegacy\":"+jsonBool(fluidValid&&fluid.magic==LEGACY_CAL_MAGIC)+",\"refPoints\":[");
 if(refMeta.id)for(unsigned i=0;i<refCount;++i){
   if(i)apiContent(",");
   const auto& p=refPoints[i];
   apiContent("["+numeric(p.rpm)+","+numeric(p.delta)+","+numeric(p.noise)+","+String(p.n)+","+numeric(refRawNoise[i])+","+String(refSeconds[i])+"]");
 }
 apiContent("],\"activePoints\":[");
 if(fluidValid)for(unsigned i=0;i<fluid.pointsCount;++i){if(i)apiContent(",");apiContent(pointJson(fluid.points[i]));}
 apiContent("],\"measurementCalPoints\":[");
 if(measureMeta.id)for(unsigned i=0;i<measureCal.pointsCount;++i){if(i)apiContent(",");apiContent(pointJson(measureCal.points[i]));}
 apiContent("]}");apiContent("");
}
// Latest reference / measurement trace only. Each chunk copies under a short guard;
// a newly started run aborts this export instead of mixing generations.
void traceCsv(){bool idle;{Guard g;idle=(state==IDLE||state==FAULT)&&!moving()&&rotorActual==0;}if(!idle){apiSend(409,"text/plain","Выгрузка после завершения движения");return;}bool reference=apiArg("type")=="reference";uint32_t id=0;size_t n=0;unsigned bn=0;RunMeta meta;float rpms[MAX_POINTS]={};{Guard g;meta=reference?refMeta:measureMeta;id=meta.id;if(meta.finished){n=reference?rawCount:measureRawCount;bn=reference?refBlockCount:measureBlockCount;for(unsigned i=0;i<MAX_POINTS;i++)rpms[i]=reference?speeds[i]:meta.rpm;}}
 if(!id||!meta.finished){apiSend(409,"text/plain","Нет завершённых данных");return;}
 apiHeader("Content-Disposition",reference?"attachment; filename=vzk03_reference_trace.csv":"attachment; filename=vzk03_measurement_trace.csv");apiLength(CONTENT_LENGTH_UNKNOWN);apiSend(200,"text/csv","kind,point,rpm,ms,raw_adc,delta_adc,n\r\n");
 for(size_t i=0;i<n;){RawSample buf[32];unsigned take=0;{Guard g;if((reference?refMeta.id:measureMeta.id)!=id)return;take=min((size_t)32,n-i);for(unsigned j=0;j<take;++j)buf[j]=reference?refSamples[i+j]:measureSamples[i+j];}String chunk;chunk.reserve(1800);for(unsigned j=0;j<take;++j){auto&r=buf[j];chunk+="raw,"+String(r.point+1)+","+numeric(rpms[r.point])+","+String(r.ms)+","+String(r.value)+","+numeric(r.value-meta.zero)+",1\r\n";}apiContent(chunk);i+=take;if(!apiConnected())return;}
 for(unsigned i=0;i<bn;++i){BlockSample b;{Guard g;if((reference?refMeta.id:measureMeta.id)!=id)return;b=reference?refBlocks[i]:measureBlocks[i];}String row="mean,"+String(b.point+1)+","+numeric(rpms[b.point])+","+String((unsigned)b.second*1000)+",,"+numeric(b.delta)+","+String(b.n)+"\r\n";apiContent(row);if(!apiConnected())return;}apiContent("");}
void refCsv(){bool ok;{Guard g;ok=!refRun&&rawCount>0&&(state==IDLE||state==FAULT)&&!moving()&&rotorActual==0;}if(!ok){apiSend(409,"text/plain","Нет завершённых или остановленных данных");return;}
 // Only the web task can replace the reference sample buffer. No physical reference start.
 apiHeader("Content-Disposition","attachment; filename=vzk03_reference_raw.csv");apiLength(CONTENT_LENGTH_UNKNOWN);apiSend(200,"text/csv", "point,rpm,ms,raw_adc,delta_adc\r\n");String chunk;chunk.reserve(1800);for(size_t i=0;i<rawCount;++i){const auto&r=refSamples[i];chunk+=String(r.point+1)+","+numeric(speeds[r.point])+","+String(r.ms)+","+String(r.value)+","+numeric(r.value-refZeroRaw)+"\r\n";if(chunk.length()>1500){apiContent(chunk);chunk="";if(!apiConnected())return;}}if(chunk.length())apiContent(chunk);apiContent("");}
// All numerical input is validated; invalid or blank values are not silently converted to zero.
bool parseNum(const String& s,double& v){if(!s.length())return false;char* end;v=strtod(s.c_str(),&end);return end!=s.c_str()&&*end=='\0'&&isfinite(v);}
bool argNum(const char* key,double& v,double lo,double hi){return apiHasArg(key)&&parseNum(apiArg(key),v)&&v>=lo&&v<=hi;}
bool tokenArg(uint32_t& t){double v;if(!argNum("token",v,1,4294967295.0)||floor(v)!=v)return false;t=(uint32_t)v;return true;}
bool parseSpeeds(String s,float* out,unsigned& n){n=0;int start=0;while(start<(int)s.length()){if(n>=MAX_POINTS)return false;int end=s.indexOf(',',start);if(end<0)end=s.length();double x;if(!parseNum(s.substring(start,end),x)||x<1||x>ROTOR_MAX||(n&&x<=out[n-1]))return false;out[n++]=x;start=end+1;}return n>0&&s.length()&&s[s.length()-1]!=',';}
String refStart(){float p[MAX_POINTS];unsigned n;double v,t,st,dur;if(!parseSpeeds(apiArg("speeds"),p,n)||!argNum("value",v,0.01,10000000)||!argNum("temp",t,0,100)||!argNum("settle",st,2,15)||!argNum("duration",dur,4,15)||floor(st)!=st||floor(dur)!=dur)return "Проверьте RPM (по возрастанию), эталон, температуру и длительность";
 String e=runError(true,rotorTarget);if(e.length())return e;
 size_t cap=min(n*(size_t)dur*90,(size_t)4800); // 10/80 SPS HX711, capacity above expected count.
 RawSample* buf=(RawSample*)malloc(cap*sizeof(RawSample));if(!buf){cap=min(cap,(size_t)1000);buf=(RawSample*)malloc(cap*sizeof(RawSample));}if(!buf)return "Мало памяти даже для диагностического буфера";
 free(refSamples);refSamples=buf;rawCapacity=cap;rawCount=0;rawComplete=false;rawTruncated=false;refCount=0;pointCount=n;for(unsigned i=0;i<n;++i)speeds[i]=p[i];refVisc=v;refTemp=t;settleMs=(uint32_t)st*1000;measureMs=(uint32_t)dur*1000;
 return beginRun(true)?String(""):notice;}
#ifndef VZK_HOST_TEST
#include "ota_ble.h"
#endif
String executeCommand(){String a=apiArg("action");double v;uint32_t token;
#ifndef VZK_HOST_TEST
 if(a.startsWith("bleOta"))return OtaBle::command(a);
#endif
 if(state==OTA_RUNNING){if(a=="stop")otaCancel=true;return "OTA выполняется";}
 if(a=="stop"){weightCapture=false;abortRun();return "";}
 if(state==OTA_CONFIRM)return "Ожидается подтверждение OTA";
#ifndef VZK_HOST_TEST
 if(otaBootMotionLocked.load())return "OTA: самопроверка; движение заблокировано";
#endif
 if(a=="ota"){if(!otaLegacySupported())return "OTA отключено";if(state!=IDLE||moving()||rotorActual>0||!boundsReady()||pos()!=0)return "Поднимите головку в Set Up и остановите прибор";
#ifndef VZK_HOST_TEST
 if(WiFi.status()!=WL_CONNECTED)return "Подключите прибор к Wi-Fi с интернетом";
#endif
 enter(OTA_CONFIRM);notice="Подтвердите обновление физической кнопкой OK на приборе";return "";}
 if(a=="finiteJog"){
  if(!rpcActive||!tokenArg(token)||!finiteJogTicket.matches(token,rpcBleGeneration,bleActiveGeneration.load()))
    return "Ход по шагам: обновите состояние прибора";
  if((state!=IDLE&&state!=WIFI_BANNER)||owner!=NONE||moving()||rotorActual>0)return "Прибор занят";
  const bool setup=!boundsReady();
  const String direction=apiArg("value");
  const int dir=direction=="up"?-1:direction=="down"?1:0;
  double steps,rpm;
  if(!dir||!argNum("steps",steps,1,MAX_TRAVEL)||floor(steps)!=steps||
     !argNum("rpm",rpm,1,FINITE_JOG_MAX_RPM))return "Проверьте направление, число шагов и скорость 1–120 об/мин";
  if(setup&&(steps>SETUP_JOG_MAX_STEPS||rpm>SETUP_JOG_MAX_RPM))return "Настройка: до 1000 шагов и 37,5 об/мин";
  const auto p=pos();
  if(!(setup?setupJogFits(dir,(long)steps,(float)rpm,p,zReferences(),MAX_TRAVEL):
             finiteJogFits(dir,(long)steps,(float)rpm,p,workHeight)))return "Команда выходит за заданную границу";
  finiteJogGeneration=rpcBleGeneration;
  if(!liftMove(dir,(long)steps,(float)rpm,FINITE_JOG))return "Ход по шагам недоступен";
  finiteJogTicket.invalidate();
  if(state==WIFI_BANNER)enter(IDLE);
  notice="Ход по шагам начат";
  return "";
 }
 if(a=="jogStop"){if(tokenArg(token)&&owner==WEB_JOG&&jogToken==token)stopLift();return "";}
 if(a=="jogKeep"){if(!tokenArg(token)||owner!=WEB_JOG||jogToken!=token||!moving())return "Движение завершено";renewLift(JOG_LEASE_MS);return "";}
 if(a=="jogStart"){if(!tokenArg(token)||(apiArg("value")!="up"&&apiArg("value")!="down"))return "Неверная команда";if(owner!=NONE||moving())return "Уже движется";return jog(apiArg("value")=="up"?-1:1,WEB_JOG,token)?String(""):String("Граница хода или прибор занят");}
 if(a=="setUp")return setUp()?String(""):String("Верх не сохранён: проверьте границы и остановите прибор");
 if(a=="setDown")return setDown()?String(""):String("Низ не сохранён: проверьте границы и остановите прибор");
 if(a=="dismiss"&&idleForSetup()&&!moving()){enter(IDLE);errorText="";notice="Готов";return "";}
 if(state!=IDLE||moving()||rotorActual>0)return "Прибор занят: остановите текущий цикл";
 if(a=="liftSpeed"&&argNum("value",v,1,LIFT_SETUP_MAX)){setupRPM=v;return "";}
 if(a=="workSpeed"&&argNum("value",v,1,LIFT_MAX)){workRPM=v;return "";}
 if(a=="rotorSpeed"&&argNum("value",v,1,ROTOR_MAX)){rotorTarget=v;return "";}
 if(a=="rotorTest"&&liftTimer&&argNum("value",v,1,ROTOR_MAX)){testRPM=v;notice="Тест: 5 секунд на заданной скорости";startRamp(testRPM,ROTOR_TEST);return "";}
 if(a=="direction"&&(apiArg("value")=="0"||apiArg("value")=="1")){bool r=apiArg("value")=="1";if(r!=reverseRotor){if(!storageOK||prefs.putBool("rotReverse",r)!=1)return "Ошибка памяти";reverseRotor=r;invalidateFluid();notice="Направление изменено; нужна калибровка";}return "";}
 if(a=="refStart")return refStart();
 if(a=="start"){double t,runs=0;
   if(apiHasArg("runs")&&(!argNum("runs",runs,1,MAX_SERIES)||floor(runs)!=runs))return "Укажите от 1 до 10 промеров";
   if(!argNum("value",v,1,ROTOR_MAX)||!argNum("temp",t,0,100))return "Проверьте RPM и температуру";String e=runError(false,v);if(e.length())return e;rotorTarget=v;measurementTemp=t;return beginRun(false,(unsigned)runs)?String(""):notice;}
 if(a=="goUp"||a=="goDown"){if(!boundsReady())return "Задайте Set Up и Set Down";int d=a=="goUp"?-1:1;long steps=d<0?pos():workHeight-pos();if(steps==0)return "";return liftMove(d,steps,workRPM,AUTO_MOVE)?String(""):String("Не удалось запустить подъёмник");}
 return "Некорректная команда или значение";
}
void command(){String e;{Guard g;e=executeCommand();}apiSend(e.length()?409:200,"text/plain; charset=utf-8",e.length()?e:String("OK"));}
void wifiCommand(){
#ifndef VZK_HOST_TEST
 if(otaBootMotionLocked.load()){apiSend(409,"text/plain; charset=utf-8","OTA: идёт самопроверка");return;}
#endif
 String s=apiArg("ssid"),p=apiArg("pass");String e;{Guard g;if(state!=IDLE&&state!=WIFI_BANNER)e="Остановите цикл";else if(moving()||s.isEmpty()||s.length()>32||p.length()>63||!storageOK)e="Проверьте настройки";else{prefs.putString("ssid",s);prefs.putString("pass",p);}}if(e.length()){apiSend(409,"text/plain; charset=utf-8",e);return;}apiSend(200,"text/plain; charset=utf-8","Подключение");
 Serial.println("Wi-Fi: explicit station connection requested");
 const auto result=WiFi.begin(s.c_str(),p.c_str());
 Serial.printf("Wi-Fi: station begin returned %d\n",static_cast<int>(result));
}
bool httpAllowed(bool mutation=false){
#ifndef VZK_HOST_TEST
 if(!server.authenticate("vzk",apPass.c_str())){server.requestAuthentication(BASIC_AUTH,"VZK03","Use device key from OLED");return false;}
 if(mutation&&server.header("X-VZK-Command")!="1"){server.send(403,"text/plain","Missing local command header");return false;}
#endif
 return true;
}
void serialCommands(){while(Serial.available()){char c=Serial.read();if(c=='\r'||c=='\n'){if(serialLine=="CAL?"){Serial.printf("scaleFactor=%.10f\nscaleOffset=%ld\n",(double)scaleFactor,(long)scaleOffset);}else if(serialLine=="STOP"){if(state==OTA_RUNNING)otaCancel=true;else abortRun();}serialLine="";}else if(serialLine.length()<32)serialLine+=c;}}
#if !defined(VZK_HOST_TEST) || defined(VZK_TEST_TRANSPORT)
#include "ota_cloud.h"
#if VZK_ENABLE_BLE
#include "ble_bridge.h"
#endif
#endif
void networkTask(void*){
#if !defined(VZK_HOST_TEST) && VZK_ENABLE_BLE
 startBle();
#elif !defined(VZK_HOST_TEST)
 otaBootTransportReady.store(localWebEnabled);
#endif
 for(;;){if(localWebEnabled)server.handleClient();
#ifndef VZK_HOST_TEST
#if VZK_ENABLE_BLE
 bleServiceLoop();
 if(otaBootMotionLocked.load()&&BleBridge::started&&millis()-BleBridge::advertisingSince>=BleBridge::STARTUP_WINDOW_MS)
  otaBootTransportReady.store(true);
#endif
 OtaBle::service();
 otaServiceLoop();
#endif
 vTaskDelay(1);}}
#ifndef VZK_HOST_TEST
void beginOtaBootCheck(){
 otaBootStarted=millis();
 const auto* running=esp_ota_get_running_partition();
 esp_ota_img_states_t imageState;
 otaBootPending=running&&esp_ota_get_state_partition(running,&imageState)==ESP_OK&&imageState==ESP_OTA_IMG_PENDING_VERIFY;
 otaBootMotionLocked.store(otaBootPending);
 if(otaBootPending)Serial.println("OTA: pending first boot; motion locked");
}
#endif
void setup(){
 Serial.begin(115200);digitalWrite(ROTOR_E,HIGH);digitalWrite(LIFT_E,HIGH);pinMode(ROTOR_E,OUTPUT);pinMode(LIFT_E,OUTPUT);for(int p:{ROTOR_S,ROTOR_D,LIFT_S,LIFT_D}){digitalWrite(p,LOW);pinMode(p,OUTPUT);}pinMode(ENDSTOP,INPUT);for(auto&k:keys)pinMode(k.pin,INPUT_PULLUP);
#ifndef VZK_HOST_TEST
 beginOtaBootCheck();
 setupRotorCounter();
#endif
 stateMutex=xSemaphoreCreateMutex();if(!stateMutex){Serial.println("Mutex failed");return;}
#ifndef VZK_HOST_TEST
 finiteJogTicket.next=esp_random();
 if(!finiteJogTicket.next)finiteJogTicket.next=1;
#endif
#if ESP_ARDUINO_VERSION_MAJOR >= 3
 liftTimer=timerBegin(1000000);if(liftTimer){timerAttachInterrupt(liftTimer,&liftTick);timerAlarm(liftTimer,1000000/TICK_HZ,true,0);}
#else
 liftTimer=timerBegin(0,80,true);if(liftTimer){timerAttachInterrupt(liftTimer,&liftTick,true);timerAlarmWrite(liftTimer,1000000/TICK_HZ,true);timerAlarmEnable(liftTimer);}
#endif
 storageOK=prefs.begin("vzk03v3",false);if(storageOK){ScaleCal c={};if(prefs.getBytesLength("scale")==sizeof(c)&&prefs.getBytes("scale",&c,sizeof(c))==sizeof(c)&&isfinite(c.factor)&&fabsf(c.factor)>=1&&c.offset>-8388600&&c.offset<8388600){scaleOffset=c.offset;scaleFactor=c.factor;}
 workHeight=prefs.getLong("heightTMC",0);heightValid=workHeight>0&&workHeight<=MAX_TRAVEL;reverseRotor=prefs.getBool("rotReverse",false);
 if(heightValid&&prefs.getBytesLength("fluid32")==sizeof(fluid)&&prefs.getBytes("fluid32",&fluid,sizeof(fluid))==sizeof(fluid)&&(fluid.magic==CAL_MAGIC||fluid.magic==PREVIOUS_CAL_MAGIC||fluid.magic==LEGACY_CAL_MAGIC)&&isfinite(fluid.k)&&fluid.k!=0&&isfinite(fluid.noise)&&fluid.noise>=0&&isfinite(fluid.ref)&&fluid.ref>0&&isfinite(fluid.temp)&&isfinite(fluid.residual)&&fluid.residual>=0&&fluid.lo>=1&&fluid.hi<=ROTOR_MAX&&fluid.hi>=fluid.lo&&fluid.height==workHeight&&fluid.reverse==(uint8_t)reverseRotor&&fluid.pointsCount>=1&&fluid.pointsCount<=MAX_POINTS&&fluid.settle>=2&&fluid.settle<=15&&fluid.duration>=4&&fluid.duration<=15){double k,worst;if(empiricalFit(fluid.points,fluid.pointsCount,fluid.ref,k,worst,fluidWarnings)&&fabs(k-fluid.k)<=1e-6*fabs(k)&&fluid.lo==fluid.points[0].rpm&&fluid.hi==fluid.points[fluid.pointsCount-1].rpm){fluidValid=true;refVisc=fluid.ref;refTemp=fluid.temp;pointCount=refCount=fluid.pointsCount;settleMs=fluid.settle*1000UL;measureMs=fluid.duration*1000UL;for(unsigned i=0;i<pointCount;++i){refPoints[i]=fluid.points[i];speeds[i]=fluid.points[i].rpm;if(fluid.points[i].n<fluid.duration*5U)fluidWarnings|=8;}}}}
 scale.begin(HX_DT,HX_SCK);Wire.begin(OLED_SDA,OLED_SCL);Wire.setClock(400000);oled.begin();oled.enableUTF8Print();
 apName="VZK03-"+String((uint32_t)ESP.getEfuseMac()&0xffff,HEX);
 Serial.printf("VZK03 %s; CAL? / STOP\n",VERSION);
#if !defined(VZK_HOST_TEST) && VZK_ENABLE_BLE
 prepareBleBeforeWifi();
 // Keep fallback Wi-Fi off if the controller started but BLE setup failed.
 localWebEnabled=!BleBridge::stackReady&&!btStarted();
#endif
#ifndef VZK_HOST_TEST
 if(storageOK){apPass=prefs.getString("apPass","");if(apPass.length()!=12){char secret[13];snprintf(secret,sizeof(secret),"%08lx%04lx",(unsigned long)esp_random(),(unsigned long)(esp_random()&0xffff));apPass=secret;if(prefs.putString("apPass",apPass)!=12){fail("Ошибка сохранения ключа Wi-Fi");return;}}}
#endif
 pairPin=100000+(uint32_t)(strtoul(apPass.substring(0,6).c_str(),nullptr,16)%900000);
 if(localWebEnabled){
  Serial.println("Wi-Fi fallback: AP+STA mode");
  WiFi.mode(WIFI_AP_STA);
#ifndef VZK_HOST_TEST
  WiFi.setSleep(false);WiFi.setAutoReconnect(true);
#endif
  Serial.println("Wi-Fi fallback: softAP");
  WiFi.softAP(apName.c_str(),apPass.c_str());
  String payload=String("WIFI:T:WPA;S:")+apName+";P:"+apPass+";;";
  qrReady=WifiQR::encode(payload.c_str(),payload.length(),wifiMatrix);
  String ssid=storageOK?prefs.getString("ssid",""):String("");
  if(ssid.length())WiFi.begin(ssid.c_str(),prefs.getString("pass","").c_str());
  Serial.println("Wi-Fi fallback: HTTP server");
  const char* hdrs[]={"X-VZK-Command"};
#ifndef VZK_HOST_TEST
 server.collectHeaders(hdrs,1);
#endif
 server.on("/",HTTP_GET,[]{if(httpAllowed()){server.sendHeader("Cache-Control","no-store");server.send_P(200,"text/html; charset=utf-8",PAGE);}});
 server.on("/api/live",HTTP_GET,[]{if(httpAllowed())live();});server.on("/api/tick",HTTP_GET,[]{if(httpAllowed())liveTick();});server.on("/api/history",HTTP_GET,[]{if(httpAllowed())hist();});server.on("/export.csv",HTTP_GET,[]{if(httpAllowed())csv();});server.on("/reference.csv",HTTP_GET,[]{if(httpAllowed())refCsv();});server.on("/api/report",HTTP_GET,[]{if(httpAllowed())reportMeta();});server.on("/trace.csv",HTTP_GET,[]{if(httpAllowed())traceCsv();});server.on("/api/control",HTTP_POST,[]{if(httpAllowed(true))command();});server.on("/wifi",HTTP_POST,[]{if(httpAllowed(true))wifiCommand();});server.onNotFound([]{server.send(404,"text/plain","Open http://192.168.4.1/ manually");});server.begin();
 }else{
  Serial.println("BLE-only boot: Wi-Fi and HTTP deferred");
 }
 notice="Готов. Установите границы Z";enter(WIFI_BANNER);if(!storageOK||!liftTimer){fail("Память или таймер недоступны");}
 const bool taskStarted=xTaskCreatePinnedToCore(networkTask,"vzk_web",10240,nullptr,1,nullptr,0)==pdPASS;
 if(!taskStarted)fail("Ошибка запуска Web");
#ifndef VZK_HOST_TEST
 otaBootSetupReady=taskStarted&&storageOK&&liftTimer;
#endif
}
#ifndef VZK_HOST_TEST
void otaFirstBootCheck(){
 if(!otaBootPending)return;
 bool scaleReady=false;
 if(otaBootSetupReady){Guard g;readScale();scaleReady=scaleFresh()&&rawOK();}
 const auto decision=otaFirstBootDecision(millis()-otaBootStarted,otaBootSetupReady,otaBootTransportReady.load(),scaleReady);
 if(decision==OtaFirstBoot::Wait)return;
 otaBootPending=false;
 if(decision==OtaFirstBoot::Confirm){
  if(esp_ota_mark_app_valid_cancel_rollback()==ESP_OK){
   otaBootMotionLocked.store(false);
   Serial.println("OTA: first boot confirmed");
   return;
  }
 }
 const esp_err_t error=esp_ota_mark_app_invalid_rollback_and_reboot();
 Serial.printf("OTA: rollback failed (%s); motion locked\n",esp_err_to_name(error));
}
#endif
void loop(){
#ifndef VZK_HOST_TEST
 if(otaBootMotionLocked.load()){otaFirstBootCheck();delay(1);return;}
#endif
 if(!stateMutex){delay(100);return;}bool dirty;{Guard g;readScale();buttons();cycle();weightCycle();serialCommands();dirty=draw();}if(dirty)oled.sendBuffer();delay(1);}
