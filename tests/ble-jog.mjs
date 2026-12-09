// Run from the repository with Node.js: node tests/ble-jog.mjs
// Exercise the actual page logic with deterministic GATT latency and the firmware's 700 ms lease.

async function simulate(src,event,latency){
 let now=0,sequence=0,events=[],pending='',header='',response='',reading='',deadline=0;
 let connected=true;let motion=false,starts=0,stops=0,keeps=0,commands=[];
 const setTimeout=(fn,delay)=>{const id=++sequence;events.push({id,fn,at:now+delay});return id;};
 const clearTimeout=id=>{events=events.filter(e=>e.id!==id);};
 const nap=ms=>new Promise(resolve=>setTimeout(resolve,ms));
 const element=()=>({listeners:{},classList:{add(){},remove(){}},setPointerCapture(){},addEventListener(n,f){this.listeners[n]=f;}});
 const controls={up:element(),down:element(),cmdError:element(),jogDiagnostics:element(),finiteJog:element()};
 const $=id=>controls[id];
 const window=element(),document=element();
 const performance={now:()=>now};
 const nativeFetch=()=>{throw Error('Unexpected HTTP');},hosted=true;
 let held=null,lastJog=null,lastState={notice:'Готов',uptimeMs:100},serial=0,settingsPending=Promise.resolve(),traceBusy=false,reportBusy=false;
 const text=()=>{},renderOta=()=>{};let otaStateAt;let initial,lastCount,shownRef,shownMeasure;
 class URL{
  constructor(path){this.pathname=path;this.searchParams=new URLSearchParams();}
 }
 class URLSearchParams{
  constructor(input={}){this.map=new Map(input instanceof URLSearchParams?input.map:Object.entries(input));}
  set(k,v){this.map.set(k,v);}
  get(k){return this.map.get(k);}
  get size(){return this.map.size;}
  [Symbol.iterator](){return this.map[Symbol.iterator]();}
  toString(){return [...this].map(x=>x.join('=')).join('&');}
 }
 class AbortController{signal={aborted:false};abort(){this.signal.aborted=true;}}
 class TextEncoder{encode(s){return Uint8Array.from([...s].map(c=>c.charCodeAt(0)));}}
 class TextDecoder{decode(bytes){return String.fromCharCode(...bytes);}}
 class Response{constructor(data,{status}){this.data=data;this.status=status;this.ok=status===200;}async text(){return String.fromCharCode(...this.data);}}
 const write=async encoded=>{
  await nap(latency);if(!connected)throw Error('Disconnected');
  const s=String.fromCharCode(...encoded);
  if(s==='!'){pending='';reading='P';return;}
  if(s.startsWith('+')){pending+=s.slice(1);return;}
  if(s==='='){
   if(pending==='GET /api/tick'){
    pending='';response='[]';header='R200,2,2';reading=header;
    commands.push([now,'telemetry']);return;
   }
   const params=Object.fromEntries(pending.split('?')[1].split('&').map(x=>x.split('=')));
   pending='';
   const action=params.action;commands.push([now,action]);let ok=true;
   if(action==='jogStart'){starts++;motion=true;deadline=now+700;}
   if(action==='jogKeep'){ok=motion&&now<deadline;if(ok){keeps++;deadline=now+700;}}
   if(action==='jogStop'){stops++;motion=false;}
   response=ok?'OK':'expired';header='R'+(ok?'200':'409')+','+response.length+','+response.length;reading=header;return;
  }
  if(s==='?'){reading=header;return;}
  if(s.startsWith('?')){const [off,n]=s.slice(1).split(',').map(Number);reading=response.slice(off,off+n);}
 };
 const read=async()=>{await nap(latency);if(!connected)throw Error('Disconnected');const b=new TextEncoder().encode(reading);return {buffer:b.buffer,byteOffset:0,byteLength:b.length};};
 evalSource();
 function evalSource(){
  const ble=src.slice(src.indexOf("let bleDevice="),src.indexOf("function downloadText"));
  const req=src.slice(src.indexOf("async function request("),src.indexOf("function queueSetting"));
  const jog=src.slice(src.indexOf("function renderJog("),src.indexOf("function renderFiniteJog("));
  return eval(ble.replace(/const nap=.*?;\n/,'')+req+'\n'+jog+`
    bleDevice={gatt:{connected:true,disconnect(){if(this.connected){this.connected=false;connected=false;onBleDisconnect();}}}};
    bleRX={writeValueWithResponse:write};bleTX={readValue:read};
    if(event==='telemetry')deviceFetch('/api/tick');
    setTimeout(()=>controls.up.listeners.pointerdown({isPrimary:true,button:0,pointerType:'mouse',pointerId:7,preventDefault(){}}),0);
    if(event==='early')setTimeout(()=>window.listeners.blur(),180);
    else if(event==='partial')setTimeout(()=>window.listeners.pointerup({pointerId:7}),600);
    else setTimeout(()=>{
      if(event==='disconnect')bleDevice.gatt.disconnect();
      else if(event==='blur')window.listeners.blur();
      else if(event==='capture')controls.up.listeners.lostpointercapture({pointerId:7});
      else (window.listeners.pointerup||controls.up.listeners.pointerup)({pointerId:7});
    },2850);
    setTimeout(()=>observeJog(lastJog,{moving:false,notice:event==='disconnect'?'Готов':'Движение остановлено: удержание потеряно',uptimeMs:4000}),4100);
    if(event==='disconnect')setTimeout(()=>{bleDevice.gatt.connected=true;connected=true;bleRX={writeValueWithResponse:write};bleTX={readValue:read};},3800);
  `);
 }
 while(events.length){
  events.sort((a,b)=>a.at-b.at||a.id-b.id);const e=events.shift();if(e.at>5400)break;
  now=e.at;if(motion&&now>=deadline)motion=false;e.fn();
  for(let i=0;i<30;i++)await Promise.resolve();
 }
 return {starts,stops,keeps,commands,stopped: !motion||deadline<=5400,diagnostics:controls.jogDiagnostics.textContent};
}

const { readFile } = await import('node:fs/promises');
const assert = (await import('node:assert/strict')).default;
const html = await readFile(new URL('../docs/index.html', import.meta.url), 'utf8');
const script = html.match(/<script>([\s\S]*?)<\/script>/)[1];
for (const event of ['up', 'blur', 'capture']) {
 const result = await simulate(script, event, 80);
 assert.equal(result.starts, 1, event);
 assert.ok(result.keeps >= 4, event);
 assert.equal(result.stops, 1, event);
 assert.ok(result.stopped, event);
 assert.equal(result.commands.at(-1)[1], 'jogStop', event);
 assert.ok(result.diagnostics.includes('пуск 1/1/1, продления '+result.keeps+'/'+result.keeps+'/'+result.keeps), event);
 assert.ok(result.diagnostics.includes('Статус после хода: Движение остановлено: удержание потеряно'), event);
}
const disconnected = await simulate(script, 'disconnect', 80);
assert.equal(disconnected.starts, 1);
assert.ok(disconnected.keeps >= 4);
assert.equal(disconnected.stops, 0);
assert.ok(disconnected.stopped);
assert.ok(disconnected.commands.every(([at]) => at < 2850));
assert.ok(disconnected.diagnostics.includes('Bluetooth отключён'));
assert.ok(!disconnected.diagnostics.includes('Статус после хода'));
const early = await simulate(script, 'early', 80);
assert.equal(early.starts, 0);
assert.ok(early.diagnostics.includes('пуск 0/0/0, продления 0/0/0'));
const partial = await simulate(script, 'partial', 80);
assert.equal(partial.starts, 1);
assert.equal(partial.keeps, 0);
assert.equal(partial.stops, 1);
assert.deepEqual(partial.commands.map(([,action])=>action),['jogStart','jogStop']);
const telemetry = await simulate(script, 'telemetry', 80);
assert.equal(telemetry.starts, 1);
assert.ok(telemetry.keeps >= 3);
assert.ok(telemetry.commands.find(([,action])=>action==='jogStart')[0]>=900);
const slow = await simulate(script, 'up', 130);
assert.equal(slow.starts, 1);
assert.ok(slow.keeps >= 2);
assert.equal(slow.stops, 1);
const expired = await simulate(script, 'up', 145);
assert.equal(expired.starts, 1);
assert.equal(expired.keeps, 0);
assert.ok(expired.stopped);
assert.ok(expired.diagnostics.includes('пуск 1/1/1, продления 1/1/0'));
assert.ok(expired.diagnostics.includes('Ответ прибора: expired'));
console.log('BLE jog hold, release, blur, lost capture, disconnect, and lease expiry passed');

// The one-shot form requires fresh capability telemetry and a deliberate submission.
const finiteControls = Object.fromEntries(['finiteJog','finiteDirection','finiteCountChoice','finiteSteps','finiteRPM','finiteStart','finiteStatus','finiteCustom'].map(id => [
 id, {value:'',hidden:false,disabled:false,checkValidity(){return this.valid!==false;},addEventListener(){}}
]));
finiteControls.finiteDirection.value='up';
finiteControls.finiteCountChoice.value='100';
finiteControls.finiteRPM.value='120';
const ready={state:'idle',moving:false,rotor:0,bounds:true,position:100,height:250};
const finiteUI=script.slice(script.indexOf('function renderFiniteJog('),script.indexOf('function buildSpeeds('));
const fixture=new Function('$','request','ready','text',`
 const hosted=true,bleEpoch=2,held=null,traceBusy=false,reportBusy=false,stopPending=false;
 let finitePending=false,finiteNeedsSnapshot=false,finiteSnapshotEpoch=bleEpoch;
 const bleConnected=()=>true;
 let lastState=ready;
 ${finiteUI}
 return {setState(state){lastState=state;renderFiniteJog(state);},refresh(){finiteNeedsSnapshot=false;renderFiniteJog(lastState);}};
`);
const finiteRequests=[];
let finishRequest;
const app=fixture(id=>finiteControls[id],(...args)=>{finiteRequests.push(args);return new Promise(done=>{finishRequest=done;});},ready,()=>{});
const submit=()=>finiteControls.finiteJog.onsubmit({preventDefault(){}});
app.setState(ready);
assert.ok(finiteControls.finiteJog.hidden);
await submit();
assert.equal(finiteRequests.length,0);
app.setState({...ready,finiteJogTicket:56,position:99});
assert.ok(finiteControls.finiteStart.disabled);
app.setState({...ready,finiteJogTicket:56,bounds:false});
assert.ok(finiteControls.finiteStart.disabled);
app.setState({...ready,finiteJogTicket:56,moving:true});
assert.ok(finiteControls.finiteStart.disabled);
app.setState({...ready,finiteJogTicket:56});
const first=submit();
await submit();
assert.deepEqual(finiteRequests,[['finiteJog','up',{steps:'100',rpm:'120',token:56}]]);
finishRequest(true);
await first;
await submit();
assert.equal(finiteRequests.length,1);
app.setState({...ready,finiteJogTicket:57});
app.refresh();
assert.equal(finiteRequests.length,1);
assert.ok(!finiteControls.finiteStart.disabled);
console.log('Finite jog form capability, boundaries, and single submission passed');

const setup={...ready,bounds:false,finiteJogTicket:65,finiteSetupJog:true,setupTop:null,setupBottom:null};
finiteControls.finiteRPM.value='37.5';
app.setState(setup);
assert.ok(!finiteControls.finiteStart.disabled);
const oneSetup=submit();
assert.deepEqual(finiteRequests.at(-1),['finiteJog','up',{steps:'100',rpm:'37.5',token:65}]);
finishRequest(true);
await oneSetup;
app.refresh();
app.setState({...setup,setupTop:0,position:50});
assert.ok(finiteControls.finiteStart.disabled);
finiteControls.finiteDirection.value='down';
app.setState({...setup,setupBottom:120,position:50});
assert.ok(finiteControls.finiteStart.disabled);
app.setState({...setup,setupBottom:150,position:50});
assert.ok(!finiteControls.finiteStart.disabled);
finiteControls.finiteRPM.value='38';
app.setState(setup);
assert.ok(finiteControls.finiteStart.disabled);
finiteControls.finiteRPM.value='20';
finiteControls.finiteCountChoice.value='custom';
finiteControls.finiteSteps.value='1001';
app.setState(setup);
assert.ok(finiteControls.finiteStart.disabled);
app.setState({...setup,finiteSetupJog:false});
assert.ok(finiteControls.finiteStart.disabled);
console.log('Finite setup jog caps, partial boundaries, and older firmware gating passed');

const otaLogic = script.slice(script.indexOf('function otaVersion('),script.indexOf('function currentOtaStatus('));
const {otaVersion,parseOtaManifest,otaAvailability}=new Function(otaLogic+'return {otaVersion,parseOtaManifest,otaAvailability};')();
const target='vzk03-esp32-tmc2209-4m';
const manifestText='3.3.10\n2000000\n'+'a'.repeat(64)+'\n'+target+'\n';
const manifest=parseOtaManifest(manifestText);
const device={firmwareVersion:'3.3.9-TMC2209-FINITE-JOG',hardwareVariant:target,otaVerified:true,
 state:'idle',moving:false,rotor:0,bounds:true,position:0,wifiConnected:true};
const fresh={connected:true,fresh:true,busy:false};
assert.ok(otaVersion('3.3.10')>otaVersion('3.3.9'));
assert.equal(otaVersion('3.3.10-beta'),null);
assert.equal(otaVersion('3.3.1000'),null);
assert.equal(otaAvailability(device,manifest,fresh),'');
assert.ok(otaAvailability({...device,firmwareVersion:'3.3.10-TMC2209'},manifest,fresh));
assert.ok(otaAvailability({...device,hardwareVariant:'other-board'},manifest,fresh));
assert.ok(otaAvailability(device,null,fresh));
assert.equal(parseOtaManifest(manifestText.replace(target,'')),null);
assert.equal(parseOtaManifest(manifestText.replace('2000000','9999999')),null);
assert.ok(otaAvailability(device,manifest,{...fresh,connected:false}));
assert.ok(otaAvailability(device,manifest,{...fresh,fresh:false}));
assert.ok(otaAvailability(device,manifest,{...fresh,busy:true}));
assert.ok(otaAvailability({...device,moving:true},manifest,fresh));
assert.ok(otaAvailability({...device,rotor:1},manifest,fresh));
assert.ok(otaAvailability({...device,position:1},manifest,fresh));
assert.ok(otaAvailability({...device,wifiConnected:false},manifest,fresh));
assert.ok(otaAvailability({...device,otaVerified:false},manifest,fresh));

const source=script.slice(script.indexOf('async function startOta('),script.indexOf("$('otaTop').onclick"));
const runClick=new Function('initialReason','reasonAfterRefresh','confirmed','simulateDisconnect',`
 let otaBusy=false,checks=0,sends=0,otaManifest={version:'3.3.10'};
 const currentOtaStatus=()=>++checks===1?initialReason:checks===2?reasonAfterRefresh:simulateDisconnect?'Disconnected':'';
 const renderOta=()=>{},refreshOtaManifest=async()=>{},text=()=>{};
 const confirm=()=>confirmed;
 const request=async action=>{if(action==='ota')++sends;return true;};
 ${source}
 return startOta().then(()=>sends);
`);
assert.equal(await runClick('No manifest','',true,false),0);
assert.equal(await runClick('','Manifest unavailable',true,false),0);
assert.equal(await runClick('','',true,true),0);
assert.equal(await runClick('','',false,false),0);
assert.equal(await runClick('','',true,false),1);
console.log('OTA version, hardware, manifest, telemetry and command gating passed');
