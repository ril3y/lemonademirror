# App modules and shell attachment

Offline app platform attached to the existing polished home after its explicit
file handoff. The home keeps sensor/network polling, scene/layout/wordmark and
briefing ownership; Weather/Tides have one renderer each through this registry.
No native device capability is made available by this browser attachment.

## Existing home attachment / reuse

Import `widgets.css` plus `apps/platform.css`, add an initially hidden
`<section class="platform-sheet" hidden>` within the existing screen, and call:

```js
import {createAppShell} from './apps/shell.js';
const apps = createAppShell({
  fullHost: document.querySelector('#fullApp'),
  onScene: (delta) => cycle(delta),
  onSettings: () => { location.href = 'settings.html'; },
});
apps.mountHome({
  weather: document.querySelector('#weather'),
  tides: document.querySelector('.tide'),
});
// Existing shell keeps sole ownership of polling and scene/wake/layout styling:
apps.updateSettings(readSettings());
apps.updateState(stateJSON);
apps.updateConditions(conditionsJSON);
// pagehide / replacement shell:
apps.dispose();
```

Remove the old hardcoded Weather/Tides DOM updates when attaching; do not let two
renderers mutate those nodes. Existing scene/layout/wordmark handling remains in
the home shell. Delegate keyboard/drag navigation to the active app surface and
exclude focused controls from the old scene shortcuts when attaching. Weather/Tides
mount once and update text, never remote `innerHTML`.
Missing/stale feeds show unavailable, with no invented live sample values.
Weather converts the existing producer's explicit Fahrenheit contract to °C/°F;
another producer needs an adapter. Tide curves are illustrative, not measured
water heights. Settings launches the existing separately owned Settings page;
the framework does not duplicate its controls or claim persistence.

## App contract and hooks

Each definition exports `{id,title,icon,surfaces,create}`. `create()` returns an
independent `{mount(element,ctx), update(ctx), unmount()}` instance, so glance and
full views can coexist without sharing mutable DOM state. The shared context is
a snapshot: scene/awake/conditions/sensors/settings/capabilities, a Date `time`,
`emit(event,data)`, and these subscription hooks:

```js
const stop = ctx.hooks.light.subscribe(({level,status}) => {});
ctx.hooks.presence.subscribe(({awake,age,status,quiet}) => {});
ctx.hooks.gesture.subscribe(({direction,producer,seq,sentAt}) => {});
ctx.hooks.settings.subscribe(({settings,persistence}) => {});
ctx.hooks.navigation.subscribe(({app,surface}) => {});
ctx.emit('app.open', {id:'weather',surface:'full'});
```

Subscriptions are released automatically on unmount, even after a partial mount
failure. One failing callback is isolated from other apps. Apps are trusted
same-origin JavaScript modules; this lifecycle is **not a browser sandbox**.
Polling/network/privileged configuration belong to the shell/services, not apps.

`fresh-bridge` only means a recent bridge record; it does not prove the underlying
camera/feeder is healthy. Missing/stale bridge data defaults awake, unknown light.
Quiet-hour semantics match the dimmer's strict `[start,end)` local-time window.
UI darkness is preview policy; only the separate prototype dim service controls
the backlight. Admin stop/restore and unavailable manual wake remain as documented
in `services/lumenos-dim/README.md`.

## Gesture seam

`gestures.js` ports the design-kit open-palm detector, retaining .18 horizontal
travel / 650 ms / .12 vertical drift / 240 ms lowering to re-arm. It mirrors camera
coordinates exactly once; a real camera-to-portrait calibration remains pending.
`LocalHandAdapter` consumes an **already initialized locally supplied** MediaPipe
tracker and an explicitly approved shared frame source. It makes no imports,
downloads, camera permission requests or raw sensor acquisitions by itself.
The caller owns the borrowed tracker/video lifecycle and any animation callback.
No model/WASM bundle or source bridge is supplied or implicitly enabled here.

```js
import {LocalHandAdapter} from './apps/gestures.js';
const input = new LocalHandAdapter({router: apps.gestures});
// Only after the actual shared-source/model and explicit user opt-in exist:
input.start({tracker,video,explicitOptIn:true,sourceKind:'approved-shared-source'});
input.frame(performance.now()); // once per new video frame
input.stop();                  // on failure, disabled setting or pagehide
```

For a future native bridge, explicitly register a fresh producer/session identity
with `apps.gestures.registerSource(id)` and feed translated app events with
`{v:1,producer,seq,type:'swipe',direction:'left'|'right',sentAt:epochMilliseconds}`.
The bridge must validate its kernel boot/producer generation and source freshness
before translating the service protocol. Browser code cannot open the Unix socket.
This app-local format is not the native gesture socket schema. Unknown sources,
old/future/repeated sequences and stale events are refused; disabled/asleep/quiet
input consumes its sequence without navigation. A gesture never requests manual
wake, changes backlight state or bypasses quiet hours. Home swipes request a scene;
full-view swipes navigate registered apps.

## Deliberately unavailable

`nativePip`, qualified media playback, settings persistence, manual wake and real
gesture input stay false until their actual bridges exist. Full views here are DOM
containers, not independently composited Wayland surfaces. The native Hantro NV12
PiP path and GL/optional GC520 backend remain the separate compositor design in
`docs/lumenos-compositor-design.md`. No change to graphics-profile readiness,
autoplay, image defaults, privileged writer, raw camera or held Rust/SDP backend.

## Verify without hardware

Run `npm test` in `ui/lumenos-ui` (Node 18+ with built-in test/structuredClone; no
packages or install step). Fifteen tests cover lifecycle/cleanup, stale inputs,
unit conversion, swipe timing/re-arm/replay, disabled/quiet ingress and failures.
Serve the checkout with an ordinary local static server and open
`ui/lumenos-ui/tests/browser.html` for fourteen synthetic DOM checks, including
safe text, home/full/back, keyboard/gesture navigation and controls. This fixture
does not load the production home, request a camera or fetch weather/models.
`tests/home-browser.html` separately loads the actual home in a same-origin frame
and checks thirteen integration behaviors with synthetic injected conditions;
do not run weather/LLM producers or enable the preview camera for these checks.
Target runtime/web-host selection and user-watched on-glass validation stay open.

To run both browser fixtures automatically with an isolated loopback server,
blocked external sources and captured DOM evidence (host Chromium required):

```sh
python3 -I ui/lumenos-ui/tests/run-browser.py --output /absolute/new/work-directory
```
