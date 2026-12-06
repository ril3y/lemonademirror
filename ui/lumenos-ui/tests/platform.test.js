import test from "node:test";
import assert from "node:assert/strict";
import {AppRegistry,createContextStore,freshRecord,sensorSnapshot} from "../apps/framework.js";
import {weatherView} from "../apps/weather.js";
import {tideView} from "../apps/tides.js";
import {SwipeDetector,GestureRouter,LocalHandAdapter} from "../apps/gestures.js";
import {createAppShell,quietHoursActive} from "../apps/shell.js";

const element=()=>({textContent:"",replaceChildren(){this.textContent="";}});
const handAt=(x,y=.6)=>{
  const hand=Array.from({length:21},()=>({x,y:.6}));hand[0].y=.9;hand[9].y=y;
  for(const tip of [8,12,16,20]){hand[tip].y=.2;hand[tip-2].y=.5;}
  return hand;
};

test("app instances are independent and hooks are cleaned after unmount",()=>{
  const store=createContextStore(),registry=new AppRegistry(store);let mounts=0,updates=0,signals=0,unmounts=0;
  registry.register({id:"test",title:"Test",surfaces:["home-glance","full"],create:()=>({
    mount(_el,ctx){mounts++;ctx.hooks.light.subscribe(()=>signals++);},update(){updates++;},unmount(){unmounts++;},
  })});
  const a=registry.mount("test","home-glance",element()),b=registry.mount("test","full",element());
  store.publish("light",{level:.3});assert.equal(signals,2);store.set({scene:"night"});assert.equal(updates,2);
  a.unmount();a.unmount();store.publish("light",{level:.8});assert.equal(signals,3);
  registry.unmountAll();store.set({scene:"day"});store.publish("light",{});
  assert.equal(mounts,2);assert.equal(unmounts,2);assert.equal(updates,2);b.unmount();
});

test("registry rejects duplicates, unsupported surfaces and unqualified PiP",()=>{
  const registry=new AppRegistry(createContextStore());
  const app={id:"video",surfaces:["pip"],create:()=>({mount(){},update(){},unmount(){}})};
  registry.register(app);assert.throws(()=>registry.register(app),/duplicate/);
  assert.throws(()=>registry.mount("video","pip",element()),/unavailable/);
  assert.throws(()=>registry.mount("video","full",element()),/Unsupported/);
  assert.throws(()=>registry.register({id:"bad",surfaces:["native"],create(){}}),/Invalid/);
});

test("contexts are snapshots, hooks reject unknown topics and broken listeners are isolated",()=>{
  const store=createContextStore({settings:{units:"F"}});const value=store.snapshot();
  assert.throws(()=>{value.settings.units="C";},TypeError);assert.equal(store.snapshot().settings.units,"F");
  assert.throws(()=>store.subscribe("camera",()=>{}),/Unknown/);
  let good=0;store.subscribe("presence",()=>{throw new Error("app failed");});store.subscribe("presence",()=>good++);
  const error=console.error;try{console.error=()=>{};store.publish("presence",{});}finally{console.error=error;}
  assert.equal(good,1);
});

test("failed app mount unsubscribes and clears its partial DOM",()=>{
  const store=createContextStore(),registry=new AppRegistry(store);let signals=0;
  registry.register({id:"broken",surfaces:["full"],create:()=>({
    mount(host,ctx){host.textContent="partial";ctx.hooks.light.subscribe(()=>signals++);throw Error("failed");},update(){},unmount(){},
  })});
  const host=element();assert.throws(()=>registry.mount("broken","full",host),/failed/);
  store.publish("light",{});assert.equal(signals,0);assert.equal(host.textContent,"");
});

test("stale/future/invalid sensor records cannot strand the display asleep",()=>{
  for(const record of [null,{ts:1,awake:false},{ts:50,awake:false},{ts:10,light:".4"}]){
    const result=sensorSnapshot(record,40_000);assert.equal(result.awake,true);assert.equal(result.light,null);
  }
  assert.equal(freshRecord({ts:40},40_000),true);
  const live=sensorSnapshot({ts:40,awake:false,light:.4,scene:"sunset",source:"sim"},40_000);
  assert.deepEqual(live,{awake:false,scene:"sunset",light:.4,presenceAge:null,status:"preview"});
});

test("Weather converts only known producer Fahrenheit data and never invents live conditions",()=>{
  const ctx={conditionsStatus:"live",settings:{units:"C"},conditions:{ts:10,temperatureUnit:"F",weather:{temp:"68°",desc:"<img onerror=alert(1)>"}}};
  assert.equal(weatherView(ctx).temperature,"20°C");assert.equal(weatherView(ctx).description,"<img onerror=alert(1)>");
  delete ctx.conditions.temperatureUnit;assert.equal(weatherView(ctx).temperature,"—");
  ctx.conditionsStatus="unavailable";assert.equal(weatherView(ctx).description,"Weather unavailable");
  assert.equal(tideView(ctx).phase,null);
});

test("Tides requires fresh feed and phase in bounds",()=>{
  const ctx={conditionsStatus:"live",conditions:{tide:{text:"Rising",loc:"Station",phase:.5}}};
  assert.equal(tideView(ctx).phase,.5);ctx.conditions.tide.phase=2;assert.equal(tideView(ctx).phase,null);
  ctx.conditionsStatus="unavailable";assert.equal(tideView(ctx).text,"Tides unavailable");
});

test("open-palm swipe emits once, mirrors direction once and requires lowering to rearm",()=>{
  const detector=new SwipeDetector();assert.equal(detector.update(handAt(.3),0),null);
  assert.equal(detector.update(handAt(.55),200),"left");assert.equal(detector.update(handAt(.8),300),null);
  detector.update(null,400);detector.update(null,650);
  detector.update(handAt(.7),700);assert.equal(detector.update(handAt(.4),900),"right");
});

test("slow, diagonal, malformed and closed-hand samples cannot become swipes",()=>{
  const detector=new SwipeDetector();detector.update(handAt(.3),0);
  assert.equal(detector.update(handAt(.6),700),null);assert.equal(detector.update(handAt(.8,.8),750),null);
  assert.equal(detector.update([{x:NaN,y:.5}],800),null);
  const closed=handAt(.3);for(const tip of [8,12,16,20])closed[tip].y=.7;
  assert.equal(detector.update(closed,850),null);
});

test("gesture ingress refuses old/replayed/unknown events and consumes disabled sequences",()=>{
  let enabled=true,blocked=false,swipes=0;
  const router=new GestureRouter({enabled:()=>enabled,blocked:()=>blocked,onSwipe:()=>swipes++,now:()=>1000});
  const stop=router.registerSource("bridge");const event={v:1,producer:"bridge",seq:1,type:"swipe",direction:"left",sentAt:1000};
  assert.equal(router.accept({...event,producer:"unknown"}),false);assert.equal(router.accept({...event,sentAt:-1}),false);
  assert.equal(router.accept(event),true);assert.equal(router.accept(event),false);
  enabled=false;assert.equal(router.accept({...event,seq:2}),false);
  enabled=true;assert.equal(router.accept({...event,seq:2}),false);
  blocked=true;assert.equal(router.accept({...event,seq:3}),false);assert.equal(swipes,1);
  stop();assert.equal(router.accept({...event,seq:4}),false);
});

test("local hand adapter is inert without explicit source/model opt-in and processes only new frames",()=>{
  let hits=0,x=.3;const router=new GestureRouter({enabled:()=>true,onSwipe:()=>hits++,now:()=>1000});
  const adapter=new LocalHandAdapter({router,session:"test",now:()=>1000});
  assert.equal(adapter.active,false);assert.throws(()=>adapter.start(),/unavailable/);
  const video={readyState:2,currentTime:0};const tracker={detectForVideo:()=>({landmarks:[handAt(x)]})};
  adapter.start({tracker,video,sourceKind:"approved-shared-source",explicitOptIn:true});
  adapter.frame(0);x=.6;assert.equal(adapter.frame(100),false);video.currentTime=1;assert.equal(adapter.frame(200),true);
  assert.equal(hits,1);adapter.stop();assert.equal(router.sources.size,0);assert.equal(adapter.frame(300),false);
});

test("model failure releases gesture registration without affecting other app inputs",()=>{
  const router=new GestureRouter();const adapter=new LocalHandAdapter({router,session:"failure"});
  adapter.start({tracker:{detectForVideo(){throw Error("model error");}},video:{readyState:2,currentTime:1},sourceKind:"approved-shared-source",explicitOptIn:true});
  assert.throws(()=>adapter.frame(1),/model error/);assert.equal(adapter.active,false);assert.equal(router.sources.size,0);
});

test("adapter restart binds a fresh generation so a prior session swipe cannot replay",()=>{
  const router=new GestureRouter({enabled:()=>true,now:()=>1000});const adapter=new LocalHandAdapter({router,session:"restart"});
  const inputs={tracker:{detectForVideo:()=>({landmarks:[]})},video:{readyState:2,currentTime:1},sourceKind:"approved-shared-source",explicitOptIn:true};
  adapter.start(inputs);const old=adapter.producer;adapter.stop();adapter.start(inputs);
  assert.notEqual(adapter.producer,old);
  assert.equal(router.accept({v:1,producer:old,seq:1,type:"swipe",direction:"left",sentAt:1000}),false);adapter.stop();
});

test("quiet-hours UI policy agrees with overnight and exclusive-end dim contract",()=>{
  const settings={quietHours:{enabled:true,start:"22:00",end:"06:30"}};
  for(const [clock,want]of [["21:59",false],["22:00",true],["00:00",true],["06:29",true],["06:30",false]])
    assert.equal(quietHoursActive(settings,new Date("2026-12-06T"+clock)),want);
  settings.quietHours.end="22:00";assert.equal(quietHoursActive(settings,new Date("2026-12-06T22:00")),false);
  settings.quietHours.start="25:00";assert.equal(quietHoursActive(settings),false);
});

test("shell hooks publish typed input; missing native bridges remain explicitly unavailable",()=>{
  const shell=createAppShell({now:()=>40_000});let presence,light,scenes=0;
  shell.store.subscribe("presence",value=>{presence=value;});shell.store.subscribe("light",value=>{light=value;});
  shell.updateState({ts:40,awake:true,scene:"day",light:.3});assert.equal(presence.awake,true);assert.equal(light.level,.3);
  shell.updateConditions({ts:40,ok:true,weather:{temp:"68°",desc:"Clear"}});assert.equal(shell.store.snapshot().conditionsStatus,"live");
  shell.updateConditions({ts:0,ok:false});assert.equal(shell.store.snapshot().conditionsStatus,"unavailable");
  assert.equal(shell.open("weather").ok,false);assert.equal(shell.open("weather","pip").ok,false);
  assert.equal(shell.store.snapshot().capabilities.settingsPersistence,false);assert.equal(shell.store.snapshot().capabilities.nativePip,false);
  shell.updateSettings(null);assert.deepEqual(shell.store.snapshot().settings,{});
  const release=shell.gestures.registerSource("native-bridge");assert.equal(shell.store.snapshot().capabilities.gesture,true);
  release();assert.equal(shell.store.snapshot().capabilities.gesture,false);shell.dispose();shell.dispose();
  assert.throws(()=>shell.gestures.registerSource("late"),/disposed/);assert.equal(scenes,0);
});
