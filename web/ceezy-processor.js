// AudioWorklet side: runs the Ceezy engine, and a second one for Tone Mix,
// which plays a second tone with the same notes, as the plugin of the
// original does (reference/ceezy/source/CeezyPlugin.cpp, mixEngine). The
// page sends MIDI messages and control values; see app.js.
import { CeezyEngine, blockSize } from "./ceezy-engine.js";

class CeezyProcessor extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const { voice, effect, controls, mixControls } = options.processorOptions;
    try {
      this.engine = new CeezyEngine(voice, effect, sampleRate);
      this.mixEngine = new CeezyEngine(voice, effect, sampleRate);
      for (const [key, value] of controls) this.engine.set(key, value);
      for (const [key, value] of mixControls) this.mixEngine.set(key, value);
    } catch (e) {
      this.port.postMessage({ type: "error", message: String(e?.message ?? e) });
      throw e;
    }
    this.mixing = false;
    this.mixLeft = new Float32Array(blockSize);
    this.mixRight = new Float32Array(blockSize);
    this.busy = this.frames = this.peak = this.active = 0;
    this.port.onmessage = ({ data: m }) => {
      if (m.type === "midi") {
        this.engine.midi(m.status, m.d1, m.d2);
        // The second tone gets the messages only while it plays (CeezyPlugin::processBlock)
        if (this.mixing) this.mixEngine.midi(m.status, m.d1, m.d2);
      } else if (m.type === "control") this.engine.set(m.key, m.value);
      else if (m.type === "mixControl") this.mixEngine.set(m.key, m.value);
      else if (m.type === "mixing") this.mixing = m.on;
      else if (m.type === "panic") { this.engine.panic(); this.mixEngine.panic(); }
    };
    this.port.postMessage({ type: "ready" });
  }

  process(_inputs, outputs) {
    const [left, right] = outputs[0];
    if (!left) return true;
    const start = globalThis.performance?.now?.() ?? Date.now();
    for (let offset = 0; offset < left.length; offset += blockSize) {
      const frames = Math.min(blockSize, left.length - offset);
      const l = left.subarray(offset), r = (right ?? left).subarray(offset);
      const stats = this.engine.compute(frames, l, r);
      let active = stats.active, peak = stats.peak;
      if (this.mixing) {
        const mix = this.mixEngine.compute(frames, this.mixLeft, this.mixRight);
        for (let i = 0; i < frames; i += 1) {
          l[i] += this.mixLeft[i];
          if (right) r[i] += this.mixRight[i];
          peak = Math.max(peak, Math.abs(l[i]));
        }
        active += mix.active;
      }
      this.peak = Math.max(this.peak, peak);
      this.active = Math.max(this.active, active);
    }
    this.busy += (globalThis.performance?.now?.() ?? Date.now()) - start;
    this.frames += left.length;
    // About four reports a second: load = compute time / audio time.
    if (this.frames >= sampleRate / 4) {
      this.port.postMessage({ type: "stats", active: this.active, peak: this.peak,
        load: (100 * this.busy) / ((1000 * this.frames) / sampleRate) });
      this.busy = this.frames = this.peak = this.active = 0;
    }
    return true;
  }
}

registerProcessor("ceezy", CeezyProcessor);
