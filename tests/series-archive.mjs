import assert from 'node:assert/strict';
import {readFileSync,mkdtempSync,writeFileSync,rmSync} from 'node:fs';
import {spawnSync} from 'node:child_process';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import test from 'node:test';

const firmware=readFileSync(new URL('../firmware/v3/viscometer/firmware.cpp',import.meta.url),'utf8');
const next=firmware.slice(firmware.indexOf('void nextSeriesCycle(){'),firmware.indexOf('void completePoint(){'));
test('actual firmware archive commit preserves previous runs and evicts FIFO',()=>{
 const source=`#include <cassert>
#include <cmath>
#include <utility>
using std::isfinite;
constexpr unsigned MAX_SERIES=10,SERIES_HISTORY=2;
struct RunMeta {unsigned id=0;};
struct SeriesPoint {double estimate=NAN;};
struct SavedSeries {RunMeta meta;unsigned requested=0;SeriesPoint points[MAX_SERIES];};
SavedSeries savedSeries[2];
unsigned nextSavedSeries=0,seriesSize=0,seriesDone=0,zeroRetry=0,measureRawCount=0,measureBlockCount=0;
bool afterStop=false;
double result,deltaGrams;
const char *notice,*measureReason="done";
RunMeta measureMeta;
SeriesPoint series[MAX_SERIES];
void beginZero(){}
void returnTop(){}
void finishSeries(const char*){}
${next}
void begin(unsigned id,unsigned n){
 measureMeta.id=id;seriesSize=n;seriesDone=0;
 for(auto& point:series)point.estimate=NAN;
}
void complete(unsigned n){
 for(unsigned i=0;i<n;++i){series[i].estimate=i+1;nextSeriesCycle();}
}
int main(){
 begin(1,10);complete(10);
 assert(savedSeries[0].meta.id==1&&savedSeries[0].points[9].estimate==10);
 begin(2,0);assert(savedSeries[0].meta.id==1);
 begin(3,10);complete(3);assert(savedSeries[0].meta.id==1&&savedSeries[1].meta.id==0);
 begin(4,10);complete(9);nextSeriesCycle();assert(savedSeries[1].meta.id==0);
 begin(5,10);complete(10);assert(savedSeries[0].meta.id==1&&savedSeries[1].meta.id==5);
 begin(6,10);complete(10);assert(savedSeries[0].meta.id==6&&savedSeries[1].meta.id==5);
}`;
 const temp=mkdtempSync(join(tmpdir(),'vzk-archive-'));
 try{
  const cpp=join(temp,'archive.cpp'),exe=join(temp,'archive');
  writeFileSync(cpp,source);
  const build=spawnSync('g++',['-std=c++17','-Wall','-Wextra','-Werror',cpp,'-o',exe],{encoding:'utf8'});
  assert.equal(build.status,0,build.stderr);
  const run=spawnSync(exe,[],{encoding:'utf8'});
  assert.equal(run.status,0,run.stderr);
 }finally{rmSync(temp,{recursive:true,force:true});}
});
