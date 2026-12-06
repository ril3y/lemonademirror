// Positive verification of the FIXED gestures.js against codex-mirror-2's two
// remaining F1/F2 interleavings (recheck-ca973a4.mjs). Same virtual harness,
// but asserts the CORRECT behavior instead of reproducing the defect.
// Run: node --experimental-vm-modules --test verify-interleavings.mjs
import test from 'node:test';
import assert from 'node:assert/strict';
import vm from 'node:vm';
import {readFileSync} from 'node:fs';
const source=readFileSync('/fast-pool/projects/lumenos/ui/lumenos-ui/gestures.js','utf8');
const flush=async()=>{for(let i=0;i<5;i++)await new Promise(resolve=>setImmediate(resolve));};
function harness({pendingCamera=false,pendingPlay=false}={}){
  let settings={},resolveCamera,next=0;
  const intervals=[],frames=new Map(),plays=[],streams=[],listeners=new Map(),attrs=new Map();
  function freshStream(){const s={stops:0,getTracks:()=>[{stop:()=>s.stops++}]};streams.push(s);return s;}
  const camera={readyState:2,currentTime:0,srcObject:null,play:()=>pendingPlay?new Promise(resolve=>plays.push(resolve)):Promise.resolve()};
  const pill={setAttribute(){},addEventListener(){}};
  const document={documentElement:{setAttribute:(k,v)=>attrs.set(k,v),removeAttribute:k=>attrs.delete(k)},
    body:{classList:{contains:()=>true}},getElementById:id=>({camera,gesturePill:pill,gestureLabel:{}}[id]),
    createElement:()=>({getContext:()=>({drawImage(){},getImageData:()=>({data:new Uint8ClampedArray(64*48*4)})})})};
  const window={isSecureContext:true,lumenos:{cycle(){}},addEventListener:(name,fn)=>listeners.set(name,fn),dispatchEvent(){}};
  const context=vm.createContext({document,window,location:{search:'?kiosk=1'},URLSearchParams,
    navigator:{mediaDevices:{getUserMedia:()=>pendingCamera?new Promise(resolve=>resolveCamera=()=>resolve(freshStream())):Promise.resolve(freshStream())}},
    localStorage:{getItem:()=>JSON.stringify(settings)},performance:{now:()=>0},console:{warn(){},error(){}},
    CustomEvent:class{},setInterval:fn=>{intervals.push(fn);return intervals.length;},
    requestAnimationFrame:fn=>{frames.set(++next,fn);return next;},cancelAnimationFrame:id=>frames.delete(id)});
  new vm.Script(source,{importModuleDynamically:()=>new Promise(()=>{})}).runInContext(context);
  return {camera,intervals,frames,plays,streams,attrs,
    settings:value=>settings=value,resolveCamera:()=>resolveCamera(),sync:()=>intervals.forEach(fn=>fn())};
}

test('FIX F1 remainder: disabling during pending permission cancels the start', async()=>{
  const h=harness({pendingCamera:true});
  h.settings({gesture:false}); h.sync();   // disable while getUserMedia is still pending
  h.resolveCamera(); await flush();
  assert.equal(h.camera.srcObject,null,'no srcObject installed after cancel');
  assert.equal(h.frames.size,0,'no animation loop installed');
  assert.equal(h.streams[0].stops,1,'the late-resolved stream was stopped');
});
test('FIX F2 remainder: cancelled old start does NOT stop the newer stream', async()=>{
  const h=harness({pendingPlay:true}); await flush();
  assert.equal(h.plays.length,1,'start A suspended at play()');
  h.settings({gesture:false}); h.sync();
  assert.equal(h.streams[0].stops,1,'A stream stopped on disable');
  h.settings({gesture:true}); h.sync(); await flush();
  assert.equal(h.plays.length,2,'start B began a new session');
  const newer=h.streams[1];
  assert.equal(h.camera.srcObject,newer,'B installed its own srcObject');
  assert.equal(newer.stops,0,'B stream alive before A resumes');
  h.plays[0]();            // the OLD cancelled A play() finally resolves
  await flush();
  assert.equal(newer.stops,0,"A's cancelled continuation did NOT stop B's stream");
  assert.equal(h.camera.srcObject,newer,"A's cancelled continuation did NOT clear B's srcObject");
});
