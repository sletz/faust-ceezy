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
| `faustrs-cpp` | `faust-rs -lang cpp` of `dsp/ceezy.dsp` and `dsp/effect.dsp`, hosted by `juce/Source/CeezyEngine.h` (the JUCE plugin's engine, which allocates the voices as Cmajor does): the C++ the JUCE plugin compiles. Line 2 of the voice runs under `ondemand`, only for a tone with two lines |
| `faust-cpp` | `faust -lang cpp` (2.98, which has no `ondemand`) of the voice without it (`scripts/portable_voice.py`: line 2 computed on every frame), same host |
| `faustrs_always-cpp` | `faust-rs -lang cpp` of the voice without `ondemand`, same host: what `ondemand` saves, with the same compiler |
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
(4-voices-2-lines), 0.016811 (bass-line), 0 (idle), for Cmajor, the three
Faust C++ builds and the WASM engine. The engines compute the same thing, as the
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
Measured on commit 9d44012 (the shared vibrato and noise, `retarget()`
every 32 frames).

| engine | 8-voices | 4-voices-2-lines | bass-line | idle |
| --- | --- | --- | --- | --- |
| cmajor-cpp | 249 (1.20 %) | 193 (0.93 %) | 31 (0.15 %) | 7 (0.03 %) |
| faustrs-cpp | 274 (1.31 %) | 250 (1.20 %) | 43 (0.20 %) | 5 (0.03 %) |
| faust-cpp | 354 (1.70 %) | 240 (1.15 %) | 53 (0.25 %) | 5 (0.03 %) |
| faustrs_always-cpp | 360 (1.73 %) | 214 (1.03 %) | 54 (0.26 %) | 5 (0.03 %) |
| cmajor-jit | 195 (0.93 %) | 185 (0.89 %) | 28 (0.13 %) | 9 (0.04 %) |
| faustrs-cranelift | 819 (3.93 %) | 729 (3.50 %) | 135 (0.65 %) | 8 (0.04 %) |
| faustrs-wasm | 1355 (6.50 %) | 1338 (6.42 %) | 211 (1.01 %) | 16 (0.08 %) |

Earlier rows, the same machine and tools:

- commit 7c2bd5a (line 2 under `ondemand`, the envelopes reading the panel
  at every frame, no shared vibrato or noise): faust-rs C++ 262 / 244 / 38 /
  4, faust C++ 396 / 247 / 56 / 4, faust-rs without `ondemand` 411 / 235 /
  57 / 4, Cranelift 771 / 743 / 140 / 8, WASM 1183 / 1227 / 175 / 8;
- commit 4aaf070 (line 2 on every frame): faust-rs C++ 403 / 231 / 57 / 4,
  Cranelift 1382 / 743 / 241 / 8, WASM 2176 / 1210 / 309 / 8.

The two envelope values more per stage (target, increment) and the 32-frame
count cost about 5 % in the faust-rs C++ (262 → 274) and 15 % in the
WebAssembly engine (1183 → 1355), which also keeps the processor's vibrato,
follow count and noise frame by frame in JavaScript, and saves the playing
voices before each block (idle 8 → 16 ns).

Run-to-run spread on this machine is a few percent; read differences under
~10 % as ties. The idle row of `cmajor-jit` is the difference of two renders
of a few milliseconds each, mostly start-up noise.

## Reading

- **Ahead-of-time C++, one line.** The faust-rs C++ is 1.1× the Cmajor
  C++ with eight one-line voices (274 against 249), 1.4× on the bass line.
- **What `ondemand` changed.** `render()` skips line 2 when the tone has
  one (`if (line == 1 && ! twoLines) break;`). The Faust voice computed it on
  every frame and threw it away: a voice of one line cost about 85 % of a
  voice of two, 1.6× the Cmajor C++. Under `ondemand`, clocked by Line
  Select and by the note events, line 2 costs nothing for a one-line tone:
  360 → 274 with faust-rs (`faustrs_always-cpp` against `faustrs-cpp`), and
  the voice of one line now costs about half the voice of two, as in Cmajor.
  The test of the clock costs on two-line tones (214 → 250 here, 235 → 244
  on 7c2bd5a). The two Faust compilers are a tie on the same code
  (`faust-cpp` and `faustrs_always-cpp`).
- **Two lines.** With four two-line voices, Faust is 1.3× the Cmajor C++
  (250 against 193).
- **Idle.** Both hosts skip silent voices; the Faust engine also skips the
  voice loop, so an idle instrument costs 5 ns a frame against Cmajor's 7.
- **JIT.** `cmaj render`'s LLVM JIT is faster than the Cmajor C++ built here
  (195 against 249), probably because it compiles for the host CPU, which
  `clang++ -O3` without `-march=native` does not. The faust-rs Cranelift JIT
  at level 0 is about 3× its C++.
- **WebAssembly.** The web version costs about 5× the native faust-rs C++
  in Node's V8: 6.5 % of a core with eight voices sounding (10.4 % before
  `ondemand`), 1 % for a bass line. That is what the page's AudioWorklet
  spends, and well inside a real-time budget.
- **Not measured here.** The Faust code compiled to Cmajor (`faust -lang
  cmajor-poly`), which the TX81Z port measured: ceezy's voice needs a host
  that allocates the voices as the processor does (`damp`, `glides`), which a
  Cmajor graph around the Faust voice would have to reimplement. The Faust
  C++ with other compiler options (`-lang ocpp`, `-ss`, vectorisation) is
  not explored either.
