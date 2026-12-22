# CPU cost: the Cmajor ceezy vs its Faust port

Measured on an Apple M5, macOS 26.7.4, Apple clang 21.0.0, Cmajor 1.0.3415,
Faust 2.98.3, faust-rs and faustprobe 0.9.9 (b0081b7a), Node 22.23.3, on
2026-12-22. Single thread, single precision, 48 kHz, 512-frame blocks, 30 s
of audio per run, best of 5 runs. Figures are **ns of computation per output
frame** (and % of one core in real time). Reproduce with `make bench`
(`bench/run.py`; the raw rows in `test-results/bench.json`).

## Engines

| Label | What runs |
| --- | --- |
| `cmajor-cpp` | `cmaj generate --target=cpp` of the original patch (`reference/ceezy/patch`), its own 8 voices |
| `faust-cpp` | `faust -lang cpp` of `dsp/ceezy.dsp` and `dsp/effect.dsp`, hosted by `juce/Source/CeezyEngine.h` (the JUCE plugin's engine, which allocates the voices as Cmajor does) |
| `faustrs-cpp` | the same with `faust-rs -lang cpp`: the C++ the JUCE plugin compiles |
| `cmajor-jit` | `cmaj render` (LLVM JIT); cost = render(31 s) − render(1 s), so compilation and start-up cancel out (WAV writing remains) |
| `faustrs-cranelift` | faustprobe of faust-rs, Cranelift JIT at its default level (0), its `--time` compute figure; the Faust `mydsp_poly` host (`--nvoices 8 --effect`) |
| `faustrs-wasm` | the WebAssembly modules of faust-rs (`make web`) hosted by `web/ceezy-engine.js` in Node, as the page's AudioWorklet runs them (`bench/wasm-bench.mjs`) |

The faustprobe on this machine has no LLVM engine, so there is no
`faustrs-llvm` row (`bench/run.py` adds it when the build has one).

The C++ rows share one harness (`bench/bench.cpp`), compiled with
`clang++ -std=c++17 -O3` (no fast-math, no `-march=native`). The C++ of
`cmaj generate` does not apply the init annotations of the patch's endpoints
(a host does), so the harness sets all 144 parameters on every engine: the
default, the tone, and the vibrato on when the tone has one
(`bench/gen_bench.py`).

**Same sound.** Every C++ and WASM row prints the RMS of its output, and
they agree to the six digits printed: 0.210364 (8-voices), 0.203501
(4-voices-2-lines), 0.016811 (bass-line), 0 (idle), for Cmajor, both Faust
C++ builds and the WASM engine. The engines compute the same thing, as the
parity tests say sample by sample.

## Workloads

- **8-voices** — 8 notes held for the whole run on *FLUTE*, a one-line tone
  that sustains: every voice computes on every sample, the per-voice cost.
- **4-voices-2-lines** — 4 notes held on *STRING SECTION* (1+1′, sustains):
  four voices of two lines, all the patch can play with two lines.
- **bass-line** — 4 notes per second, 200 ms each, on *RESO BASS*: mostly 1–2
  voices.
- **idle** — no notes.

## Results

| engine | 8-voices | 4-voices-2-lines | bass-line | idle |
| --- | --- | --- | --- | --- |
| cmajor-cpp | 252 (1.21 %) | 196 (0.94 %) | 31 (0.15 %) | 7 (0.03 %) |
| faust-cpp | 390 (1.87 %) | 239 (1.15 %) | 55 (0.27 %) | 4 (0.02 %) |
| faustrs-cpp | 403 (1.94 %) | 231 (1.11 %) | 57 (0.27 %) | 4 (0.02 %) |
| cmajor-jit | 204 (0.98 %) | 182 (0.87 %) | 30 (0.15 %) | 15 (0.07 %) |
| faustrs-cranelift | 1382 (6.63 %) | 743 (3.57 %) | 241 (1.16 %) | 8 (0.04 %) |
| faustrs-wasm | 2176 (10.44 %) | 1210 (5.81 %) | 309 (1.48 %) | 8 (0.04 %) |

Run-to-run spread on this machine is a few percent; read differences under
~10 % as ties. The idle row of `cmajor-jit` is the difference of two renders
of a few milliseconds each, mostly start-up noise.

## Reading

- **Ahead-of-time C++, one line.** Faust is 1.55× (faust) to 1.6× (faust-rs)
  the Cmajor C++ with eight one-line voices, 1.8× on the bass line. The two
  Faust compilers are a tie.
- **Two lines.** With four two-line voices, the gap closes to 1.2× (239 and
  231 against 196).
- **Why the one-line case costs more.** Per voice, Cmajor's one-line voice
  costs 32 ns a frame and its two-line voice 49; Faust's cost 49 to 50 and
  58 to 60. A Faust voice with one line costs about 85 % of a voice with two:
  the second line's oscillator and envelopes are computed and then discarded
  by `select2`, where Cmajor's `render()` skips them. Skipping that work
  (computing the second line only when Line Select uses it) would be the
  first optimisation to try; it is not done here.
- **Idle.** Both hosts skip silent voices; the Faust engine also skips the
  voice loop, so an idle instrument costs 4 ns a frame against Cmajor's 7.
- **JIT.** `cmaj render`'s LLVM JIT is faster than the Cmajor C++ built here
  (204 against 252), probably because it compiles for the host CPU, which
  `clang++ -O3` without `-march=native` does not. The faust-rs Cranelift JIT
  at level 0 is 3.4× its C++.
- **WebAssembly.** The web version costs 5.4× the native faust-rs C++ in
  Node's V8: 10 % of a core with eight voices sounding, 1.5 % for a bass
  line. That is what the page's AudioWorklet spends, and well inside a
  real-time budget.
- **Not measured here.** The Faust code compiled to Cmajor (`faust -lang
  cmajor-poly`), which the TX81Z port measured: ceezy's voice needs a host
  that allocates the voices as the processor does (`damp`, `glides`), which a
  Cmajor graph around the Faust voice would have to reimplement. The Faust
  C++ with other compiler options (`-lang ocpp`, `-ss`, vectorisation) is
  not explored either.
