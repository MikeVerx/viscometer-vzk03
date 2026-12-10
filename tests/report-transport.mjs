import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';

const html=readFileSync(new URL('../docs/index.html',import.meta.url),'utf8');
const source=html.slice(html.indexOf('async function blePage('),html.indexOf('function deviceFetch('));
const encoder=new TextEncoder(),decoder=new TextDecoder();
const report={version:'3.3.10',series:{requested:10,points:Array.from({length:10},(_,i)=>({
 estimate:100+i,windows:[[[[100,10]]]],diagnostics:'x'.repeat(510)
}))}};

function connect(payload,fault,checksums=true){
 const bytes=encoder.encode(typeof payload==='string'?payload:JSON.stringify(payload));
 let frame='',head='',page,reply;
 const state={checks:0};
 const send=async value=>{
  if(value==='!'){frame='';return;}
  if(value.startsWith('+')){frame+=value.slice(1);return;}
  if(value==='='){
   const pos=Number(new URL(frame.slice(4),'https://device.invalid').searchParams.get('offset')||0);
   page=bytes.slice(pos,pos+4096);
   if(fault==='short page'&&pos>0)page=page.slice(0,-1);
   head='R200,'+bytes.length+','+page.length;
   reply=encoder.encode(head);return;
  }
  if(value==='?'){reply=encoder.encode(head);return;}
  if(value==='?c'){
   let hash=2166136261;
   for(const n of page)hash=Math.imul(hash^n,16777619)>>>0;
   reply=encoder.encode(checksums?'C'+hash.toString(16).padStart(8,'0'):head);
   state.checks++;return;
  }
  const [pos,n]=value.slice(1).split(',').map(Number);
  reply=page.slice(pos,pos+n);
  if(fault==='wrong portion'&&pos===240)reply=page.slice(0,n);
 };
 const deps={
  encoder,decoder,bleWrite:send,bleRead:async()=>reply,bleEpoch:1,bleChunk:240,
  checkSignal(){},nap:async()=>{}
 };
 const fetch=new Function(...Object.keys(deps),'let bleJogTail=null;'+source+'return bleFetch;')(...Object.values(deps));
 return {fetch,state};
}

test('BLE telemetry and 10-cycle report reassemble complete pages',async()=>{
 const telemetry={state:'idle',count:0,measureFinished:true};
 assert.deepEqual(await (await connect(telemetry).fetch('/api/live')).json(),telemetry);
 const read=connect(report);
 assert.deepEqual(await (await read.fetch('/api/report')).json(),report);
 assert.equal(read.state.checks,2);
 assert.deepEqual(await (await connect(report,null,false).fetch('/api/report')).json(),report);
});

test('BLE fails closed on a short page or same-length wrong portion',async()=>{
 await assert.rejects(connect(report,'short page').fetch('/api/report'),/изменились/);
 await assert.rejects(connect(report,'wrong portion').fetch('/api/report'),/Контрольная сумма/);
 assert.deepEqual(await (await connect(report).fetch('/api/report')).json(),report);
});

test('last measurement CSV is transferred without conversion',async()=>{
 const csv='kind,point,rpm,ms,raw_adc,delta_adc,n\r\nraw,1,100,0,123,5,1\r\n';
 assert.equal(await (await connect(csv).fetch('/trace.csv?type=measurement')).text(),csv);
});
