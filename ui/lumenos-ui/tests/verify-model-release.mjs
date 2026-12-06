// Completed-model teardown coverage (codex-mirror-2 model-cleanup-d260): a model
// that FINISHED loading must be close()d by stop(), not just on late-cancel/catch.
// No model/network/GPU/camera actually used. Run with --experimental-vm-modules.
import vm from 'node:vm';
import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
const source=readFileSync(new URL('../gestures.js',import.meta.url),'utf8');
let settings={},closed=0,label,vision;
const intervals=[],stream={getTracks:()=>[{stop(){}}]};
const camera={srcObject:null,play:async()=>{},readyState:2,currentTime:0};
const pill={setAttribute(){},addEventListener(){}};label={};
const tracker={close(){closed++;},detectForVideo(){return {landmarks:[]};}};
const document={body:{classList:{contains:()=>true}},documentElement:{setAttribute(){},removeAttribute(){}},
  getElementById:id=>({camera,gesturePill:pill,gestureLabel:label}[id]),
  createElement:()=>({getContext:()=>({drawImage(){},getImageData:()=>({data:new Uint8ClampedArray(64*48*4)})})})};
const context=vm.createContext({document,window:{isSecureContext:true,lumenos:{},addEventListener(){},dispatchEvent(){}},
  navigator:{mediaDevices:{getUserMedia:async()=>stream}},location:{search:'?kiosk=1'},URLSearchParams,
  localStorage:{getItem:()=>JSON.stringify(settings)},performance:{now:()=>0},CustomEvent:class{},console:{error(){},warn(){}},
  requestAnimationFrame:()=>1,cancelAnimationFrame(){},setInterval:fn=>{intervals.push(fn);return 1;}});
const script=new vm.Script(source,{importModuleDynamically:async()=>{
  if(!vision){
    vision=new vm.SyntheticModule(['FilesetResolver','HandLandmarker'],function(){
      this.setExport('FilesetResolver',{forVisionTasks:async()=>({})});
      this.setExport('HandLandmarker',{createFromOptions:async()=>tracker});
    },{context});
    await vision.link(()=>{});await vision.evaluate();
  }
  return vision;
}});
script.runInContext(context);
for(let i=0;i<8;i++)await new Promise(resolve=>setImmediate(resolve));
assert.equal(label.textContent,'Swipe to change scene','model finished loading');
settings={gesture:false};for(const callback of intervals)callback();   // disable -> stop()
assert.equal(camera.srcObject,null,'camera released on stop');
assert.equal(closed,1,'completed model released exactly once by stop()');
console.log('PASS: completed tracker released once by stop(); no leak');
