// Renders a case with the web engine (web/ceezy-engine.js + the faust-rs WASM
// modules of web/dsp), in Node, for tests/web_parity.py.
// Usage: node tests/render-web.mjs case.json out.f32
// case.json: { values: {endpointId: value}, events: [[frame, status, data1, data2]
//              or [frame, endpointId, value]], frames, sampleRate }. Events apply
// at the start of their frame, as the Cmajor processor handles the messages of
// a frame before rendering it; the second kind sets a parameter of the panel.
import { readFileSync, writeFileSync } from "node:fs";
import { CeezyEngine, blockSize } from "../web/ceezy-engine.js";

const web = new URL("../web/", import.meta.url);
const load = (name) => ({
  module: new WebAssembly.Module(readFileSync(new URL(`dsp/${name}.wasm`, web))),
  json: JSON.parse(readFileSync(new URL(`dsp/${name}.json`, web), "utf8")),
});

const [caseFile, outFile] = process.argv.slice(2);
const spec = JSON.parse(readFileSync(caseFile, "utf8"));
const params = JSON.parse(readFileSync(new URL("ceezy-params.json", web), "utf8"));

const engine = new CeezyEngine(load("voice"), load("effect"), spec.sampleRate);
const key = (path) => path.split("/").slice(2).join("/");
for (const p of params) engine.set(key(p.path), spec.values[p.id] ?? p.init);
const keyOf = new Map(params.map((p) => [p.id, key(p.path)]));

const events = [...spec.events].sort((a, b) => a[0] - b[0]);
const out = new Float32Array(spec.frames * 2);
const left = new Float32Array(blockSize), right = new Float32Array(blockSize);
let next = 0;
for (let t = 0; t < spec.frames;) {
  while (next < events.length && events[next][0] <= t) {
    const [, status, d1, d2] = events[next++];
    if (typeof status === "string") engine.set(keyOf.get(status), d1);
    else engine.midi(status, d1, d2);
  }
  const until = next < events.length ? events[next][0] : spec.frames;
  const frames = Math.min(blockSize, spec.frames - t, until - t);
  engine.compute(frames, left, right);
  for (let i = 0; i < frames; i += 1) {
    out[2 * (t + i)] = left[i];
    out[2 * (t + i) + 1] = right[i];
  }
  t += frames;
}
writeFileSync(outFile, Buffer.from(out.buffer));
