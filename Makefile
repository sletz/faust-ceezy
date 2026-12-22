.DEFAULT_GOAL := help

FAUST ?= faust
FAUSTRS ?= faust-rs
FAUSTPROBE ?= faustprobe
CMAJ ?= cmaj
PYTHON ?= python3
NODE ?= node
PORT ?= 8090

.PHONY: help check parity params presets bench check-extremes check-jumps check-reinit check-long check-sr check-robust \
        web web-check web-serve pages cpp clean juce-export juce juce-run juce-check juce-snapshot

help:
	@printf '%s\n' \
	  'Ceezy — Faust port of ceezy, a phase distortion synthesizer after the Casio CZ-101' \
	  '' \
	  '  make check        Compile dsp/ with faust-rs (and faust, the voice without ondemand), compare the parameters with the Cmajor patch' \
	  '  make parity       Faust (faustprobe, 8 voices) vs the original patch (cmaj render), 241 cases' \
	  '  make check-robust check-extremes, check-jumps, check-reinit, check-long and check-sr (faustcheck, faustcheck.json)' \
	  '  make check-extremes  controls at their bounds, all and one by one, 44.1 and 192 kHz' \
	  '  make check-jumps     controls jumping between their bounds during the render, all and one by one' \
	  '  make check-reinit    a second init(), same rate and rate change: equal to a fresh instance' \
	  '  make check-long      2 min at 192 kHz, -single against -double: subnormals, growth, drift' \
	  '  make check-sr        the same sound at 44.1, 96 and 192 kHz: spectrum, level, onset, decay' \
	  '  make params       Rewrite web/ceezy-params.json from the Cmajor annotations' \
	  '  make presets      Rewrite presets/tones.json from the panel source (CeezyPanel.cpp)' \
	  '  make web          Compile the WebAssembly modules with faust-rs (web/dsp, not tracked)' \
	  '  make web-check    The web engine (WASM in Node, Cmajor-style voice allocation) vs the original patch, 273 cases' \
	  '  make web-serve    Serve the web version at http://127.0.0.1:$(PORT)/web/' \
	  '  make pages        Rebuild web/dsp and commit web/ to the gh-pages branch (then git push origin gh-pages)' \
	  '  make cpp          Export the voice and the output stage to generated/ (C++)' \
	  '  make bench        CPU comparison: Cmajor and Faust, C++, JIT and WebAssembly (test-results/bench.json)' \
	  '  make juce         Build the AU/VST3/standalone plugin (JUCE_DIR=~/JUCE, or CMake downloads JUCE)' \
	  '  make juce-run     Build and open the standalone application' \
	  '  make juce-check   The plugin engine (C++, juce/Source/CeezyEngine.h) vs the original patch, as web-check' \
	  '  make juce-snapshot  Check the plugin offscreen and render its editor to test-results/juce' \
	  '  make clean        Remove generated/, test-results/ and the build folders' \
	  '' \
	  'Variables: FAUST=$(FAUST) FAUSTRS=$(FAUSTRS) FAUSTPROBE=$(FAUSTPROBE) CMAJ=$(CMAJ) NODE=$(NODE) PORT=$(PORT)' \
	  '  check-* need faustcheck 0.3 or later (python3 -m pip install faustcheck) and a faustprobe of December 2026' \
	  '  or later: FAUSTCHECK_ARGS="--faustprobe PATH", $$FAUSTPROBE_CPP (the C++ port) or faustprobe on the PATH'

check:
	"$(FAUSTRS)" dsp/ceezy.dsp -o /dev/null
	"$(FAUSTRS)" dsp/effect.dsp -o /dev/null
	$(PYTHON) -I scripts/portable_voice.py generated/ceezy-portable.dsp
	"$(FAUST)" -I dsp generated/ceezy-portable.dsp -o /dev/null
	sh tests/line2_ondemand.sh "$(FAUSTPROBE)"
	"$(FAUST)" dsp/effect.dsp -o /dev/null
	FAUSTPROBE="$(FAUSTPROBE)" $(PYTHON) -I scripts/ceezy_params.py
	$(PYTHON) -I scripts/ceezy_presets.py --check

parity:
	CMAJ="$(CMAJ)" FAUSTPROBE="$(FAUSTPROBE)" $(PYTHON) -I tests/parity.py --json test-results/parity.json

params:
	FAUSTPROBE="$(FAUSTPROBE)" $(PYTHON) -I scripts/ceezy_params.py --write-web

presets:
	$(PYTHON) -I scripts/ceezy_presets.py

# The port checked as a Faust program by faustcheck (faustcheck.json; the
# accepted deviations, each with its reason, in tests/*-baseline.json).
FAUSTCHECK ?= $(PYTHON) -m faustcheck
FAUSTCHECK_ARGS ?=

# The controls are listed by faust-rs (--faust): the voice has `ondemand`.
check-extremes check-jumps check-reinit check-long check-sr:
	mkdir -p test-results
	$(FAUSTCHECK) $(@:check-%=%) faustcheck.json --json test-results/$(@:check-%=%).json --faust "$(FAUSTRS)" $(FAUSTCHECK_ARGS)

check-robust: check-extremes check-jumps check-reinit check-long check-sr

web: web/dsp/voice.wasm web/dsp/effect.wasm web/dsp/tones.json

# The page loads the tones of the memories from web/dsp, which `make pages` publishes.
web/dsp/tones.json: presets/tones.json
	mkdir -p web/dsp
	cp presets/tones.json $@

web/dsp/voice.wasm: dsp/ceezy.dsp
	mkdir -p web/dsp
	"$(FAUSTRS)" -lang wasm -single --timeout 0 dsp/ceezy.dsp -o $@

web/dsp/effect.wasm: dsp/effect.dsp
	mkdir -p web/dsp
	"$(FAUSTRS)" -lang wasm -single --timeout 0 dsp/effect.dsp -o $@

web-check: web
	CMAJ="$(CMAJ)" NODE="$(NODE)" $(PYTHON) -I tests/web_parity.py --json test-results/web-parity.json

web-serve: web
	$(PYTHON) -I scripts/web_serve.py $(PORT)

pages:
	$(MAKE) -B web
	sh scripts/publish_pages.sh

cpp:
	mkdir -p generated
	"$(FAUSTRS)" -lang cpp dsp/ceezy.dsp -o generated/ceezy.cpp
	"$(FAUSTRS)" -lang cpp dsp/effect.dsp -o generated/effect.cpp

# CPU comparison (docs/cpu-comparison.md): the original patch and the port,
# ahead-of-time C++, JIT and WebAssembly, on the workloads of bench/workload.h.
bench: web
	CMAJ="$(CMAJ)" FAUST="$(FAUST)" FAUSTRS="$(FAUSTRS)" FAUSTPROBE="$(FAUSTPROBE)" NODE="$(NODE)" $(PYTHON) -I bench/run.py

clean:
	rm -rf generated test-results juce/build bench/build bench/generated

# The JUCE plugin: the voice and the output stage compiled to C++ classes by
# faust-rs (-i: the dsp and UI classes inlined, so that the two compile side
# by side), the parameters and tones as CeezyData.h; juce/Source/CeezyEngine.h
# allocates the voices as web/ceezy-engine.js does. JUCE_DIR: a local JUCE 8
# checkout, else CMake downloads JUCE 8.0.10.
JUCE_DIR ?=
FAUST_ARCH_DIR ?= $(shell "$(FAUST)" --archdir 2>/dev/null || echo /usr/local/share/faust)
FAUST_INC_DIR ?= $(shell "$(FAUST)" --includedir 2>/dev/null || echo /usr/local/include)
JUCE_BUILD = juce/build
JUCE_APP = $(JUCE_BUILD)/Ceezy_artefacts/Release/Standalone/Faust Ceezy.app
JUCE_SNAPSHOT = $(JUCE_BUILD)/CeezySnapshot_artefacts/Release/CeezySnapshot
FAUSTRS_CPP = "$(FAUSTRS)" -lang cpp -single -i --timeout 0 -A "$(FAUST_ARCH_DIR)" -I "$(FAUST_INC_DIR)" -a juce/arch/faust-class.cpp

juce-export: generated/juce/CeezyVoice.h generated/juce/CeezyEffect.h generated/juce/CeezyData.h

generated/juce/CeezyVoice.h: dsp/ceezy.dsp juce/arch/faust-class.cpp
	mkdir -p generated/juce
	$(FAUSTRS_CPP) -cn CeezyVoice dsp/ceezy.dsp -o $@

generated/juce/CeezyEffect.h: dsp/effect.dsp juce/arch/faust-class.cpp
	mkdir -p generated/juce
	$(FAUSTRS_CPP) -cn CeezyEffect dsp/effect.dsp -o $@

generated/juce/CeezyData.h: web/ceezy-params.json presets/tones.json scripts/gen_juce.py
	mkdir -p generated/juce
	$(PYTHON) -I scripts/gen_juce.py $@

juce: juce-export
	cmake -S juce -B $(JUCE_BUILD) -DCMAKE_BUILD_TYPE=Release $(if $(JUCE_DIR),-DJUCE_DIR="$(JUCE_DIR)")
	cmake --build $(JUCE_BUILD) --config Release --parallel --target Ceezy_All

juce-run: juce
	open "$(JUCE_APP)"

# The plugin's engine without JUCE (juce/tools/EngineRender.cpp), against the
# original patch: the cases of make web-check, rendered by the C++ engine.
generated/engine-render: juce/tools/EngineRender.cpp juce/Source/CeezyEngine.h juce-export
	$(CXX) -std=c++17 -O2 -Wno-unused-parameter -I generated/juce -I juce/Source $< -o $@

juce-check: generated/engine-render
	CMAJ="$(CMAJ)" $(PYTHON) -I tests/web_parity.py --engine juce --json test-results/juce-parity.json

# Offscreen check of the plugin: programs, Tone Mix, state, the editor's two
# pages as PNG, and the plugin against the engine alone (identical samples).
juce-snapshot: juce-export generated/engine-render
	cmake -S juce -B $(JUCE_BUILD) -DCMAKE_BUILD_TYPE=Release $(if $(JUCE_DIR),-DJUCE_DIR="$(JUCE_DIR)")
	cmake --build $(JUCE_BUILD) --config Release --parallel --target CeezySnapshot
	"$(JUCE_SNAPSHOT)" test-results/juce
	generated/engine-render --tones test-results/juce/engine > /dev/null
	$(PYTHON) -I scripts/juce_compare.py test-results/juce/render test-results/juce/engine
