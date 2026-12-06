/* Small app lifecycle + observable context. No device, network or storage calls.
 * Apps are trusted same-origin modules, not an isolation/security sandbox.
 */
const TOPICS = new Set(["presence", "light", "gesture", "settings", "navigation"]);
const clone = (value) => structuredClone(value);
const freeze = (value) => {
  if (value && typeof value === "object") {
    for (const child of Object.values(value)) freeze(child);
    Object.freeze(value);
  }
  return value;
};

export function createContextStore(initial = {}) {
  let state = clone({scene: "day", awake: true, conditions: null, settings: {},
    sensors: {light: null, presenceAge: null}, capabilities: {}, ...initial});
  const events = new Map([...TOPICS].map((name) => [name, new Set()]));
  const changes = new Set();
  const snapshot = () => freeze(clone(state));
  const notify = (listeners, value) => {
    for (const listener of [...listeners]) {
      // One broken app cannot prevent the remaining apps receiving input.
      try { listener(value); } catch (error) { console.error("App subscription failed", error); }
    }
  };
  return {
    snapshot,
    set(patch) { state = {...state, ...clone(patch)}; notify(changes, snapshot()); },
    onChange(fn) { changes.add(fn); return () => changes.delete(fn); },
    subscribe(topic, fn) {
      if (!events.has(topic) || typeof fn !== "function") throw new TypeError("Unknown hook: " + topic);
      events.get(topic).add(fn); return () => events.get(topic).delete(fn);
    },
    publish(topic, value) {
      if (!events.has(topic)) throw new TypeError("Unknown hook: " + topic);
      notify(events.get(topic), freeze(clone(value)));
    },
  };
}

export class AppRegistry {
  #apps = new Map();
  #mounted = new Set();
  constructor(store, emit = () => ({ok: false, reason: "No shell handler"})) {
    this.store = store; this.emit = emit;
  }
  register(definition) {
    if (!definition || !/^[a-z][a-z0-9-]*$/.test(definition.id) || this.#apps.has(definition.id))
      throw new TypeError("Invalid/duplicate app id");
    if (typeof definition.create !== "function" || !Array.isArray(definition.surfaces) ||
        !definition.surfaces.length || definition.surfaces.some((s) => !["home-glance", "full", "pip"].includes(s)))
      throw new TypeError("Invalid app lifecycle/surfaces");
    this.#apps.set(definition.id, Object.freeze({...definition, surfaces: Object.freeze([...definition.surfaces])}));
    return this;
  }
  list() { return [...this.#apps.values()].map(({id, title, icon, surfaces}) => ({id, title, icon, surfaces})); }
  mount(id, surface, element) {
    const definition = this.#apps.get(id);
    if (!definition?.surfaces.includes(surface)) throw new TypeError("Unsupported app surface: " + id + ":" + surface);
    if (surface === "pip" && this.store.snapshot().capabilities.nativePip !== true)
      throw new Error("Native PiP bridge unavailable; DOM layout is not qualified video playback");
    const app = definition.create();
    if (!["mount", "update", "unmount"].every((key) => typeof app[key] === "function"))
      throw new TypeError("Incomplete app lifecycle");
    const owned = new Set(); let disposed = false;
    const context = () => ({...this.store.snapshot(), time: new Date(), surface,
      emit: (event, data) => disposed ? {ok: false, reason: "App unmounted"} : this.emit(event, data),
      hooks: Object.fromEntries([...TOPICS].map((topic) => [topic, {subscribe: (fn) => {
        if (disposed) throw new Error("App unmounted");
        const unsubscribe = this.store.subscribe(topic, fn);
        const stop = () => { unsubscribe(); owned.delete(stop); };
        owned.add(stop); return stop;
      }}])),
    });
    const dispose = () => {
      if (disposed) return;
      disposed = true; for (const stop of [...owned]) stop();
      this.#mounted.delete(dispose);
      try { app.unmount(); } finally { element.replaceChildren(); }
    };
    try {
      app.mount(element, context());
      owned.add(this.store.onChange(() => {
        if (disposed) return;
        try { app.update(context()); }
        catch (error) { dispose(); element.textContent = definition.title + " unavailable"; console.error(error); }
      }));
      this.#mounted.add(dispose);
      return {update: () => { if (!disposed) app.update(context()); }, unmount: dispose};
    } catch (error) { dispose(); throw error; }
  }
  unmountAll() { for (const stop of [...this.#mounted]) stop(); }
}

export function freshRecord(record, now = Date.now(), maxAge = 30_000) {
  return !!record && typeof record === "object" && !Array.isArray(record) &&
    Number.isFinite(record.ts) && now - record.ts * 1000 >= -1000 && now - record.ts * 1000 <= maxAge;
}

export function sensorSnapshot(record, now = Date.now()) {
  const fresh = freshRecord(record, now);
  return {
    awake: fresh && typeof record.awake === "boolean" ? record.awake : true,
    scene: fresh && ["day", "sunset", "night"].includes(record.scene) ? record.scene : null,
    light: fresh && Number.isFinite(record.light) && record.light >= 0 && record.light <= 1 ? record.light : null,
    presenceAge: fresh && Number.isFinite(record.presenceAge) && record.presenceAge >= 0 ? record.presenceAge : null,
    status: fresh ? (record.source === "sim" ? "preview" : "fresh-bridge") : "unavailable",
  };
}
