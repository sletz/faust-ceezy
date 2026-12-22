// The Ceezy polyphonic host: 8 Faust voices (dsp/ceezy.dsp) and the output
// stage (dsp/effect.dsp), driven by raw MIDI messages. No browser
// dependency: it runs in the AudioWorklet (ceezy-processor.js), in Node
// (tests/render-web.mjs), and juce/Source/CeezyEngine.h is the same in C++.
//
// What the Cmajor processor does around its voices (reference/ceezy/patch/
// Ceezy.cmajor), which a Faust voice cannot do, is done here as it does it:
// - handle(): the MIDI channel, note on and off, the pitch wheel, all notes off;
// - noteOn(): eight voices, four with two lines; a free voice, else the one
//   that started first; in solo (Solo or Tone Mix) one voice and the keys
//   held, the last one sounding;
// - start(): a voice that still sounds is damped first (`damp`), and starts
//   its note on the frame after its volume is done (`damped` output), or
//   glides to it in solo with the portamento (a new `key`, gate held);
// - begin(): `glides` says whether the note glides from the voice's previous
//   one; the gate moves to another positive value, a new note for the voice
//   even when its gate was held.
// Not done here: Cmajor's vibrato and noise are one for the processor; each
// Faust voice has its own (README, known differences).
import { FaustWasmDsp } from "./faust-wasm-dsp.js";

export const blockSize = 128;

const numVoices = 8, maxHeld = 8;

export class CeezyEngine {
  /**
   * @param {{module: WebAssembly.Module, json: Object}} voice compiled dsp/ceezy.dsp
   * @param {{module: WebAssembly.Module, json: Object}} effect compiled dsp/effect.dsp
   * @param {number} sampleRate
   */
  constructor(voice, effect, sampleRate) {
    this.effect = new FaustWasmDsp(effect, sampleRate, blockSize);
    this.voices = [];
    for (let i = 0; i < numVoices; i += 1) {
      this.voices.push({
        dsp: new FaustWasmDsp(voice, sampleRate, blockSize),
        active: false, held: false, waits: false,
        note: 0, nextNote: 0, nextGlides: false, age: 0,
        gate: 0,   // the gate written to the voice
        seen: 0,   // the gate the voice last rendered with
      });
    }
    this.heldNotes = [];
    this.clock = 0;
    this.controls = new Map();
    this.wheel = 0;
  }

  /** Sets a control by its Faust key (the address without the DSP name, e.g. "Line_Select"). */
  set(key, value) {
    this.controls.set(key, value);
    this.effect.set(key, value);
    for (const v of this.voices) v.dsp.set(key, value);
  }

  get(key, fallback = 0) {
    return this.controls.get(key) ?? fallback;
  }

  isMono() { return this.get("Solo") > 0.5 || this.get("Tone_Mix") > 0.5; }
  hasTwoLines() { return this.get("Line_Select") > 1.5; }
  powered() { return this.get("Power", 1) > 0.5; }

  /** handle(): a MIDI message as bytes [status, data1, data2]. */
  midi(status, d1 = 0, d2 = 0) {
    if (status >= 0xf0) return;
    const channel = (status & 0x0f) + 1, kind = status & 0xf0;
    if (channel !== Math.round(this.get("MIDI_Channel", 1))) return;
    if (kind === 0x90 && d2 > 0) this.noteOn(d1);
    else if (kind === 0x80 || kind === 0x90) this.noteOff(d1);
    else if (kind === 0xe0) {
      this.wheel = (((d2 << 7) | d1) - 8192) / 8192;
      for (const v of this.voices) v.dsp.set("Pitch_Wheel", this.wheel);
    } else if (kind === 0xb0 && (d1 === 123 || d1 === 120)) this.allNotesOff();
  }

  allNotesOff() {
    this.heldNotes.length = 0;
    for (const v of this.voices) if (v.held || v.waits) this.stop(v);
  }

  /** All notes off and silence at once (Escape / "Stop"): not a MIDI message of the patch. */
  panic() {
    this.heldNotes.length = 0;
    for (const v of this.voices) {
      v.dsp.exports.instanceClear(0);
      Object.assign(v, { active: false, held: false, waits: false, gate: 0, seen: 0 });
      v.dsp.set("gate", 0);
      v.dsp.set("damp", 0);
    }
    this.effect.exports.instanceClear(0);
  }

  noteOn(note) {
    if (this.isMono()) {
      if (this.heldNotes.length < maxHeld) this.heldNotes.push(note);
      this.start(this.voices[0], note, this.heldNotes.length > 1);
      return;
    }
    // Eight lines to play with: a free voice, or else the one that started first
    const limit = this.hasTwoLines() ? numVoices / 2 : numVoices;
    let chosen = 0;
    for (let i = 0; i < limit; i += 1) {
      if (!this.voices[i].active) { chosen = i; break; }
      if (this.voices[i].age < this.voices[chosen].age) chosen = i;
    }
    this.start(this.voices[chosen], note, true);
  }

  noteOff(note) {
    if (this.isMono()) {
      this.heldNotes = this.heldNotes.filter((n) => n !== note);
      const v = this.voices[0];
      if ((v.waits ? v.nextNote : v.note) !== note || !(v.held || v.waits)) return;
      // The key held before sounds again
      if (this.heldNotes.length > 0) this.start(v, this.heldNotes[this.heldNotes.length - 1], true);
      else this.stop(v);
      return;
    }
    for (const v of this.voices)
      if (v.waits ? v.nextNote === note : (v.held && v.note === note)) this.stop(v);
  }

  start(v, note, glides) {
    if (v.waits) {
      v.nextNote = note;
      v.nextGlides = glides;
    } else if (!v.active) {
      this.begin(v, note, glides);
    } else if (this.isMono() && glides && this.get("Portamento_On") > 0.5 && v.held) {
      // glideTo(): the voice sees its key change with the gate held
      v.note = note;
      v.dsp.set("key", note);
    } else if (v.gate !== v.seen && v.gate > 0) {
      // A note begun on this frame and damped on the same frame: Cmajor damps
      // it at once (its volume is still 0) and begins the new one after the
      // frame; the voice cannot see both edges in one frame, so it begins
      // the new note instead.
      this.begin(v, note, glides);
    } else {
      v.waits = true;
      v.held = false;
      v.nextNote = note;
      v.nextGlides = glides;
      v.gate = 0;
      v.dsp.set("gate", 0);
      v.dsp.set("damp", 1);
    }
  }

  begin(v, note, glides) {
    v.note = note;
    v.active = true;
    v.held = true;
    v.waits = false;
    v.age = ++this.clock;
    v.dsp.set("key", note);
    v.dsp.set("glides", glides ? 1 : 0);
    v.dsp.set("damp", 0);
    v.gate = v.seen === 1 ? 2 : 1;
    v.dsp.set("gate", v.gate);
  }

  stop(v) {
    v.held = false;
    // The note it was damped for never starts
    if (v.waits) { v.waits = false; return; }
    v.gate = 0;
    v.dsp.set("gate", 0);
  }

  /** Renders `frames` (≤ blockSize) into left/right; returns { active, peak }. */
  compute(frames, left, right) {
    const mix = this.effect.input(0);
    mix.fill(0, 0, frames);
    let active = 0;
    if (!this.powered()) {
      // main(): with the power off, no voice plays and no key is held
      this.heldNotes.length = 0;
      for (const v of this.voices) {
        if (v.held || v.waits || v.gate) { v.gate = 0; v.dsp.set("gate", 0); v.dsp.set("damp", 0); }
        Object.assign(v, { active: false, held: false, waits: false });
      }
    } else {
      for (const v of this.voices) {
        // An inactive voice is not rendered, as in Cmajor: its state does not move
        if (!v.active && !v.waits) continue;
        let done = 0;
        // A damped voice renders frame by frame until it can start its note
        while (v.waits && done < frames) {
          v.dsp.compute(1);
          v.seen = v.gate;
          mix[done] += v.dsp.output(0)[0];
          v.active = v.dsp.output(1)[0] > 0;
          done += 1;
          if (v.dsp.output(2)[0] > 0 || !v.active) this.begin(v, v.nextNote, v.nextGlides);
        }
        if (done < frames) {
          v.dsp.compute(frames - done);
          v.seen = v.gate;
          const out = v.dsp.output(0);
          for (let i = 0; i < frames - done; i += 1) mix[done + i] += out[i];
          v.active = v.dsp.output(1)[frames - done - 1] > 0;
        }
        if (v.active) active += 1;
      }
    }
    this.effect.compute(frames);
    const l = this.effect.output(0), r = this.effect.output(1);
    let peak = 0;
    for (let i = 0; i < frames; i += 1) {
      left[i] = l[i];
      right[i] = r[i];
      peak = Math.max(peak, Math.abs(l[i]));
    }
    return { active, peak };
  }
}
