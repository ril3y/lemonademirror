/* Open-palm swipe logic ported from the design kit: 4 extended fingers, .18
 * horizontal travel within 650ms, <=.12 vertical drift, lower hand for 240ms
 * to re-arm. Camera coordinates are mirrored exactly once here, NOT by apps.
 */
export class SwipeDetector {
  constructor(){this.reset();}
  reset(){this.origin=null;this.locked=false;this.absentSince=null;this.previous=-Infinity;}
  update(hand,now){
    if(!Number.isFinite(now)||now<this.previous){this.reset();return null;}
    this.previous=now;
    const valid=Array.isArray(hand)&&hand.length>=21&&hand.slice(0,21).every(p=>
      p&&Number.isFinite(p.x)&&Number.isFinite(p.y)&&p.x>=0&&p.x<=1&&p.y>=0&&p.y<=1);
    const distance=(p)=>Math.hypot(p.x-hand[0].x,p.y-hand[0].y);
    const open=valid&&[8,12,16,20].every(tip=>distance(hand[tip])>distance(hand[tip-2])*1.08);
    if(!open){this.origin=null;this.absentSince??=now;if(now-this.absentSince>240)this.locked=false;return null;}
    this.absentSince=null;if(this.locked)return null;
    const point={x:1-hand[9].x,y:hand[9].y,time:now};
    if(!this.origin||now-this.origin.time>650||Math.abs(this.origin.y-point.y)>.12)this.origin=point;
    const delta=point.x-this.origin.x;
    if(Math.abs(delta)<.18)return null;
    this.locked=true;return delta<0?"left":"right";
  }
}

export class GestureRouter {
  constructor({enabled=()=>false,blocked=()=>false,onSwipe=()=>{},now=()=>Date.now()}={}){
    this.enabled=enabled;this.blocked=blocked;this.onSwipe=onSwipe;this.now=now;this.sources=new Map();
  }
  registerSource(id){
    if(typeof id!=="string"||!id||id.length>128||this.sources.has(id)||this.sources.size>=8)throw new TypeError("Invalid gesture source");
    this.sources.set(id,0);return()=>this.sources.delete(id);
  }
  accept(event){
    if(!event||event.v!==1||!this.sources.has(event.producer)||!Number.isSafeInteger(event.seq)||event.seq<=this.sources.get(event.producer))return false;
    if(event.type!=="swipe"||!["left","right"].includes(event.direction)||!Number.isFinite(event.sentAt)||
      this.now()-event.sentAt<0||this.now()-event.sentAt>1000)return false;
    // Consume sequence even while disabled/asleep, so enabling cannot replay it.
    this.sources.set(event.producer,event.seq);
    if(!this.enabled()||this.blocked())return false;
    this.onSwipe(Object.freeze({...event}));return true;
  }
}

export class LocalHandAdapter {
  constructor({router,session="preview-"+globalThis.crypto.randomUUID(),now=()=>Date.now()}={}){
    if(typeof session!=="string"||!session||session.length>100)throw new TypeError("Invalid adapter session");
    this.router=router;this.session=session;this.now=now;this.detector=new SwipeDetector();this.seq=0;this.active=false;this.generation=0;
  }
  // No camera acquisition, automatic import, CDN or model URL. The native bridge
  // or an explicit desk-preview action supplies an already initialized tracker
  // and a camhub-compatible frame/video source. Merely constructing is inert.
  start({tracker,video,explicitOptIn=false,sourceKind}={}){
    if(!explicitOptIn||sourceKind!=="approved-shared-source"||typeof tracker?.detectForVideo!=="function"||!video)
      throw new Error("Gesture input unavailable: opt-in, local model and approved shared source required");
    if(this.active)throw new Error("Gesture input already active");
    const producer=this.session+":"+(++this.generation);
    const unregister=this.router.registerSource(producer);
    this.tracker=tracker;this.video=video;this.active=true;this.detector.reset();this.previousTime=-1;
    this.unregister=unregister;this.producer=producer;this.seq=0;
  }
  frame(now){
    if(!this.active||this.video.readyState<2||this.video.currentTime===this.previousTime)return false;
    this.previousTime=this.video.currentTime;
    try{
      const hand=this.tracker.detectForVideo(this.video,now).landmarks?.[0];
      const direction=this.detector.update(hand,now);
      return direction?this.router.accept({v:1,producer:this.producer,seq:++this.seq,type:"swipe",direction,sentAt:this.now()}):false;
    }catch(error){this.stop();throw error;}
  }
  stop(){this.unregister?.();this.unregister=null;this.active=false;this.tracker=null;this.video=null;this.detector.reset();}
}
