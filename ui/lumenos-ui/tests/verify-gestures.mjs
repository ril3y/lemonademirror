// Positive verification of the FIXED gestures.js against codex-mirror-2's 5 findings.
// Same virtual DOM/camera/model harness as proof.mjs, but asserts correct behavior.
import test from 'node:test';
import assert from 'node:assert/strict';
import vm from 'node:vm';
import {readFileSync} from 'node:fs';
const source=readFileSync('/fast-pool/projects/lumenos/ui/lumenos-ui/gestures.js','utf8');
const flush=()=>new Promise(resolve=>setImmediate(resolve));
function harness({kiosk=true,pendingCamera=false,pendingModel=false}={}){
  let settings={},resolveCamera,stops=0,now=0,next=0;
  const attrs=new Map(),listeners=new Map(),pillEvents=new Map(),intervals=[],frames=new Map(),events=[];
  const stream={getTracks:()=>[{stop:()=>stops++}]};
  const camera={readyState:2,currentTime:0,srcObject:null,play:async()=>{}};
  const pill={querySelector:()=>null,setAttribute(){},addEventListener:(name,fn)=>pillEvents.set(name,fn)};
  const label={};
  const root={setAttribute:(key,value)=>attrs.set(key,value),removeAttribute:key=>attrs.delete(key)};
  const document={documentElement:root,body:{classList:{contains:()=>kiosk}},
    getElementById:id=>({camera,gesturePill:pill,gestureLabel:label}[id]),
    createElement:()=>({getContext:()=>({drawImage(){},getImageData:()=>({data:new Uint8ClampedArray(64*48*4)})})})};
  const window={isSecureContext:true,addEventListener:(name,fn)=>listeners.set(name,fn),dispatchEvent:event=>events.push(event),lumenos:{cycle(){}}};
  const navigator={mediaDevices:{getUserMedia:()=>pendingCamera?new Promise(resolve=>resolveCamera=resolve):Promise.resolve(stream)}};
  const context={document,window,navigator,location:{search:kiosk?'?kiosk=1':''},
    localStorage:{getItem:()=>JSON.stringify(settings)},URLSearchParams,performance:{now:()=>now},
    CustomEvent:class{constructor(type,options){this.type=type;this.detail=options.detail;}},
    console:{error(){},warn(){}},setInterval:(fn)=>{intervals.push(fn);return intervals.length;},
    requestAnimationFrame:fn=>{frames.set(++next,fn);return next;},cancelAnimationFrame:id=>frames.delete(id)};
  const script=new vm.Script(source,{importModuleDynamically:()=>pendingModel?new Promise(()=>{}):Promise.reject(Error('offline model'))});
  script.runInNewContext(context);
  return {attrs,frames,intervals,camera,events,pillEvents,label,
    setSettings:value=>{settings=value;},get stops(){return stops;},
    resolveCamera:()=>resolveCamera(stream),pagehide:()=>listeners.get('pagehide')(),
    tick(time,videoTime){now=time;camera.currentTime=videoTime;const entries=[...frames];frames.clear();for(const[,fn]of entries)fn(time);},
  };
}

test('FIX 1: kiosk setting off stops capture', async()=>{
  const h=harness();await flush();await flush();
  assert.equal(h.camera.srcObject!==null,true,'camera started');
  assert.ok(h.intervals.length>=1,'kiosk registers a sync interval');
  h.setSettings({gesture:false});for(const interval of h.intervals)interval();
  assert.ok(h.stops>=1,'tracks stopped');
  assert.equal(h.camera.srcObject,null,'srcObject cleared');
});
test('FIX 2: pagehide during pending permission cancels later capture', async()=>{
  const h=harness({pendingCamera:true});h.pagehide();h.resolveCamera();await flush();await flush();
  assert.equal(h.camera.srcObject,null,'no srcObject installed after cancel');
  assert.equal(h.frames.size,0,'no animation callback installed');
  assert.ok(h.stops>=1,'resolved stream tracks were stopped');
});
test('FIX 3: pending model does NOT block the presence loop', async()=>{
  const h=harness({pendingModel:true});await flush();await flush();
  assert.equal(h.attrs.get('data-presence'),'present','presence seeded');
  assert.ok(h.frames.size>=1,'frame loop running before model resolves');
});
test('FIX 4: stop/restart re-publishes presence', async()=>{
  const h=harness({kiosk:false});
  h.pillEvents.get('click')();await flush();await flush();
  assert.equal(h.attrs.get('data-presence'),'present','present after start');
  h.pillEvents.get('click')();assert.equal(h.attrs.has('data-presence'),false,'cleared on stop');
  h.pillEvents.get('click')();await flush();await flush();
  assert.equal(h.camera.srcObject!==null,true,'restarted');
  assert.equal(h.attrs.get('data-presence'),'present','presence RE-published after restart');
});
test('FIX 5: frozen video fails bright (unknown), not stale absent', async()=>{
  const h=harness();await flush();await flush();
  h.tick(120,1);h.tick(61000,2);
  assert.equal(h.attrs.get('data-presence'),'absent','absent while sampling (no motion, idle elapsed)');
  h.tick(500000,2);   // video frozen (currentTime unchanged), well past LIVENESS_MS
  assert.equal(h.attrs.has('data-presence'),false,'stale -> attribute dropped (fail-bright), not stuck absent');
  assert.ok(h.frames.size>=1,'loop still alive');
});
