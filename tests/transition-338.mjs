// Run with node tests/transition-338.mjs.
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
const html=await readFile(new URL('../docs/transition-338.html',import.meta.url),'utf8');
const script=html.match(/<script>([\s\S]*?)<\/script>/)[1];
const start=script.indexOf('const FROM='),end=script.indexOf('const encoder=',start);
const {parseLink,parseLegacyManifest,bridgeGate,requestBridge}=new Function(
 script.slice(start,end)+'return {parseLink,parseLegacyManifest,bridgeGate,requestBridge};'
)();
const sha='a'.repeat(64);
const expected=parseLink('#device=VZK03-fa12&sha256='+sha);
const release=parseLegacyManifest('3.3.8\n1880000\n'+sha+'\n');
const state={state:'idle',moving:false,rotor:0,bounds:true,position:0,wifiRSSI:-59,lanIP:'192.168.1.40'};
const actual={device:'VZK03-fa12',version:'3.3.5-TMC2209-FINITE-JOG',connected:true,readAt:1000,state};
assert.deepEqual(expected,{device:'VZK03-fa12',sha});
assert.equal(parseLink('#device=VZK03-fa12&device=VZK03-1234&sha256='+sha),null);
assert.equal(parseLink('#device=VZK03-fa12'),null);
assert.equal(parseLegacyManifest('3.3.7\n1880000\n'+sha+'\n'),null);
assert.equal(parseLegacyManifest('3.3.8\n2031617\n'+sha+'\n'),null);
assert.equal(parseLegacyManifest('3.3.8\n1880000\n'+sha+'\nother-board\n'),null);
assert.equal(bridgeGate(expected,release,actual,1001),'');
let sends=0;
const check=(m,d,time=1001)=>requestBridge(expected,async()=>m,async()=>d,()=>time,async()=>{++sends;});
const blocked=[
 [release,{...actual,device:'VZK03-1234'}],
 [release,{...actual,version:'3.3.4-TMC2209-BLE-ONLY-BOOT'}],
 [release,{...actual,connected:false}],
 [release,{...actual,state:{...state,moving:true}}],
 [release,{...actual,state:{...state,state:'measure'}}],
 [release,{...actual,state:{...state,bounds:false}}],
 [release,{...actual,state:{...state,position:1}}],
 [release,{...actual,state:{...state,wifiRSSI:0,lanIP:'0.0.0.0'}}],
 [null,actual],
 [{...release,sha:'b'.repeat(64)},actual],
 [release,actual,14000]
];
for(const [manifest,device,time] of blocked)assert.notEqual(await check(manifest,device,time),'');
assert.equal(sends,0);
await assert.rejects(requestBridge(expected,async()=>release,async()=>{throw Error('GATT unavailable');},()=>1001,async()=>{++sends;}));
assert.equal(sends,0);
assert.equal(await check(release,actual),'');
assert.equal(sends,1);
assert.equal((script.match(/rpc\(session,'POST'/g)||[]).length,1);
assert.match(script,/attempted=true;\s*await rpc\(session,'POST','\/api\/control','action=ota'\)/);
assert.match(script,/rpc\(session,'GET','\/api\/report'\)/);
assert.match(script,/vzk03-3\.3\.8\.bin',\{method:'HEAD'/);
console.log('3.3.8 transition checks passed');
