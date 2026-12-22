// The panel of Ceezy without its drawing: the parameter values, the three
// memories of sixteen tones, the display, Tone Mix. What it does follows the
// panel of the original (reference/ceezy/source/CeezyPanel.cpp): recall(),
// write, makeAdsr(), programChanged(), the tone mix level. app.js draws it and
// sends the values to the engine; nothing here depends on the browser.

/** The parameters a memory keeps (CeezyPanel::getToneParameterIDs()). */
export function toneParameterIds() {
  const ids = ["lineSelect", "octave", "ring", "noise", "detunePolarity", "detuneOctave", "detuneNote",
    "detuneFine", "vibratoWave", "vibratoDelay", "vibratoRate", "vibratoDepth"];
  for (const line of [1, 2]) {
    ids.push(`dco${line}WaveFirst`, `dco${line}WaveSecond`, `dcw${line}KeyFollow`, `dca${line}KeyFollow`,
      `line${line}Level`, `line${line}Multiple`);
    for (const env of ["dco", "dcw", "dca"]) {
      for (let s = 1; s <= 8; s += 1) ids.push(`${env}${line}Rate${s}`);
      for (let s = 1; s <= 8; s += 1) ids.push(`${env}${line}Level${s}`);
      ids.push(`${env}${line}Sustain`, `${env}${line}End`);
    }
  }
  return ids;
}

export const bankNames = ["PRESET", "INTERNAL", "CARTRIDGE"];

export class Panel {
  /**
   * @param {Array<Object>} params web/ceezy-params.json
   * @param {Array<Object>} tones presets/tones.json (the preset and internal memories)
   */
  constructor(params, tones) {
    this.params = new Map(params.map((p) => [p.id, p]));
    this.toneIds = toneParameterIds();
    this.values = new Map(params.map((p) => [p.id, p.init]));
    const initial = Object.fromEntries(this.toneIds.map((id) => [id, this.params.get(id).init]));
    const bank = (name) => tones.filter((t) => t.bank === name).map((t) => ({ name: t.name, values: { ...t.values } }));
    this.memories = [bank("preset"), bank("internal"),
      Array.from({ length: 16 }, () => ({ name: "INITIAL TONE", values: { ...initial } }))];
    this.bank = 0;
    this.tone = 0;
    this.edited = false;
    this.mixBank = 0;
    this.mixTone = 4;
    this.mixLevel = 9;
    this.touched = null;      // { id, until } — the parameter the display shows
    this.message = null;      // { text, until }
    this.listeners = [];
  }

  onChange(f) { this.listeners.push(f); }
  emit(id, value) { for (const f of this.listeners) f(id, value); }

  get(id) { return this.values.get(id); }

  /** Sets a parameter, within its range and on its steps; `touch` shows it on the display. */
  set(id, value, { touch = false } = {}) {
    const p = this.params.get(id);
    if (!p) return;
    let v = Math.min(p.max, Math.max(p.min, Number(value)));
    if (p.step > 0) v = p.min + Math.round((v - p.min) / p.step) * p.step;
    if (touch) this.touched = { id, until: Date.now() + 1500 };
    if (this.values.get(id) === v) return;
    this.values.set(id, v);
    if (this.toneIds.includes(id)) this.edited = true;
    this.emit(id, v);
  }

  /** CeezyPanel::recall(): a tone from a memory, its vibrato switched on when it has one. */
  recall(bank = this.bank, tone = this.tone) {
    this.bank = bank;
    this.tone = tone;
    const values = this.memories[bank][tone].values;
    for (const id of this.toneIds) this.set(id, values[id]);
    this.set("vibratoOn", this.get("vibratoDepth") > 0 ? 1 : 0);
    this.edited = false;
    this.touched = null;
  }

  /** The tone as it is now, as a memory keeps it. */
  capture() {
    return Object.fromEntries(this.toneIds.map((id) => [id, this.get(id)]));
  }

  /** WRITE: the internal memory and the cartridge keep the tone as it is; the presets cannot be written. */
  write(bank = this.bank, tone = this.tone) {
    if (bank === 0) { this.say("PRESETS ARE READ ONLY"); return false; }
    const old = this.memories[bank][tone];
    this.memories[bank][tone] = { name: old.name === "INITIAL TONE" ? `TONE ${bank === 1 ? "I" : "C"}${tone + 1}` : old.name,
      values: this.capture() };
    this.bank = bank;
    this.tone = tone;
    this.edited = false;
    this.say(`WRITTEN TO ${bankNames[bank].slice(0, 5)} ${tone + 1}`);
    return true;
  }

  rename(name) {
    if (this.bank === 0) return;
    this.memories[this.bank][this.tone].name = name.toUpperCase().slice(0, 16);
  }

  /** CeezyPanel::programChanged(): 0 to 15 the presets, 16 to 31 the internal memory, 32 to 47 the cartridge. */
  programChange(program) {
    if (this.get("power") < 0.5 || program < 0 || program >= 48) return;
    this.recall(Math.floor(program / 16), program % 16);
  }

  say(text) { this.message = { text, until: Date.now() + 1500 }; }

  /** The volume of the second tone against the first (CeezyPanel::getMixLevel()). */
  mixGain() { return Math.pow(2, -0.407 * (9 - this.mixLevel)); }

  mixValues() { return this.memories[this.mixBank][this.mixTone].values; }

  /**
   * CeezyPanel::makeAdsr(): a slider of an envelope that is moved makes it the
   * attack (rate 1), the decay (rate 2), the sustain (level 2) and the release
   * (rate 3) the four sliders are, as near to what it was as these get.
   */
  makeAdsr(env, heldId) {
    const g = (k) => this.get(env + k);
    const end = g("End"), sustain = g("Sustain");
    if (sustain === 2 && end === 3) return;
    const holds = sustain > 0 && sustain < end;
    const level = holds ? g("Level" + sustain) : end > 2 ? g("Level2") : 0;
    const release = g("Rate" + (holds ? sustain + 1 : end));
    if (heldId !== env + "Level2") this.set(env + "Level2", level);
    if (heldId !== env + "Rate3") this.set(env + "Rate3", release);
    this.set(env + "End", 3);
    this.set(env + "Sustain", 2);
  }

  /** The two lines of the 16-character display. */
  lcd() {
    const now = Date.now();
    const pad = (s) => s.slice(0, 16).padEnd(16);
    const center = (s) => pad(" ".repeat(Math.max(0, Math.floor((16 - s.length) / 2))) + s);
    if (this.get("power") < 0.5) return [pad(""), pad("")];
    if (this.message && now < this.message.until) return [center(this.message.text), center(this.toneLabel())];
    if (this.touched && now < this.touched.until) {
      const p = this.params.get(this.touched.id);
      return [center(p.name.toUpperCase()), center(this.valueText(p))];
    }
    if (this.get("toneMix") > 0.5)
      return [pad(`TONE MIX LEVEL=${this.mixLevel}`),
        pad(`${bankNames[this.mixBank].slice(0, 6)} NO.${String(this.mixTone + 1).padStart(2)}`)];
    return [center(this.memories[this.bank][this.tone].name + (this.edited ? "*" : "")), center(this.toneLabel())];
  }

  toneLabel() {
    return `${bankNames[this.bank]} NO.${String(this.tone + 1).padStart(2)}`;
  }

  valueText(p, value = this.get(p.id)) {
    if (p.kind === "bool") return value > 0.5 ? "ON" : "OFF";
    if (p.kind === "enum") return String(p.items[Math.round(value)]).toUpperCase();
    if (p.id === "pitchBend" || p.id === "volume") return `${Math.round(value * 99)}`;
    return `${Math.round(value)}${p.unit === "cents" ? " CENTS" : ""}`;
  }

  /** What the page keeps between visits. */
  save() {
    return { values: Object.fromEntries(this.values), bank: this.bank, tone: this.tone, edited: this.edited,
      internal: this.memories[1], cartridge: this.memories[2],
      mix: { bank: this.mixBank, tone: this.mixTone, level: this.mixLevel } };
  }

  load(state) {
    if (!state) return;
    if (Array.isArray(state.internal) && state.internal.length === 16) this.memories[1] = state.internal;
    if (Array.isArray(state.cartridge) && state.cartridge.length === 16) this.memories[2] = state.cartridge;
    this.bank = state.bank ?? 0;
    this.tone = state.tone ?? 0;
    for (const [id, v] of Object.entries(state.values ?? {})) this.set(id, v);
    this.edited = !!state.edited;
    if (state.mix) Object.assign(this, { mixBank: state.mix.bank, mixTone: state.mix.tone, mixLevel: state.mix.level });
  }
}
