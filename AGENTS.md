# Agent instructions for faust-ceezy

This repository ports ceezy (kunitoki/ceezy), a phase distortion synthesizer
after the Casio CZ-101, to Faust: `dsp/ceezy.dsp` (one voice) and
`dsp/effect.dsp` (the output stage on the sum of the voices) are the product;
the web version and the JUCE plugin are hosts of it. `reference/ceezy/` is
the original repository, as it was at the commit of `UPSTREAM_COMMIT`; its
engine, `patch/Ceezy.cmajor`, is the reference the port is checked against,
sample for sample.

This file is the operational summary. `README.md` describes the port, its
validation and its known differences with the original.

## Commands

```bash
make check        # compile dsp/ (faust-rs; faust without ondemand), ondemand vs no ondemand to the bit, the 144 parameters vs Cmajor, presets up to date
make parity       # dsp/ (faustprobe, 8 voices + effect) vs cmaj render, 241 cases within -60 dB
make web          # the WebAssembly modules with faust-rs (web/dsp, not tracked)
make web-check    # the web engine in Node vs cmaj render, 273 cases
make juce-check   # the plugin engine (C++ of faust-rs) vs cmaj render, the cases of web-check
make check-robust # faustcheck 0.3 or later (python3 -m pip install faustcheck): check-extremes, check-jumps, check-reinit, check-long, check-sr
make juce JUCE_DIR=~/JUCE  # the AU, VST3 and standalone plugin; make juce-snapshot checks it offscreen
make help         # every target and variable
```

`faustcheck.json` lists the cases of `make check-robust`. `test-results/`,
`generated/`, `web/dsp/` and `juce/build/` are outputs, never committed.
`web/ceezy-params.json` (`make params`) and `presets/tones.json`
(`make presets`) are generated from the reference and committed; `make check`
says when they are out of date.

## Rules for the DSP

1. **Cmajor is the reference.** Every per-sample rule follows a function of
   the Cmajor processor `Ceezy`, and the comment of each definition names it.
   Parameters keep the Cmajor endpoint's name, range and default: the web
   panel, the plugin's host parameters, `presets/` and
   `scripts/ceezy_params.py` depend on them.
2. **Float rounding is part of the port.** Faust turns a division by a
   constant into a product by its inverse; divisions by the sample rate and
   by 12 go through `opaque()` so that phases do not drift from Cmajor's.
   Keep the order of operations of the Cmajor code where it matters (the
   integer difference of the notes before the conversion, in `glide`).
3. **A change of `dsp/` runs `make check`, `make parity`, `make web-check`
   and `make check-robust`** before it is committed (`make juce-check` too
   when the hosts are concerned); report the counts in the commit message and
   update the README when they move. A deliberate departure from Cmajor goes
   into the README's *Known differences* table, with what Cmajor does and what
   the port does.
4. **Tolerances are not loosened to pass.** The −60 dB bound is the test; a
   case that fails is a bug of the port, of a host, of the test grid (the
   `cmaj render` event timing, cmajor-lang/cmajor#148) or of a compiler, to
   be found, not hidden. A case is *informative* (measured, not judged) only
   for a known difference listed in the README, and stops being so when it
   passes.
5. **faustcheck baselines** (`tests/*-baseline.json`) accept a deviation only
   with its reason, written by hand; never add or loosen an entry to silence a
   failure you caused, and remove an entry a fix makes unnecessary.
6. **The same voice everywhere.** The web version and the plugin compile
   `dsp/` as it is.
   The voice needs faust-rs: line 2 runs under `ondemand`, which `faust`
   (2.98) does not have. What line 2 reads through a delay (`onset`,
   `release`, `dampEv`, `held`) enters its `ondemand` as an argument, never
   from the definitions outside it, whose delays count every frame;
   `scripts/portable_voice.py` writes the voice without `ondemand` for `faust`,
   and `tests/line2_ondemand.sh` keeps both to the same samples. Voice allocation is the hosts' (`web/ceezy-engine.js`
   and `juce/Source/CeezyEngine.h`, the same code in JavaScript and C++: a
   change of one is made in the other), the panel's rules are
   `web/ceezy-panel.js` and `juce/Source/CeezyProcessor.cpp`.

## Git

- Commit only when the user asks; one commit per coherent change, with a
  subject in the style of the history.
- Name the files you stage, never `git add -A` or `git commit -a`.
- Never push, never create a remote, and never run `make pages` (it commits
  `web/` to `gh-pages`) unless the user asks.
- `reference/ceezy/` changes only when following an upstream update of
  ceezy, recorded in `reference/ceezy/UPSTREAM_COMMIT`.
