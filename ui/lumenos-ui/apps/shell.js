/* Explicit attach/update API for the existing home shell. This module does not
 * auto-mount, poll, open a camera or change any device capability/profile.
 */
import {AppRegistry, createContextStore, freshRecord, sensorSnapshot} from "./framework.js";
import {el, Button, Icon, Panel, ListRow} from "./components.js";
import weather from "./weather.js";
import tides from "./tides.js";
import {GestureRouter} from "./gestures.js";

export function quietHoursActive(settings, date = new Date()) {
  const quiet=settings?.quietHours;
  if(!quiet||quiet.enabled!==true)return false;
  const parse=(value)=>typeof value==="string"&&/^(?:[01]\d|2[0-3]):[0-5]\d$/.test(value)?
    Number(value.slice(0,2))*60+Number(value.slice(3)):null;
  const start=parse(quiet.start),end=parse(quiet.end),now=date.getHours()*60+date.getMinutes();
  return start!==null&&end!==null&&start!==end&&(start<end?now>=start&&now<end:now>=start||now<end);
}

export function createAppShell({fullHost = null, onScene = () => {}, onSettings = () => {}, now = () => Date.now()} = {}) {
  const store=createContextStore({conditionsStatus:"unavailable",quiet:false,settings:{gesture:false,units:"F"},
    capabilities:{nativePip:false,mediaPlayback:false,settingsPersistence:false,manualWake:false,gesture:false}});
  let active=null, view=null, home=[], disposed=false, lastSensors=null;
  const registry=new AppRegistry(store,(event,data)=>{
    if(event==="app.open")return open(data?.id,data?.surface);
    return {ok:false,reason:"Unsupported shell request"};
  });
  registry.register(weather).register(tides).register({id:"settings",title:"Settings",icon:"settings",surfaces:["full"],create:()=>({
    mount(host){host.replaceChildren(Panel("Settings",[ListRow("Device settings","Separate Settings page; persistence remains unavailable until the trusted writer exists."),Button("Open Settings",()=>onSettings())]));},
    update(){},unmount(){},
  })});
  function close(){view?.unmount();view=null;active=null;if(fullHost){fullHost.replaceChildren();fullHost.hidden=true;}store.publish("navigation",{app:null,surface:"home-glance"});}
  function open(id,surface="full"){
    if(disposed)return {ok:false,reason:"Shell disposed"};
    if(surface!=="full")return {ok:false,reason:"Native PiP/media bridge unavailable"};
    if(!registry.list().some(app=>app.id===id&&app.surfaces.includes(surface)))return {ok:false,reason:"Unknown app/surface"};
    if(!fullHost)return {ok:false,reason:"Full app host not attached"};
    if(!store.snapshot().awake||store.snapshot().quiet)return {ok:false,reason:"Display asleep/quiet"};
    close();
    const body=el("div",{class:"app-body"});
    fullHost.replaceChildren(el("div",{class:"app-head"},[
      Button(Icon("back"),close,{class:"back","aria-label":"Back to home"}),el("h1",{},registry.list().find(app=>app.id===id).title),
    ]),body);
    fullHost.hidden=false;
    try{view=registry.mount(id,surface,body);active=id;}
    catch(error){close();return {ok:false,reason:String(error.message)};}
    store.publish("navigation",{app:id,surface});return {ok:true};
  }
  const router=new GestureRouter({now,
    enabled:()=>store.snapshot().settings.gesture===true,
    blocked:()=>disposed||!store.snapshot().awake||store.snapshot().quiet,
    onSwipe:(event)=>{
      store.publish("gesture",event);
      if(active)navigateApp(event.direction==="left"?1:-1);
      else onScene(event.direction==="left"?1:-1);
    },
  });
  function navigateApp(delta){
    const state=store.snapshot();
    if(!active||!state.awake||state.quiet)return false;
    const ids=registry.list().map(app=>app.id),index=ids.indexOf(active);
    return open(ids[(index+(delta<0?-1:1)+ids.length)%ids.length]).ok;
  }
  const release=store.onChange((state)=>{if(!state.awake||state.quiet)close();});
  const gestures={
    registerSource(id){
      if(disposed)throw new Error("Shell disposed");
      const stop=router.registerSource(id);
      store.set({capabilities:{...store.snapshot().capabilities,gesture:true}});
      return ()=>{stop();if(!disposed)store.set({capabilities:{...store.snapshot().capabilities,gesture:router.sources.size>0}});};
    },
    accept(event){return !disposed&&router.accept(event);},
  };
  return {
    registry,store,gestures,
    mountHome({weather:weatherHost,tides:tideHost}){
      if(disposed)throw new Error("Shell disposed");
      for(const previous of home)previous.unmount();home=[];
      for(const [id,host]of [["weather",weatherHost],["tides",tideHost]])if(host)home.push(registry.mount(id,"home-glance",host));
    },
    updateSettings(settings={}){
      if(!settings||typeof settings!=="object"||Array.isArray(settings))settings={};
      const state=store.snapshot();const quiet=quietHoursActive(settings,new Date(now()));
      store.set({settings:structuredClone(settings),quiet,awake:quiet?false:(lastSensors?.awake??true)});
      if(JSON.stringify(state.settings)!==JSON.stringify(settings))store.publish("settings",{settings,persistence:"preview/unavailable"});
    },
    updateState(record){
      const sensor=sensorSnapshot(record,now()),state=store.snapshot();lastSensors=sensor;
      const quiet=quietHoursActive(state.settings,new Date(now()));
      store.set({sensors:{light:sensor.light,presenceAge:sensor.presenceAge,status:sensor.status},awake:quiet?false:sensor.awake,quiet,
        scene:sensor.scene??state.scene});
      store.publish("presence",{awake:quiet?false:sensor.awake,age:sensor.presenceAge,status:sensor.status,quiet});
      store.publish("light",{level:sensor.light,status:sensor.light===null?"unavailable":sensor.status});
    },
    updateConditions(record){
      const live=freshRecord(record,now(),1_200_000)&&record.ok===true;
      store.set({conditions:live?{...record,temperatureUnit:"F"}:null,conditionsStatus:live?"live":"unavailable"});
    },
    open,close,navigateApp,
    dispose(){if(disposed)return;close();disposed=true;release();registry.unmountAll();router.sources.clear();home=[];},
  };
}
