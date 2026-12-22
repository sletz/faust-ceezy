// CPU cost of the web version in Node: the faust-rs WASM modules (web/dsp,
// make web) hosted by web/ceezy-engine.js, as the AudioWorklet runs them, on
// the workloads of bench/run.py (the same as bench/workload.h).
// Usage: node bench/wasm-bench.mjs workloads.json RUNS
// workloads.json: [{ name, values: {endpointId: value}, events: [[frame, status, d1, d2]], frames }]
// Prints one JSON object per workload, as bench/bench.cpp does.
import { readFileSync } from "node:fs";
import { performance } from "node:perf_hooks";
import { CeezyEngine, blockSize } from "../web/ceezy-engine.js";

const web = new URL("../web/", import.meta.url);
const load = (name) => ({
  module: new WebAssembly.Module(readFileSync(new URL(`dsp/${name}.wasm`, web))),
  json: JSON.parse(readFileSync(new URL(`dsp/${name}.json`, web), "utf8")),
});
const voice = load("voice"), effect = load("effect");
const params = JSON.parse(readFileSync(new URL("ceezy-params.json", web), "utf8"));
const key = (path) => path.split("/").slice(2).join("/");

const [specFile, runsArg] = process.argv.slice(2);
const workloads = JSON.parse(readFileSync(specFile, "utf8"));
const runs = Number(runsArg ?? 5), rate = 48000, hostBlock = 512;
const left = new Float32Array(blockSize), right = new Float32Array(blockSize);

for (const w of workloads) {
  let best = Infinity, rms = 0;
  for (let run = 0; run < runs; run += 1) {
    const engine = new CeezyEngine(voice, effect, rate);
    for (const p of params) engine.set(key(p.path), w.values[p.id] ?? p.init);
    let next = 0, sum = 0;
    const start = performance.now();
    for (let t = 0; t < w.frames; t += hostBlock) {
      while (next < w.events.length && w.events[next][0] <= t) {
        const [, status, d1, d2] = w.events[next++];
        engine.midi(status, d1, d2);
      }
      const end = Math.min(w.frames, t + hostBlock);
      for (let pos = t; pos < end; pos += blockSize) {
        const n = Math.min(blockSize, end - pos);
        engine.compute(n, left, right);
        for (let i = 0; i < n; i += 1) sum += left[i] * left[i];
      }
    }
    best = Math.min(best, (performance.now() - start) / 1000);
    rms = Math.sqrt(sum / w.frames);
  }
  const seconds = w.frames / rate;
  console.log(JSON.stringify({ engine: "faustrs-wasm", workload: w.name, ns_per_frame: best / w.frames * 1e9,
    core_percent: 100 * best / seconds, rms }));
}
