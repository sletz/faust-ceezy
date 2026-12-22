.DEFAULT_GOAL := help

FAUST ?= faust
FAUSTRS ?= faust-rs
FAUSTPROBE ?= faustprobe
CMAJ ?= cmaj
PYTHON ?= python3
NODE ?= node
PORT ?= 8090

.PHONY: help check parity params presets check-extremes check-jumps check-reinit check-long check-sr check-robust \
        web web-check web-serve pages cpp clean juce-export juce juce-run juce-snapshot

help:
	@printf '%s\n' \
	  'Ceezy — Faust port of ceezy, a phase distortion synthesizer after the Casio CZ-101' \
	  '' \
	  '  make check        Compile dsp/ with faust-rs and faust, compare the parameters with the Cmajor patch' \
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
	  '  make web-check    The web engine (WASM in Node, Cmajor-style voice allocation) vs the original patch' \
	  '  make web-serve    Serve the web version at http://127.0.0.1:$(PORT)/web/' \
	  '  make pages        Rebuild web/dsp and commit web/ to the gh-pages branch (then git push origin gh-pages)' \
	  '  make cpp          Export the voice and the output stage to generated/ (C++)' \
	  '  make juce         Build the AU/VST3/standalone plugin (JUCE_DIR=~/JUCE, or CMake downloads JUCE)' \
	  '  make juce-run     Build and open the standalone application' \
	  '  make juce-snapshot  Play notes offscreen through the plugin and render its editor to test-results/juce' \
	  '  make clean        Remove generated/, test-results/ and the build folders' \
	  '' \
	  'Variables: FAUST=$(FAUST) FAUSTRS=$(FAUSTRS) FAUSTPROBE=$(FAUSTPROBE) CMAJ=$(CMAJ) NODE=$(NODE) PORT=$(PORT)' \
	  '  check-* need faustcheck 0.3 (python3 -m pip install -U faustcheck) and a faustprobe of December 2026' \
	  '  or later: FAUSTCHECK_ARGS="--faustprobe PATH", $$FAUSTPROBE_CPP (the C++ port) or faustprobe on the PATH'

check:
	"$(FAUSTRS)" dsp/ceezy.dsp -o /dev/null
	"$(FAUSTRS)" dsp/effect.dsp -o /dev/null
	"$(FAUST)" dsp/ceezy.dsp -o /dev/null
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

check-extremes check-jumps check-reinit check-long check-sr:
	mkdir -p test-results
	$(FAUSTCHECK) $(@:check-%=%) faustcheck.json --json test-results/$(@:check-%=%).json $(FAUSTCHECK_ARGS)

check-robust: check-extremes check-jumps check-reinit check-long check-sr

web: web/dsp/voice.wasm web/dsp/effect.wasm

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

clean:
	rm -rf generated test-results juce/build

# The JUCE plugin: the voice and the output stage compiled to C++ classes by
# faust-rs, hosted by juce/Source/CeezyEngine.h (the allocation of the web
# engine, in C++) and a native editor.
JUCE_DIR ?=
JUCE_BUILD = juce/build
JUCE_APP = $(JUCE_BUILD)/Ceezy_artefacts/Release/Standalone/Ceezy.app

juce-export: generated/juce/CeezyVoice.h generated/juce/CeezyEffect.h generated/juce/CeezyData.h

generated/juce/CeezyVoice.h: dsp/ceezy.dsp juce/arch/faust-class.cpp
	mkdir -p generated/juce
	"$(FAUSTRS)" -lang cpp -single -cn CeezyVoice -a juce/arch/faust-class.cpp dsp/ceezy.dsp -o $@

generated/juce/CeezyEffect.h: dsp/effect.dsp juce/arch/faust-class.cpp
	mkdir -p generated/juce
	"$(FAUSTRS)" -lang cpp -single -cn CeezyEffect -a juce/arch/faust-class.cpp dsp/effect.dsp -o $@

generated/juce/CeezyData.h: web/ceezy-params.json presets/tones.json scripts/gen_juce.py
	mkdir -p generated/juce
	$(PYTHON) -I scripts/gen_juce.py $@

juce: juce-export
	cmake -S juce -B $(JUCE_BUILD) -DCMAKE_BUILD_TYPE=Release $(if $(JUCE_DIR),-DJUCE_DIR="$(JUCE_DIR)")
	cmake --build $(JUCE_BUILD) --config Release --parallel --target Ceezy_Standalone Ceezy_AU Ceezy_VST3

juce-run: juce
	open "$(JUCE_APP)"

juce-snapshot: juce-export
	cmake -S juce -B $(JUCE_BUILD) -DCMAKE_BUILD_TYPE=Release $(if $(JUCE_DIR),-DJUCE_DIR="$(JUCE_DIR)")
	cmake --build $(JUCE_BUILD) --config Release --parallel --target CeezySnapshot
	$(JUCE_BUILD)/CeezySnapshot_artefacts/Release/CeezySnapshot test-results/juce
