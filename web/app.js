// The page: draws the panel (a flat version of ceezy's PERFORM view, with its
// tone memories and display, and an editor for every step of the
// envelopes), keeps it in the browser's local storage, and runs the engine
// in an AudioWorklet (ceezy-processor.js). The panel's rules are in
// ceezy-panel.js; the voices are allocated in ceezy-engine.js.
import { Panel, bankNames } from "./ceezy-panel.js";

const $ = (id) => document.getElementById(id);
const el = (tag, props = {}, ...children) => {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (k === "class") e.className = v;
    else if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
    else if (k in e) e[k] = v;
    else e.setAttribute(k, v);
  }
  for (const c of children.flat()) if (c != null) e.append(c);
  return e;
};
const svgEl = (tag, attrs = {}) => {
  const e = document.createElementNS("http://www.w3.org/2000/svg", tag);
  for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v);
  return e;
};
const status = (text, error = false) => { $("status").textContent = text; $("status").classList.toggle("error", error); };

const [params, tones] = await Promise.all([
  fetch("ceezy-params.json").then((r) => r.json()),
  fetch("dsp/tones.json").then((r) => r.json()),
]);
const byId = new Map(params.map((p) => [p.id, p]));
const faustKey = (id) => byId.get(id).path.split("/").slice(2).join("/");
const panel = new Panel(params, tones);
const STORAGE = "ceezy-faust-state-v1";
try {
  const saved = JSON.parse(localStorage.getItem(STORAGE) || "null");
  if (saved) panel.load(saved); else panel.recall(0, 0);
} catch { panel.recall(0, 0); }

//==============================================================================
// Engine: the controls of the first tone, and of the second when Tone Mix plays.

let node = null, context = null, starting = null;
const post = (m) => node?.port.postMessage(m);

/** CeezyPlugin::updateMixEngine(): the second tone's values, the rest the first's, its volume set by the level. */
function mixControlValue(id) {
  if (panel.toneIds.includes(id)) return panel.mixValues()[id];
  if (id === "volume") return panel.get("volume") * Math.sqrt(panel.mixGain());
  return panel.get(id);
}
const mixing = () => panel.get("toneMix") > 0.5 && panel.get("power") > 0.5;
function sendMix() {
  for (const p of params) post({ type: "mixControl", key: faustKey(p.id), value: mixControlValue(p.id) });
  post({ type: "mixing", on: mixing() });
}

let saveTimer = 0;
panel.onChange((id, value) => {
  post({ type: "control", key: faustKey(id), value });
  if (!panel.toneIds.includes(id)) post({ type: "mixControl", key: faustKey(id), value: mixControlValue(id) });
  if (id === "toneMix" || id === "power") post({ type: "mixing", on: mixing() });
  refresh(id);
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => localStorage.setItem(STORAGE, JSON.stringify(panel.save())), 300);
});

async function compile(name) {
  const [module, json] = await Promise.all([
    WebAssembly.compileStreaming(fetch(`dsp/${name}.wasm`)),
    fetch(`dsp/${name}.json`).then((r) => r.json()),
  ]);
  return { module, json };
}

async function startAudio() {
  if (context) { await context.resume(); return; }
  context = new AudioContext({ latencyHint: "interactive" });
  try {
    const [voice, effect] = await Promise.all([compile("voice"), compile("effect"),
      context.audioWorklet.addModule("ceezy-processor.js")]);
    node = new AudioWorkletNode(context, "ceezy", {
      numberOfInputs: 0, outputChannelCount: [2],
      processorOptions: {
        voice, effect,
        controls: params.map((p) => [faustKey(p.id), panel.get(p.id)]),
        mixControls: params.map((p) => [faustKey(p.id), mixControlValue(p.id)]),
      },
    });
    node.port.onmessage = ({ data: m }) => {
      if (m.type === "error") status(`Engine error: ${m.message}`, true);
      if (m.type === "stats")
        status(`${(context.sampleRate / 1000).toFixed(1)} kHz · ${m.active} voices · load ${m.load.toFixed(1)} % · ` +
               `peak ${m.peak > 0 ? (20 * Math.log10(m.peak)).toFixed(1) : "−∞"} dB`);
    };
    node.connect(context.destination);
    post({ type: "mixing", on: mixing() });
    await context.resume();
    $("audio").classList.add("on");
    $("audio").textContent = "Audio on";
    status("Audio on — play the keyboard (mouse, MIDI, or A W S E D F T G Y H U J K)");
  } catch (e) {
    status(`Could not start audio: ${e.message}`, true);
    context = null;
    node = null;
    throw e;
  }
}
const ensureAudio = () => (starting ??= startAudio().finally(() => { starting = null; }));

/** A MIDI message from the keyboard of the page or a MIDI input; program changes are the panel's. */
function midi(status3, d1 = 0, d2 = 0) {
  const channel = (status3 & 0x0f) + 1;
  if ((status3 & 0xf0) === 0xc0) {
    if (channel === panel.get("midiChannel")) { panel.programChange(d1); refreshAll(); }
    return;
  }
  if ((status3 & 0xf0) === 0x90 || (status3 & 0xf0) === 0x80) showKey(d1, (status3 & 0xf0) === 0x90 && d2 > 0);
  post({ type: "midi", status: status3, d1, d2 });
}
const pageChannel = () => 0x00 | (Math.round(panel.get("midiChannel")) - 1);

//==============================================================================
// Controls.

const views = new Map();   // id -> [update functions]
const watch = (id, f) => { if (!views.has(id)) views.set(id, []); views.get(id).push(f); f(); };

function dragValue(target, id, { reversed = false, pixels = 150, onStart } = {}) {
  const p = byId.get(id);
  const range = p.max - p.min;
  target.tabIndex = 0;
  target.addEventListener("pointerdown", (e) => {
    e.preventDefault();
    target.setPointerCapture(e.pointerId);
    onStart?.();
    let last = e.clientY, value = panel.get(id);
    const move = (ev) => {
      const dy = (last - ev.clientY) * (reversed ? -1 : 1);
      last = ev.clientY;
      value = Math.min(p.max, Math.max(p.min, value + (dy / pixels) * range * (ev.shiftKey ? 0.1 : 1)));
      panel.set(id, value, { touch: true });
    };
    const up = () => { target.removeEventListener("pointermove", move); target.removeEventListener("pointerup", up); };
    target.addEventListener("pointermove", move);
    target.addEventListener("pointerup", up);
  });
  target.addEventListener("wheel", (e) => {
    e.preventDefault();
    onStart?.();
    const step = p.step > 0 ? p.step : range / 100;
    panel.set(id, panel.get(id) + (e.deltaY < 0 ? step : -step) * (reversed ? -1 : 1), { touch: true });
  }, { passive: false });
  target.addEventListener("dblclick", () => { onStart?.(); panel.set(id, p.init, { touch: true }); });
  target.addEventListener("keydown", (e) => {
    const step = (p.step > 0 ? p.step : range / 100) * (e.shiftKey ? 10 : 1);
    if (e.key === "ArrowUp" || e.key === "ArrowRight") { onStart?.(); panel.set(id, panel.get(id) + step * (reversed ? -1 : 1), { touch: true }); e.preventDefault(); }
    if (e.key === "ArrowDown" || e.key === "ArrowLeft") { onStart?.(); panel.set(id, panel.get(id) - step * (reversed ? -1 : 1), { touch: true }); e.preventDefault(); }
  });
  target.setAttribute("role", "slider");
  target.setAttribute("aria-label", p.name);
  target.setAttribute("aria-valuemin", p.min);
  target.setAttribute("aria-valuemax", p.max);
}

function knob(id, caption, { short } = {}) {
  const p = byId.get(id);
  const svg = svgEl("svg", { viewBox: "0 0 40 40" });
  svg.append(svgEl("circle", { cx: 20, cy: 20, r: 17, fill: "#0d0e12" }));
  svg.append(svgEl("path", { d: arc(20, 20, 18.5, -135, 135), stroke: "#555b6e", "stroke-width": 1.5, fill: "none" }));
  const body = svgEl("circle", { class: "body", cx: 20, cy: 20, r: 14, fill: "url(#knobgrad)" });
  svg.append(body);
  const line = svgEl("line", { x1: 20, y1: 20, x2: 20, y2: 8, stroke: "#f2f2f2", "stroke-width": 2.2, "stroke-linecap": "round" });
  svg.append(line);
  const val = el("span", { class: "val" });
  const box = el("div", { class: "knob", title: p.name }, svg, el("span", { class: "caption" }, caption), val);
  dragValue(box, id);
  watch(id, () => {
    const v = panel.get(id), a = -135 + 270 * (v - p.min) / (p.max - p.min);
    line.setAttribute("transform", `rotate(${a} 20 20)`);
    val.textContent = short ? short(v) : panel.valueText(p, v);
    box.setAttribute("aria-valuenow", v);
  });
  return box;
}
function arc(cx, cy, r, a0, a1) {
  const pt = (a) => [cx + r * Math.sin(a * Math.PI / 180), cy - r * Math.cos(a * Math.PI / 180)];
  const [x0, y0] = pt(a0), [x1, y1] = pt(a1);
  return `M${x0} ${y0} A${r} ${r} 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${x1} ${y1}`;
}

/** A slider of the envelopes: rates read downwards on the panel (`reversed`), levels upwards. */
function fader(id, caption, reversed) {
  const p = byId.get(id);
  const cap = el("div", { class: "cap" });
  const track = el("div", { class: "track" }, cap);
  const box = el("div", { class: "fader", title: p.name }, track, el("span", { class: "caption" }, caption));
  const env = id.slice(0, 4);
  dragValue(box, id, { reversed, pixels: 90, onStart: () => panel.makeAdsr(env, id) });
  watch(id, () => {
    const f = (panel.get(id) - p.min) / (p.max - p.min);
    cap.style.top = `${(reversed ? f : 1 - f) * 77}px`;
    box.setAttribute("aria-valuenow", panel.get(id));
  });
  return box;
}

function toggle(id, caption, { onPress } = {}) {
  const led = el("span", { class: "led" });
  const button = el("button", { title: byId.get(id)?.name ?? caption, "aria-label": caption,
    onclick: () => (onPress ? onPress() : panel.set(id, panel.get(id) > 0.5 ? 0 : 1, { touch: true })) });
  watch(id, () => {
    led.classList.toggle("on", panel.get(id) > 0.5);
    button.setAttribute("aria-pressed", panel.get(id) > 0.5);
  });
  return el("div", { class: "key" }, el("span", { class: "caption" }, caption), led, button);
}

function pushKey(caption, action, { tint = "", led } = {}) {
  const l = led ? el("span", { class: "led" }) : null;
  const box = el("div", { class: "key" }, el("span", { class: "caption" }, caption), l,
    el("button", { class: tint, "aria-label": caption, onclick: () => { action(); refreshAll(); } }));
  if (led) refreshers.push(() => l.classList.toggle("on", led()));
  return box;
}

const refreshers = [];
const keyEls = new Map();     // MIDI note -> key of the drawn keyboard
let octaveShift = 0;          // of the computer keyboard (Z, X)
function refresh(id) { for (const f of views.get(id) ?? []) f(); }
function refreshAll() { for (const f of views.values()) f.forEach((g) => g()); for (const f of refreshers) f(); }

//==============================================================================
// The panel.

const waveShort = ["SAW", "SQR", "PLS", "DBL", "S-P", "RS1", "RS2", "RS3"];
const lcd = el("pre", { "aria-live": "polite" });
const toneButtons = el("div", { class: "tones" });
for (let i = 0; i < 16; i += 1)
  toneButtons.append(el("button", { textContent: String(i + 1), title: `Tone ${i + 1}`,
    onclick: () => { panel.recall(panel.bank, i); refreshAll(); } }));
refreshers.push(() => [...toneButtons.children].forEach((b, i) => b.classList.toggle("current", i === panel.tone)));

const mixBank = el("select", { "aria-label": "Tone Mix memory", onchange: () => { panel.mixBank = +mixBank.value; sendMix(); } },
  bankNames.map((n, i) => el("option", { value: i, textContent: n })));
const mixTone = el("select", { "aria-label": "Tone Mix tone", onchange: () => { panel.mixTone = +mixTone.value; sendMix(); } },
  Array.from({ length: 16 }, (_, i) => el("option", { value: i, textContent: `NO. ${i + 1}` })));
const mixLevel = el("input", { type: "number", min: 1, max: 9, step: 1, "aria-label": "Tone Mix level",
  onchange: () => { panel.mixLevel = Math.min(9, Math.max(1, Math.round(+mixLevel.value || 9))); sendMix(); } });
refreshers.push(() => { mixBank.value = panel.mixBank; mixTone.value = panel.mixTone; mixLevel.value = panel.mixLevel; });

const wheelThumb = el("div", { class: "thumb" });
const wheelSlot = el("div", { class: "slot", title: "Pitch Bend (springs back)" }, wheelThumb);
wheelSlot.addEventListener("pointerdown", (e) => {
  wheelSlot.setPointerCapture(e.pointerId);
  const r = wheelSlot.getBoundingClientRect();
  const move = (ev) => panel.set("pitchBend", 1 - Math.min(1, Math.max(0, (ev.clientY - r.top) / r.height)));
  move(e);
  const up = () => { panel.set("pitchBend", 0.5); wheelSlot.removeEventListener("pointermove", move); wheelSlot.removeEventListener("pointerup", up); };
  wheelSlot.addEventListener("pointermove", move);
  wheelSlot.addEventListener("pointerup", up);
});
watch("pitchBend", () => { wheelThumb.style.top = `${(1 - panel.get("pitchBend")) * 72}px`; });

const powerButton = el("button", { class: "power", "aria-label": "Power", onclick: () => panel.set("power", panel.get("power") > 0.5 ? 0 : 1) });
watch("power", () => powerButton.classList.toggle("on", panel.get("power") > 0.5));
const volume = el("input", { type: "range", class: "hslider", min: 0, max: 1, step: 0.001, "aria-label": "Volume",
  oninput: () => panel.set("volume", +volume.value) });
watch("volume", () => { volume.value = panel.get("volume"); });

const lineSection = (n) => el("section", { class: "section" }, el("h2", {}, `LINE ${n}`),
  el("div", { class: "grid", style: "grid-template-columns: repeat(6, 56px)" },
    knob(`dco${n}WaveFirst`, "Wave", { short: (v) => waveShort[Math.round(v)] }),
    knob(`dco${n}WaveSecond`, "Wave 2", { short: (v) => (v < 0.5 ? "OFF" : waveShort[Math.round(v) - 1]) }),
    knob(`dcw${n}Level1`, "Bright"), knob(`dcw${n}KeyFollow`, "Key F."), knob(`line${n}Level`, "Level"),
    knob(`line${n}Multiple`, "Mult", { short: (v) => (v < 0.5 ? "×0.5" : `×${Math.round(v)}`) })),
  el("div", { class: "grid", style: "grid-template-columns: repeat(4, 24px) 14px repeat(4, 24px)" },
    fader(`dcw${n}Rate1`, "A", true), fader(`dcw${n}Rate2`, "D", true), fader(`dcw${n}Level2`, "S", false),
    fader(`dcw${n}Rate3`, "R", true), el("span"),
    fader(`dca${n}Rate1`, "A", true), fader(`dca${n}Rate2`, "D", true), fader(`dca${n}Level2`, "S", false),
    fader(`dca${n}Rate3`, "R", true)),
  el("div", { class: "grid", style: "grid-template-columns: 110px 14px 110px" },
    el("span", { class: "sub" }, `DCW ${n} WAVE`), el("span"), el("span", { class: "sub" }, `DCA ${n} AMP`)));

const synth = el("div", { class: "synth" },
  el("div", { class: "rows" },
    el("div", { class: "side" },
      el("div", { class: "brand" }, "FAUST", el("span", {}, "CEEZY")),
      el("span", { class: "caption" }, "Power"), powerButton,
      el("span", { class: "caption" }, "Volume"), volume,
      el("div", { class: "wheel" }, wheelSlot, el("span", { class: "caption" }, "Pitch", el("br"), "Bend"))),
    el("div", { class: "panel" },
      el("section", { class: "section" }, el("h2", {}, "TONE"),
        el("div", { class: "lcd" }, el("div", { class: "caption" }, "DIGITAL SYNTHESIZER"), lcd),
        el("div", { class: "grid", style: "grid-template-columns: repeat(5, 40px)" },
          pushKey("Preset", () => panel.recall(0, panel.tone), { led: () => panel.bank === 0 }),
          pushKey("Intern.", () => panel.recall(1, panel.tone), { led: () => panel.bank === 1 }),
          pushKey("Cartr.", () => panel.recall(2, panel.tone), { led: () => panel.bank === 2 }),
          pushKey("◀ Tone", () => panel.recall(panel.bank, (panel.tone + 15) % 16), { tint: "light" }),
          pushKey("Tone ▶", () => panel.recall(panel.bank, (panel.tone + 1) % 16), { tint: "light" })),
        toneButtons,
        el("div", { class: "grid", style: "grid-template-columns: repeat(3, 52px)" },
          pushKey("Compare", () => panel.recall(panel.bank, panel.tone), { tint: "red" }),
          pushKey("Write", () => { const t = prompt("Write the tone to which memory slot? (I1–I16 internal, C1–C16 cartridge)", `I${panel.tone + 1}`);
            const m = /^([ic])\s*(\d+)$/i.exec((t ?? "").trim());
            if (m && +m[2] >= 1 && +m[2] <= 16) {
              panel.write(m[1].toLowerCase() === "i" ? 1 : 2, +m[2] - 1);
              const name = prompt("Name (16 characters)", panel.memories[panel.bank][panel.tone].name);
              if (name) panel.rename(name);
              localStorage.setItem(STORAGE, JSON.stringify(panel.save()));
            } }, { tint: "red" }),
          toggle("toneMix", "Tone Mix", { onPress: () => { panel.set("toneMix", panel.get("toneMix") > 0.5 ? 0 : 1, { touch: false }); sendMix(); } })),
        el("div", { class: "mixrow" }, "MIX", mixBank, mixTone, "LEVEL", mixLevel)),
      el("section", { class: "section" }, el("h2", {}, "PERFORM"),
        el("div", { class: "grid", style: "grid-template-columns: repeat(3, 56px)" },
          knob("lineSelect", "Line", { short: (v) => byId.get("lineSelect").items[Math.round(v)] }),
          knob("octave", "Octave"), knob("detuneFine", "Detune"),
          knob("vibratoRate", "Vib Rate"), knob("vibratoDepth", "Vib Depth"), knob("portamentoTime", "Porta Time")),
        el("div", { class: "grid", style: "grid-template-columns: repeat(5, 36px)" },
          toggle("vibratoOn", "Vibrato", { onPress: () => { if (panel.get("vibratoDepth") > 0) panel.set("vibratoOn", panel.get("vibratoOn") > 0.5 ? 0 : 1); } }),
          toggle("portamentoOn", "Porta"), toggle("solo", "Solo"),
          toggle("ring", "Ring", { onPress: () => { panel.set("noise", 0); panel.set("ring", panel.get("ring") > 0.5 ? 0 : 1); } }),
          toggle("noise", "Noise", { onPress: () => { panel.set("ring", 0); panel.set("noise", panel.get("noise") > 0.5 ? 0 : 1); } }))),
      lineSection(1), lineSection(2))),
  keyboard());

$("instrument").append(synth, editor());
// The gradient of the knobs, once for every SVG of the page.
document.body.append(Object.assign(svgEl("svg", { width: 0, height: 0, style: "position:absolute" }), {
  innerHTML: `<defs><radialGradient id="knobgrad" cx="40%" cy="35%" r="70%"><stop offset="0" stop-color="#4a4d57"/><stop offset="1" stop-color="#101114"/></radialGradient></defs>` }));

setInterval(() => { lcd.textContent = panel.lcd().join("\n"); }, 80);
refreshAll();

//==============================================================================
// The keyboard: 49 keys, C2 to C6 (36 to 84), as the panel of the original.

function keyboard() {
  const box = el("div", { class: "keyboard", "aria-label": "Keyboard" });
  const whites = [];
  for (let n = 36; n <= 84; n += 1) if (![1, 3, 6, 8, 10].includes(n % 12)) whites.push(n);
  const width = 100 / whites.length;
  whites.forEach((n) => { const k = el("div", { class: "white" }); k.dataset.note = n; keyEls.set(n, k); box.append(k); });
  for (let n = 36; n <= 84; n += 1) {
    if (![1, 3, 6, 8, 10].includes(n % 12)) continue;
    const left = whites.indexOf(n - 1) + 1;
    const k = el("div", { class: "black" });
    k.dataset.note = n;
    k.style.left = `calc(${left * width}% - ${width * 0.3}% + 6px)`;
    k.style.width = `calc(${width * 0.6}% - 4px)`;
    keyEls.set(n, k);
    box.append(k);
  }
  const down = new Map();
  const press = (n) => { ensureAudio(); midi(0x90 | pageChannel(), n, 100); };
  const release = (n) => midi(0x80 | pageChannel(), n, 0);
  box.addEventListener("pointerdown", (e) => {
    const n = +e.target.dataset.note;
    if (!n) return;
    box.setPointerCapture(e.pointerId);
    down.set(e.pointerId, n);
    press(n);
  });
  box.addEventListener("pointermove", (e) => {
    if (!down.has(e.pointerId)) return;
    const t = document.elementFromPoint(e.clientX, e.clientY);
    const n = t && box.contains(t) ? +t.dataset.note : 0;
    if (n && n !== down.get(e.pointerId)) { release(down.get(e.pointerId)); down.set(e.pointerId, n); press(n); }
  });
  const up = (e) => { if (down.has(e.pointerId)) { release(down.get(e.pointerId)); down.delete(e.pointerId); } };
  box.addEventListener("pointerup", up);
  box.addEventListener("pointercancel", up);
  return box;
}
function showKey(n, on) { keyEls.get(n)?.classList.toggle("down", on); }

const computerKeys = { a: 0, w: 1, s: 2, e: 3, d: 4, f: 5, t: 6, g: 7, y: 8, h: 9, u: 10, j: 11, k: 12 };
const heldComputer = new Map();
window.addEventListener("keydown", (e) => {
  if (e.key === "Escape") { post({ type: "panic" }); keyEls.forEach((k) => k.classList.remove("down")); return; }
  if (e.metaKey || e.ctrlKey || e.altKey || e.repeat || /INPUT|SELECT|TEXTAREA/.test(e.target.tagName)) return;
  const k = e.key.toLowerCase();
  if (k === "z") { octaveShift = Math.max(-2, octaveShift - 1); return; }
  if (k === "x") { octaveShift = Math.min(2, octaveShift + 1); return; }
  if (!(k in computerKeys) || heldComputer.has(k)) return;
  const n = 60 + 12 * octaveShift + computerKeys[k];
  heldComputer.set(k, n);
  ensureAudio();
  midi(0x90 | pageChannel(), n, 100);
});
window.addEventListener("keyup", (e) => {
  const k = e.key.toLowerCase();
  if (heldComputer.has(k)) { midi(0x80 | pageChannel(), heldComputer.get(k), 0); heldComputer.delete(k); }
});

//==============================================================================
// The editor: every step of the six envelopes, and the parameters the
// PERFORM view does not show.

function editor() {
  const envs = [["dco1", "DCO 1"], ["dcw1", "DCW 1"], ["dca1", "DCA 1"], ["dco2", "DCO 2"], ["dcw2", "DCW 2"], ["dca2", "DCA 2"]];
  let current = "dca1";
  const tabs = el("div", { class: "tabs" });
  const curve = svgEl("svg", { width: 520, height: 120, viewBox: "0 0 520 120" });
  const table = el("table");
  const draw = () => {
    [...tabs.children].forEach((b) => b.classList.toggle("sel", b.dataset.env === current));
    table.replaceChildren(
      el("tr", {}, el("th", {}, ""), ...Array.from({ length: 8 }, (_, i) => el("th", {}, String(i + 1)))),
      ...["Rate", "Level"].map((what) => el("tr", {}, el("th", {}, what), ...Array.from({ length: 8 }, (_, i) => {
        const id = `${current}${what}${i + 1}`;
        const input = el("input", { type: "number", min: 0, max: 99, step: 1, value: panel.get(id), "aria-label": byId.get(id).name,
          onchange: () => panel.set(id, +input.value, { touch: true }) });
        watch(id, () => { if (document.activeElement !== input) input.value = panel.get(id); drawCurve(); });
        return el("td", {}, input);
      }))),
      el("tr", {}, el("th", {}, "Sustain"), el("td", { colSpan: 3 }, select(`${current}Sustain`, (v) => (v === 0 ? "none" : `step ${v}`))),
        el("th", {}, "End"), el("td", { colSpan: 3 }, select(`${current}End`, (v) => `step ${v}`))));
    drawCurve();
  };
  const drawCurve = () => {
    curve.replaceChildren();
    const kind = current.slice(0, 3), g = (k) => panel.get(current + k);
    const end = g("End"), sustain = g("Sustain");
    let x = 6, y = kind === "dco" ? 0 : 0;
    const scale = (l) => 110 - (kind === "dco" ? (l < 64 ? l / 16 : (l - 60) * 2) / 78 : l / 99) * 100;
    let d = `M${x} ${scale(0)}`;
    for (let s = 1; s <= end; s += 1) {
      const level = s === end ? 0 : g("Level" + s);
      x += 10 + (99 - g("Rate" + s)) * 0.55;
      d += ` L${x} ${scale(level)}`;
      if (s === sustain && s < end) {
        curve.append(svgEl("circle", { cx: x, cy: scale(level), r: 4, fill: "#e6c14a" }));
        x += 24;
        d += ` L${x} ${scale(level)}`;
      }
      y = level;
    }
    curve.append(svgEl("path", { d, stroke: "#e6c14a", "stroke-width": 2, fill: "none" }));
    curve.append(Object.assign(svgEl("text", { x: 8, y: 14, fill: "#8d93a8", "font-size": 11 }),
      { textContent: `${current.toUpperCase()} — ${kind === "dco" ? "pitch" : kind === "dcw" ? "bend of the wave" : "volume"}, rates as times` }));
  };
  for (const [env, label] of envs) {
    const b = el("button", { textContent: label, onclick: () => { current = env; draw(); } });
    b.dataset.env = env;
    tabs.append(b);
  }
  draw();

  const field = (id, label) => [el("label", {}, label ?? byId.get(id).name), control(id)];
  return el("details", { class: "editor", open: false },
    el("summary", {}, "EDIT — envelopes step by step, detune, vibrato, tuning"),
    el("div", { class: "edit-grid" },
      el("div", { class: "env" }, tabs, curve, table),
      el("div", { class: "fields" },
        ...field("detunePolarity"), ...field("detuneOctave"), ...field("detuneNote"), ...field("detuneFine"),
        ...field("vibratoWave"), ...field("vibratoDelay"), ...field("dca1KeyFollow"), ...field("dca2KeyFollow")),
      el("div", { class: "fields" },
        ...field("masterTune", "Master Tune (cents)"), ...field("keyTranspose", "Key Transpose (st)"),
        ...field("bendRange"), ...field("midiChannel"))));
}

function select(id, text) {
  const p = byId.get(id);
  const s = el("select", { "aria-label": p.name, onchange: () => panel.set(id, +s.value, { touch: true }) });
  for (let v = p.min; v <= p.max; v += 1) s.append(el("option", { value: v, textContent: text ? text(v) : (p.items ? p.items[v] : String(v)) }));
  watch(id, () => { s.value = panel.get(id); });
  return s;
}
function control(id) {
  const p = byId.get(id);
  if (p.kind === "enum") return select(id);
  const input = el("input", { type: "number", min: p.min, max: p.max, step: p.step || 0.01, "aria-label": p.name,
    onchange: () => panel.set(id, +input.value, { touch: true }) });
  watch(id, () => { if (document.activeElement !== input) input.value = panel.get(id); });
  return input;
}

//==============================================================================
// Audio and MIDI buttons.

$("audio").addEventListener("click", ensureAudio);
$("instrument").addEventListener("pointerdown", () => { if (!context) ensureAudio(); }, { capture: true });
$("stop").addEventListener("click", () => { post({ type: "panic" }); keyEls.forEach((k) => k.classList.remove("down")); });

$("midi").addEventListener("click", async () => {
  if (!navigator.requestMIDIAccess) { status("Web MIDI is not available in this browser", true); return; }
  try {
    const access = await navigator.requestMIDIAccess({ sysex: false });
    const bind = () => {
      const names = [];
      for (const input of access.inputs.values()) {
        names.push(input.name);
        input.onmidimessage = ({ data }) => {
          if (data.length < 2 || data[0] >= 0xf0) return;
          ensureAudio();
          midi(data[0], data[1], data[2] ?? 0);
        };
      }
      status(names.length ? `MIDI: ${names.join(", ")}` : "MIDI: no input found");
    };
    access.onstatechange = bind;
    bind();
    $("midi").classList.add("on");
  } catch (e) {
    status(`MIDI refused: ${e.message}`, true);
  }
});
