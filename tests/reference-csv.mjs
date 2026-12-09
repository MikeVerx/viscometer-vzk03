// Run with node tests/reference-csv.mjs.
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
const html=await readFile(new URL('../docs/index.html',import.meta.url),'utf8');
const script=html.match(/<script>([\s\S]*?)<\/script>/)[1];
assert.match(html,/<button type="button" id="refExport">/);
assert.match(html,/<button type="button" id="refTraceExport">/);
assert.match(html,/<button type="button" id="measureTraceExport">/);
assert.doesNotMatch(html,/href="\/trace\.csv\?type=measurement"/);
assert.doesNotMatch(html,/<a href="\/reference\.csv"/);
assert.equal(new URL('/reference.csv','https://mikeverx.github.io/viscometer-vzk03/').href,'https://mikeverx.github.io/reference.csv');
const deviceFetch=script.slice(script.indexOf('function deviceFetch('),script.indexOf('function downloadText('));
const csvUI=script.slice(script.indexOf('async function readFile('),script.indexOf('let reportBusy='));
const start=new Function('hosted','connected','firmwareResponse','buttons','events','status',[
 'const $=id=>buttons[id];',
 'const text=(id,value)=>status.push([id,value]);',
 'const downloadText=(...args)=>events.push(["download",...args]);',
 'let held=null,traceBusy=false,reportBusy=false,stopPending=false,bleEpoch=0,bleQueue=Promise.resolve();',
 'const bleConnected=()=>connected,bleDevice={gatt:{connected,disconnect(){}}};',
 'const bleFetch=async(path,opt)=>{events.push(["BLE",path,opt]);return firmwareResponse(path);};',
 'const nativeFetch=async(path,opt)=>{events.push(["HTTP",path,opt]);return firmwareResponse(path);};',
 deviceFetch,csvUI,'return {hold(){held=true;}};'
].join('\n'));
function fixture(hosted,connected,respond=()=>new Response('raw_adc\n12\n')){
 const buttons={refExport:{},refTraceExport:{},measureTraceExport:{}},events=[],status=[];
 const controls=start(hosted,connected,respond,buttons,events,status);
 return {buttons,events,status,controls};
}
const raw=fixture(true,true);
await raw.buttons.refExport.onclick();
assert.deepEqual(raw.events.map(e=>e.slice(0,2)),[['BLE','/reference.csv'],['download','VZK03_reference.csv']]);
assert.match(raw.status[0][1],/по Bluetooth/);
assert.match(raw.status.at(-1)[1],/Файл передан браузеру/);
assert.equal(raw.buttons.refExport.disabled,false);
await raw.buttons.refTraceExport.onclick();
assert.deepEqual(raw.events.slice(-2).map(e=>e.slice(0,2)),[['BLE','/trace.csv?type=reference'],['download','VZK03_reference_trace.csv']]);

const measurement=fixture(true,true);
await measurement.buttons.measureTraceExport.onclick();
assert.deepEqual(measurement.events.map(e=>e.slice(0,2)),[['BLE','/trace.csv?type=measurement'],['download','VZK03_measurement_trace.csv']]);
assert.equal(measurement.events[0][2].method,undefined);
assert.ok(measurement.status.every(([id])=>id==='measureCsvStatus'));
assert.match(measurement.status.at(-1)[1],/Файл передан браузеру/);

const noMeasurement=fixture(true,true,()=>new Response('Нет сохранённого сигнала',{status:409}));
await noMeasurement.buttons.measureTraceExport.onclick();
assert.equal(noMeasurement.events.length,1);
assert.equal(noMeasurement.status.at(-1)[0],'measureCsvStatus');
assert.match(noMeasurement.status.at(-1)[1],/Не удалось скачать CSV: Нет сохранённого сигнала/);
assert.equal(noMeasurement.buttons.measureTraceExport.disabled,false);

const missing=fixture(true,true,()=>new Response('Нет завершённых данных',{status:409}));
await missing.buttons.refExport.onclick();
assert.equal(missing.events.length,1);
assert.match(missing.status.at(-1)[1],/Не удалось скачать CSV: Нет завершённых данных/);
assert.equal(missing.buttons.refExport.disabled,false);

const offline=fixture(true,false);
await offline.buttons.refExport.onclick();
assert.deepEqual(offline.events,[]);
assert.match(offline.status.at(-1)[1],/Сначала подключите Bluetooth/);

const held=fixture(true,true);
held.controls.hold();
await held.buttons.refExport.onclick();
assert.deepEqual(held.events,[]);
assert.match(held.status.at(-1)[1],/Дождитесь остановки/);

const local=fixture(false,false);
await local.buttons.refExport.onclick();
assert.deepEqual(local.events.map(e=>e.slice(0,2)),[['HTTP','/reference.csv'],['download','VZK03_reference.csv']]);
console.log('Reference and measurement CSV buttons: BLE, local HTTP, busy, disconnected, and firmware error passed');
