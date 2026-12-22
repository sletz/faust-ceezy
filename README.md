# Ceezy — a Faust port of ceezy, a phase distortion synthesizer

[ceezy](https://github.com/kunitoki/ceezy) by kunitoki is a phase distortion
synthesizer after the Casio CZ-101: two lines of a DCO (8 waveforms, two per
line, bent by phase distortion), a DCW (the bend over time) and a DCA (the
volume), each with an 8-step envelope; ring modulation or noise, detune,
vibrato, portamento, key follow, 8 voices (4 with two lines), solo, and
Tone Mix, which plays a second tone with the first. Its engine is a Cmajor
patch (`patch/Ceezy.cmajor`, 144 parameters), hosted by a C++ plugin with a 3D
panel. This repository ports that engine to Faust, with:

- `dsp/` — the instrument in Faust (`ceezy.dsp`: one voice; `effect.dsp`: the
  output stage on the sum of the voices), with the 144 parameters of the
  Cmajor patch under the same names, ranges and defaults;
- `presets/` — the 32 tones of the original's preset and internal memories
  (`tones.json`, read from `source/CeezyPanel.cpp`);
- `web/` — a WebAssembly version (built with faust-rs), with a flat version
  of ceezy's PERFORM panel, the tone memories and display, and an editor of
  every envelope step; deployable as static files;
- `juce/` — an AU / VST3 / standalone plugin with a native editor that mirrors
  the web panel;
- `tests/` — differential tests against the original patch rendered by
  `cmaj render`, of the Faust voice, of the web engine and of the plugin
  engine.

**Play it in the browser:** <https://sletz.github.io/faust-ceezy/web/>

![The web version](docs/images/web-interface.png)

The original is in `reference/ceezy/`, at the commit of
`reference/ceezy/UPSTREAM_COMMIT`.

## Requirements

`faust-rs` (the voice uses its `ondemand`; WebAssembly and C++), `faustprobe`,
`faust` (for `make check`, which compiles the voice without `ondemand`),
`cmaj` (for the parity tests), Python 3 (standard library only;
[faustcheck](https://github.com/grame-cncm/faustcheck) 0.3 or later and numpy
for `make check-robust`: `python3 -m pip install faustcheck`), Node.js (web
tests), CMake and a C++17 compiler (JUCE plugin).

```sh
make help          # the list of targets
make check         # compile dsp/ (faust-rs; faust without ondemand), compare the parameters with Cmajor
make parity        # the Faust voice vs the original patch, 241 cases
make web-check     # the web engine vs the original patch, 273 cases
make juce-check    # the plugin engine (C++) vs the original patch, 273 cases
make check-robust  # the port as a Faust program: extremes, jumps, reinit, long, sr (faustcheck)
make web-serve     # http://127.0.0.1:8090/web/
make juce JUCE_DIR=~/JUCE   # the plugin
make bench         # CPU comparison with the original (docs/cpu-comparison.md)
```

## Port

Every per-sample rule of the Cmajor processor `Ceezy` is ported, and the
comment of each Faust definition names the Cmajor function it follows:

- **Envelopes** — the 8-step stage of the CZ (`Stage`: `enter`, `tick`,
  `release`, `damp`, `retarget`) as a recursion on (value, step, finished,
  target, increment): the chip's rate table (`chipSpeed`), the level curves
  of DCO, DCW and DCA (`levelOf`, `speedOf`), sustain and end steps, a
  release from any step, the fast fall of `damp()` that ends a voice before
  it plays another note, and the panel taken into the held keys every 32
  frames (`retarget()`), a released key going on as it was released.
- **Waveforms** — `shape()`: the cosine bent by the DCW for the 8 waves, the
  windows of the three resonant waves, two waves per line in turn, the line
  multiple, ring modulation and the noise of the second line (the Cmajor
  linear congruential generator, 5000 Hz).
- **Pitch** — key follow (`followAt`, `ampFollowOf`, `waveFollowOf`, latched
  at the note), `detune()`, portamento (`glideTime()`, `glideTo`, from the
  previous note of the voice), the vibrato (4 waves, delay), master tune,
  transpose, octave, the pitch bend and the MIDI pitch wheel.
- **Voice** — the gain smoothed over 2 ms, a line skipped once its DCA is done
  and its gain under 1e-4 (`render()`), the voice active while it sounds.
  Line 2 is computed only on the frames of a tone with two lines and on those
  of the note events (`ondemand`, a primitive of faust-rs), as `render()`
  skips it: a voice of one line costs about two thirds of what it did
  ([docs/cpu-comparison.md](docs/cpu-comparison.md)).
  `scripts/portable_voice.py` writes the voice without `ondemand`, line 2
  computed on every frame, for a Faust compiler that does not have it
  (faust 2.98); `tests/line2_ondemand.sh` (`make check`) checks that both
  render the same samples, to the bit, while Line Select changes before,
  during and after notes.
- **Output** — `effect.dsp`: the DC blocker of `main()` (pole 0.995) and
  `volume² · 0.16`, the volume ramped over 256 frames.

Float rounding is kept: Faust rewrites a division by a constant as a product
by its inverse, which rounds differently, and a phase that adds `f / SR`
every frame then drifts from Cmajor's (up to −46 dB in the multiple cases
before the port did this). The
sample rate and the 12 of the pitch formula are read through a one-frame
delay (`opaque`), which keeps these divisions as divisions; the portamento
subtracts the integer notes before converting, as `glide += float (v.note -
note)` does.

**Polyphony.** The Cmajor processor allocates its voices itself, and the
voice has outputs and controls for a host that does the same: a second
output, 1 while the voice sounds (`Voice.active`), a third, 1 once its volume
envelopes are done (`isDamped`), and two hidden controls, `damp` (the
processor's `damp()` of a voice taken for another note) and `glides`
(whether the note glides from the voice's previous one). A note begins when
the gate rises or moves to another positive value. `web/ceezy-engine.js` and
`juce/Source/CeezyEngine.h` (the same code in JavaScript and C++) do what the
processor does with them: eight voices, four with two lines, the first free
voice else the one that started first; a sounding voice is damped and starts
its note on the frame after its volume is done; solo (and Tone Mix) on one
voice with the keys held and the portamento between them; the MIDI channel;
all notes off. They also keep what the processor has once for all its
voices, and hand it to them through hidden controls: the vibrato
(`vibrato()`: its phase and its delay, to a voice that begins and to every
voice that sounds when a key alone starts it again) and the random state of
the noise (`noiseState`, drawn by the voices in turn: each voice gets the
state before its next draw and the number of voices that draw between two of
its own, and jumps the generator by that many steps; a block in which a
voice falls silent is rendered again from that frame, where the order of the
draws changes), and the frames to the next `retarget()`, which takes the
panel into the envelopes of the held keys every 32 frames of the processor.
A generic Faust polyphonic host (`mydsp_poly`, faustprobe
`--nvoices 8`) plays the voice with its own allocation, and each voice has
its own vibrato and noise (below).

## Validation

`tests/parity.py` renders the original `reference/ceezy/patch/Ceezy.cmajor`
with `cmaj render` (its parameter defaults rewritten per case, notes and the
pitch wheel in a MIDI file) and `dsp/ceezy.dsp` with faustprobe (8 voices and
`effect.dsp`, the same notes), both in single precision at 48 kHz, and
compares both channels sample by sample: **241 / 241 cases within −60 dB of
the reference peak, 240 within −100 dB, median −124.8 dB**. Cases: the 32
tones (a phrase each, and a chord for those without noise), the 8 × 9 wave
pairs, line select × ring and noise, detune, key follow 0–9 of DCA and DCW,
the pitch envelopes, the 9 multiples, envelope steps (no sustain, end step,
eight steps, sustain on the last step, release during the attack, retrigger,
slow release), portamento times 0 to 99, vibrato (waves, delay, extremes),
tuning, the MIDI pitch wheel, volume, extreme notes, and 4 tones, portamento
and vibrato at 44.1 and 96 kHz. The one case above −100 dB is vibrato at
rate and depth 99, at −63.5 dB.

Two more cases are measured, not judged, because a generic Faust host
differs there (below): a chord of the noise tone (one noise generator per
voice: max error +0.3 dB, rms −27 dB) and a chord whose vibrato starts at two
times (one vibrato per voice: −39.6 dB). The web and JUCE hosts pass them
(`web:noise-*`, `web:vibrato-*`).

`tests/web_parity.py` renders the same cases with the web engine (the WASM
modules of faust-rs and `web/ceezy-engine.js`, in Node), plus 32 cases only a
host that allocates the voices as Cmajor can play: ten notes on eight voices
(stealing a sounding voice), two lines on four voices, released voices taken
again, the same note held twice, a note-off for a note that waits for its
voice, solo with and without portamento (legato, the held keys coming back,
fast notes, two lines, vibrato), Tone Mix as solo, all notes off, all sound
off in solo, the MIDI channel, the pitch wheel, velocity 0 as a note-off,
the shared noise (a chord, staggered notes, stealing, releases that end in
the middle of a block), the shared vibrato (overlapping notes, a delay, a
voice that waits for its note), and the panel changed during the notes (a
sustain level, an attack rate, a release rate after the release, the pitch
envelope, the end step, the second line: `cmaj render` plays them through a
graph of the patch's processor and of one that sends it the changes):
**273 / 273 within −60 dB (median −124.7 dB, worst −63.5 dB; the 32
cases of the hosts at −87.1 dB or better, the noise ones at −122 dB or
better)**. `--engine juce` renders them with
the plugin engine (`juce/Source/CeezyEngine.h` and the C++ of faust-rs,
`generated/engine-render`): **273 / 273 within −60 dB (median −122.1 dB,
worst −63.5 dB; the 32 cases of the hosts at −87.9 dB or better)**.

Events are given in milliseconds of MIDI ticks (500 ticks per quarter at
0.5 s), so a tick is a millisecond; `cmaj render` drops a MIDI event that
falls exactly on the start of one of its 512-frame blocks, and the tests move
such events by a tick
([cmajor-lang/cmajor#148](https://github.com/cmajor-lang/cmajor/issues/148)).

**As a Faust program.** `make check-robust` runs five suites of
[faustcheck](https://github.com/grame-cncm/faustcheck) 0.3 on the voice and
the output stage (`faustcheck.json`): every control at its bounds, all
together and one by one, at 44.1 and 192 kHz (600 renders); the controls
jumping between their bounds during the render (300); a second `init()`
equal to a fresh instance (6); two minutes at 192 kHz in single and double
precision; the same sound at 44.1, 96 and 192 kHz. All pass. Two deviations
of the sr suite are accepted in `tests/sr-baseline.json`, each with its
reason: the output stage's DC blocker is the original's, a pole of 0.995 at
every rate (35 Hz at 44.1 kHz, 153 Hz at 192 kHz), and the voice's third
output is not sound but the host flag `isDamped`, a pulse of 0.34 to 0.44 ms
at the end of the release whose length depends on the rate.

### Known differences with the Cmajor patch

| Area | Cmajor | Port |
| --- | --- | --- |
| Vibrato and noise | one vibrato oscillator and one noise generator for the processor, shared by the voices | the same in the web and JUCE hosts, which hand them to the voices. In a generic Faust host, one per voice: the same for one voice, a different noise and vibrato phase for voices that start at different times (informative cases of `make parity`: noise chord rms −27 dB, vibrato overlap −39.6 dB) |
| Mid-note changes | `retarget()` takes the panel into the envelopes of held notes every 32 frames of the processor; a step keeps what `enter()` gave it, a released note goes on as it was released | the same: each envelope stage keeps its target and increment. The web and JUCE hosts give a voice that begins the processor's count to the next `retarget()`; in a generic Faust host, each voice counts its own 32 frames from its first |
| Generic Faust hosts | the processor's own allocation | `mydsp_poly` (faustprobe, faust2* architectures): the first free voice, stealing lets the gate fall for half a block, 8 two-line voices instead of 4, no solo, Tone Mix or MIDI channel. The web and JUCE hosts of this project allocate as Cmajor does |
| Tone Mix | the plugin (`CeezyPlugin.cpp`) runs a second engine with the second tone | the same in the web and JUCE hosts: a second engine, the tone's volume × √(level gain), the MIDI only while Tone Mix is on |
| Power | `main()` stops the voices | the voice stops rendering; the hosts drop held and waiting notes, as `main()` does. Not in the test grid |

## Web version

```sh
make web           # web/dsp/voice.wasm, effect.wasm and tones.json, built by faust-rs
make web-serve     # http://127.0.0.1:8090/web/  (PORT=… to change)
make pages         # rebuild, then commit web/ to the gh-pages branch (then git push origin gh-pages)
```

`web/` is a static site: `index.html`, `app.js` (the drawing of the panel),
`ceezy-panel.js` (the panel's rules without drawing: the three memories of 16
tones, recall, write, compare, `makeAdsr()`, the 16×2 display, Tone Mix),
`ceezy-processor.js` (the AudioWorklet: the engine and the Tone Mix engine),
`ceezy-engine.js` and `faust-wasm-dsp.js`, `ceezy-params.json`, and
`dsp/` (the compiled modules and the tones, not tracked on `main`). Any static
server can serve it. The published build,
<https://sletz.github.io/faust-ceezy/web/>, is served by GitHub Pages from the
`gh-pages` branch, which holds only `web/` with its compiled modules; it is
updated by hand with `make pages` and `git push origin gh-pages`.

The panel is a flat version of ceezy's PERFORM view: power, volume, a pitch
bend that springs back; the display, the PRESET, INTERNAL and CARTRIDGE
memories, the 16 tones, COMPARE, WRITE (to the internal memory or the
cartridge, with a name), Tone Mix with its memory, tone and level; line,
octave, detune, vibrato and portamento; for each line the waves, brightness,
key follow, level and multiple, and the DCW and DCA sliders (attack, decay,
sustain, release: moving one makes the envelope an ADSR, as the original's
`makeAdsr()`). EDIT opens every step of the six envelopes, detune, vibrato,
key follow and tuning. Play with the mouse, a MIDI input (Web MIDI; program
changes recall tones 0–47), or the computer keyboard (`A W S E D F T G Y H U
J K`, `Z`/`X` for the octave); Escape or Stop silences everything. The panel
is kept in the browser's local storage.

## CPU comparison

See [`docs/cpu-comparison.md`](docs/cpu-comparison.md): the original patch
and the port on the same workloads (eight one-line voices, four two-line
voices, a bass line, idle), as ahead-of-time C++, JIT and WebAssembly, all
rendering the same sound. With eight one-line voices sounding, the faust-rs
C++ is a tie with the Cmajor C++ (262 against 252 ns a frame, 1.3 % of an
Apple M5 core: line 2 runs under `ondemand`, 411 without), 1.25× with
two-line voices; idle, it costs less (4 against 7 ns). The web version
spends 5.7 % of a core with eight voices in Node.

## JUCE plugin

![The JUCE editor](docs/images/juce-editor.png)

```sh
make juce-export              # generated/juce: CeezyVoice.h, CeezyEffect.h (faust-rs -lang cpp), CeezyData.h
make juce JUCE_DIR=~/JUCE     # AU, VST3 and standalone in juce/build/Ceezy_artefacts/Release
make juce-run                 # build and open the standalone application
make juce-check               # the plugin engine vs the original patch (the cases of web-check)
make juce-snapshot            # offscreen checks, editor PNGs in test-results/juce
```

The voice and the output stage are compiled to C++ by faust-rs and hosted by
`juce/Source/CeezyEngine.h`, the C++ of `web/ceezy-engine.js`.
`CeezyProcessor` has one host parameter per Cmajor endpoint (144, ids the
endpoint ids; Power, MIDI Channel and Tone Mix not automatable), a second
engine for Tone Mix, and the panel of the web version: the 48 host programs
are the three memories (P01–P16 the presets, I01–I16 the internal tones,
C01–C16 the cartridge, which starts with initial tones), MIDI program changes
on the panel's channel recall them, and the state keeps the parameters, the
tone, the edited flag, the written memories and the Tone Mix settings. The
editor mirrors the web page on one view, PERFORM and EDIT side by side, with
a 49-key keyboard and the computer keys of the web page (`A W S E D F T G Y H U J K`, `Z`/`X` for the octave, Escape to silence); WRITE asks for a slot
and a name. Without `JUCE_DIR`, CMake downloads JUCE 8.0.10. Pass
`-DCEEZY_INSTALL_PLUGINS=ON` to copy the AU and VST3 to
`~/Library/Audio/Plug-Ins` after each build.

`make juce-snapshot` renders the 32 tones through the processor and checks
that they are identical, sample for sample, to the engine alone
(`engine-render --tones`, subnormals flushed as `ScopedNoDenormals` does);
checks the programs, eight voices and four with two lines, solo, Tone Mix,
MIDI program change, `makeAdsr()`, WRITE and rename, the state round trip and
the Stop button; and renders the editor to PNG. It exits 1 if a check fails.
Not yet checked in a DAW: host automation and state recall in a host; no
auval or pluginval run.

## Layout

```text
dsp/            ceezy.dsp (one voice), effect.dsp (the output stage)
presets/        tones.json: the 32 tones of the preset and internal memories
reference/      the original repository (ISC), and its upstream commit
tests/          parity.py, web_parity.py, render-web.mjs, sr-baseline.json (faustcheck)
faustcheck.json the cases of make check-robust
web/            the web version
juce/           the plugin: Source/, tools/ (engine render, offscreen check), arch/
scripts/        parameter table, tones, JUCE data, WAV/MIDI helpers, web server, pages
bench/          CPU comparison: bench.cpp, workload.h, gen_bench.py, run.py, wasm-bench.mjs
docs/           cpu-comparison.md, images/ (screenshots)
```

## License

ISC, as the original (`LICENSE`). `reference/ceezy/` is © 2024–2026
kunitoki, under its ISC license.
