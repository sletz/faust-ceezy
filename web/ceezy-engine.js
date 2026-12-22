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
// - vibrato() and noiseState: the processor's vibrato and random state, one
//   for all the voices. The engine keeps them frame by frame and hands them
//   to the voices: the vibrato to a voice that begins, and to every voice
//   that plays when a key alone starts it again (`vibrato phase`, `vibrato
//   wait`, `sync`), the random state before its next draw to a voice that
//   draws in the block, with the number of voices that draw in turn
//   (`noise seed hi/lo`, `noise stride`, `noise sync`);
// - followCount: the frames to the next retarget(), every 32 frames, when the
//   envelopes of the held keys take the panel; handed to a voice that begins
//   with the vibrato (`follow count`).
import { FaustWasmDsp } from "./faust-wasm-dsp.js";

export const blockSize = 128;

const numVoices = 8, maxHeld = 8;
const f32 = Math.fround;
// What rendering changes in the engine's record of a voice (renderFrom())
const savedFields = ["active", "held", "waits", "note", "nextNote", "nextGlides", "age", "gate", "seen",
  "noiseSync", "sync"];

// scaleOf(): 0 to 15 as they are, then sixteen steps to every doubling.
function scaleOf(panel) {
  const steps = Math.trunc(f32(panel + 0.5));
  return steps < 16 ? steps : ((17 + (steps & 15)) << ((steps >> 4) - 1)) - 1;
}

// noiseState = (noiseState * 1103515245 + 12345) & 0x7fffffff, in 32 bits.
const nextNoise = (x) => (Math.imul(x, 1103515245) + 12345) & 0x7fffffff;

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
        noiseCount: 0,  // Voice.noiseCount: frames to its next draw
        noiseSync: 0,   // toggled to hand the voice a random state
        sync: 0,        // toggled to hand the voice the vibrato and the follow count
        sounds: new Float32Array(blockSize),  // its `active` output, frame by frame
        begins: new Uint8Array(blockSize),    // frames where it began a note
      });
      const v = this.voices[i];
      v.saved = { state: new Uint8Array(Number(voice.json.size)), fields: {} };
    }
    this.heldNotes = [];
    this.clock = 0;
    this.controls = new Map();
    this.wheel = 0;
    this.rate = f32(sampleRate);
    // The processor's vibrato (lfoPhase, lfoWait) before each frame of the block
    this.lfoPhase = new Float32Array(blockSize + 1);
    this.lfoWait = new Int32Array(blockSize + 1);
    // main()'s followCount before each frame of the block
    this.follow = new Int32Array(blockSize + 1);
    this.frame = 0;  // the frame of the block where a voice begins
    this.noiseState = 12345;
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
      Object.assign(v, { active: false, held: false, waits: false, gate: 0, seen: 0, noiseCount: 0 });
      v.dsp.set("gate", 0);
      v.dsp.set("damp", 0);
    }
    this.effect.exports.instanceClear(0);
  }

  noteOn(note) {
    // The vibrato is one for every voice: it starts again with a key that is alone
    if (!this.voices.some((v) => v.held || v.waits)) {
      this.lfoPhase[0] = 0;
      this.lfoWait[0] = Math.trunc(f32(f32(scaleOf(this.get("Vibrato_Delay")) * f32(0.0081912)) * this.rate));
      for (const v of this.voices) if (v.active) this.syncProcessor(v);
    }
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
    this.syncProcessor(v);
    v.gate = v.seen === 1 ? 2 : 1;
    v.dsp.set("gate", v.gate);
  }

  /**
   * Renders the voices that play over frames [start, end) of the block into
   * mix, with the random state they draw in turn (noiseDraws()). A voice
   * that falls silent stops drawing, and the others draw in another order
   * from there: the frames are rendered again up to that one, which the
   * noise does not move (the volume envelopes decide), and from it on as
   * another block. Returns the number of voices that sound at the end.
   */
  renderFrom(start, end, mix) {
    const playing = this.voices.filter((v) => v.active || v.waits);
    for (const v of playing) {
      v.dsp.save(v.saved.state);
      for (const f of savedFields) v.saved.fields[f] = v[f];
    }
    const clock = this.clock;
    let draws = this.noiseDraws(end - start, playing);
    let active = this.renderVoices(start, end, mix, playing, draws);
    // The first frame that a voice does not render: it fell silent on the one before
    let stop = end;
    for (const v of playing)
      for (let i = start + 1; i < stop; i += 1)
        if (!(v.sounds[i - 1] > 0 || v.begins[i] > 0)) { stop = i; break; }
    if (stop < end) {
      for (const v of playing) {
        v.dsp.restore(v.saved.state);
        Object.assign(v, v.saved.fields);
      }
      this.clock = clock;
      mix.fill(0, start, end);
      draws = this.noiseDraws(stop - start, playing);
      this.renderVoices(start, stop, mix, playing, draws);
    }
    this.noiseState = draws.state;
    playing.forEach((v, k) => { v.noiseCount = draws.counts[k]; });
    if (stop < end) active = this.renderFrom(stop, end, mix);
    return active;
  }

  /** Renders `playing` over frames [start, end) of the block, given their draws. */
  renderVoices(start, end, mix, playing, draws) {
    let active = 0;
    playing.forEach((v, k) => {
      v.dsp.set("noise_stride", playing.length);
      if (draws.seeds[k] < 0) return;
      v.noiseSync ^= 1;
      v.dsp.set("noise_seed_hi", draws.seeds[k] >>> 16);
      v.dsp.set("noise_seed_lo", draws.seeds[k] & 0xffff);
      v.dsp.set("noise_sync", v.noiseSync);
    });
    for (const v of playing) {
      let done = start;
      v.begins.fill(0, start, end);
      // A damped voice renders frame by frame until it can start its note
      while (v.waits && done < end) {
        v.dsp.compute(1);
        v.seen = v.gate;
        mix[done] += v.dsp.output(0)[0];
        v.sounds[done] = v.dsp.output(1)[0];
        v.active = v.sounds[done] > 0;
        done += 1;
        if (v.dsp.output(2)[0] > 0 || !v.active) {
          this.frame = done;
          this.begin(v, v.nextNote, v.nextGlides);
          this.frame = 0;
          if (done < end) v.begins[done] = 1;
        }
      }
      if (done < end) {
        v.dsp.compute(end - done);
        v.seen = v.gate;
        const out = v.dsp.output(0), sounds = v.dsp.output(1);
        for (let i = 0; i < end - done; i += 1) {
          mix[done + i] += out[i];
          v.sounds[done + i] = sounds[i];
        }
        v.active = sounds[end - done - 1] > 0;
      }
      if (v.active) active += 1;
    }
    return active;
  }

  /** The processor's vibrato and follow count before the frame `this.frame` of the block, to a voice. */
  syncProcessor(v) {
    v.sync ^= 1;
    v.dsp.set("vibrato_phase", this.lfoPhase[this.frame]);
    v.dsp.set("vibrato_wait", this.lfoWait[this.frame]);
    v.dsp.set("follow_count", this.follow[this.frame]);
    v.dsp.set("sync", v.sync);
  }

  stop(v) {
    v.held = false;
    // The note it was damped for never starts
    if (v.waits) { v.waits = false; return; }
    v.gate = 0;
    v.dsp.set("gate", 0);
  }

  /** main(): the processor's vibrato (vibrato()) and follow count before each frame of the block. */
  processorFrames(frames) {
    const p = this.lfoPhase, w = this.lfoWait, c = this.follow;
    const step = f32(f32(f32(0.05961) * scaleOf(this.get("Vibrato_Rate") + 1)) / this.rate);
    for (let i = 0; i < frames; i += 1) {
      c[i + 1] = c[i] - 1 <= 0 ? 32 : c[i] - 1;
      p[i + 1] = p[i];
      w[i + 1] = w[i];
      if (w[i] > 0) { w[i + 1] = w[i] - 1; continue; }
      let q = f32(p[i] + step);
      if (q >= 1) q = f32(q - 1);
      p[i + 1] = q;
    }
  }

  /**
   * The draws of the processor's random state in `frames` frames where
   * `playing` all render: render() of each, in their order, every
   * max(1, SR / 5000) frames of its own. Returns the state after them, the
   * count of every voice, and for each voice its first draw's state.
   */
  noiseDraws(frames, playing) {
    const every = Math.max(1, Math.trunc(f32(this.rate / 5000)));
    let state = this.noiseState;
    const counts = playing.map((v) => v.noiseCount), seeds = playing.map(() => -1);
    for (let i = 0; i < frames; i += 1) {
      playing.forEach((v, k) => {
        counts[k] -= 1;
        if (counts[k] > 0) return;
        counts[k] = every;
        if (seeds[k] < 0) seeds[k] = state;
        state = nextNoise(state);
      });
    }
    return { state, counts, seeds };
  }

  /** Renders `frames` (≤ blockSize) into left/right; returns { active, peak }. */
  compute(frames, left, right) {
    const mix = this.effect.input(0);
    mix.fill(0, 0, frames);
    let active = 0;
    if (!this.powered()) {
      // main(): with the power off, no voice plays and no key is held
      this.lfoPhase.fill(this.lfoPhase[0]);
      this.lfoWait.fill(this.lfoWait[0]);
      this.follow.fill(this.follow[0]);
      this.heldNotes.length = 0;
      for (const v of this.voices) {
        if (v.held || v.waits || v.gate) { v.gate = 0; v.dsp.set("gate", 0); v.dsp.set("damp", 0); }
        Object.assign(v, { active: false, held: false, waits: false });
      }
    } else {
      this.processorFrames(frames);
      active = this.renderFrom(0, frames, mix);
    }
    this.lfoPhase[0] = this.lfoPhase[frames];
    this.lfoWait[0] = this.lfoWait[frames];
    this.follow[0] = this.follow[frames];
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
