// Run from the repository root: node firmware/v3/auto_descent_test.mjs
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const firmware = readFileSync(process.argv[2] ?? new URL('./viscometer/firmware.cpp', import.meta.url), 'utf8');
const descent = firmware.match(/bool beginRun\(bool reference,unsigned runs=0\)[\s\S]*?(?=\nvoid startLocal\()/)?.[0];
assert.ok(descent, 'Find the shared automatic run entry point');
assert.match(firmware, /return beginRun\(true\)\?String\(""\):notice;/, 'Reference calibration starts through beginRun(true)');
assert.match(firmware, /measurementTemp=t;return beginRun\(false,\(unsigned\)runs\)\?String\(""\):notice;/, 'Normal measurement starts through beginRun(false)');
assert.match(descent, /liftMove\(1,d,AUTO_DESCENT_RPM,AUTO_MOVE\)/, 'Shared downward move must use the automatic descent rate, not either manual rate');
assert.match(firmware, /constexpr float AUTO_DESCENT_RPM\s*=\s*100\.0f;/, 'Automatic descent is 100 rpm');
assert.match(firmware, /liftMove\(-1,pos\(\),speed,AUTO_MOVE\)/, 'Return uses its existing speed');
assert.match(firmware, /liftMove\(d,MAX_TRAVEL,jogRPM\(\),who,token\)/, 'Manual jog uses its existing rate');
console.log('PASS: calibration and measurement use a common 100 rpm descent; return and manual jog still use their own rates.');
