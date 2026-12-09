import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const site=readFileSync(new URL('../docs/index.html',import.meta.url),'utf8');
const code=site.slice(site.indexOf('const otaHex='),site.indexOf('async function startOta(){'));
const image=Uint8Array.from({length:65536},(_,i)=>i%251);
const release={version:'3.3.10',bytes:image.length,sha:createHash('sha256').update(image).digest('hex')};
const device={otaBle:true};
const files={
 'manifest.txt':new TextEncoder().encode('manifest'),
 'manifest.sig':new Uint8Array(64),
 'vzk03-3.3.10.bin':image
};
function harness(failAt){
 const sent=[],blocks=[];
 let statusCalls=0,disconnected=false;
 const fake={
  nativeFetch:async url=>({ok:true,arrayBuffer:async()=>files[url.split('/').at(-1)].slice().buffer}),
  deviceFetch:async(path,{body}={})=>{
   if(path==='/api/live')return {ok:true,json:async()=>device};
   const action=body.get('action');
   sent.push(action);
   if(action==='bleOtaStatus'&&statusCalls++===0)return {ok:false,text:async()=>'Ожидание OK на приборе'};
   if(action==='bleOtaChunk'){
    const position=Number(body.get('position'));
    if(position===failAt)return {ok:false,text:async()=>'Обрыв BLE'};
    blocks.push([position,Buffer.from(body.get('value'),'hex')]);
   }
   return {ok:true};
  },
  bleDevice:{gatt:{connected:true,disconnect(){disconnected=true;}}},
  otaReleaseBase:()=>'/test/',bleEpoch:1,checkSignal:()=>{},otaAvailability:()=>'',bleConnected:()=>true,
  text:()=>{},nap:async()=>{}
 };
 const run=new Function(...Object.keys(fake),code+'return transmitBleUpdate;')(...Object.values(fake));
 return {run,sent,blocks,disconnected:()=>disconnected};
}
test('BLE transmits all signed image bytes after physical confirmation',async()=>{
 const h=harness();
 await h.run(device,release);
 assert.deepEqual(h.sent.slice(0,4),['bleOtaStart','bleOtaStatus','bleOtaStatus','bleOtaChunk']);
 assert.equal(h.sent.at(-1),'bleOtaFinish');
 assert.deepEqual(h.blocks.map(([p])=>p),h.blocks.map((_,i)=>i*320));
 assert.deepEqual(Buffer.concat(h.blocks.map(([,b])=>b)),Buffer.from(image));
});
test('BLE cannot finish after a digest mismatch or a rejected packet',async()=>{
 const invalid=harness();
 await assert.rejects(invalid.run(device,{...release,sha:'00'.repeat(32)}),/SHA-256/);
 assert.deepEqual(invalid.sent,[]);
 const interrupted=harness(320);
 await assert.rejects(interrupted.run(device,release),/Обрыв BLE/);
 assert.equal(interrupted.sent.includes('bleOtaFinish'),false);
 assert.equal(interrupted.disconnected(),true);
});
