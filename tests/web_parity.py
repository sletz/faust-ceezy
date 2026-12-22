#!/usr/bin/env python3
"""Differential test of the web version against the original Cmajor patch.

Renders cases with the web engine in Node (tests/render-web.mjs: the WASM
modules built by faust-rs, hosted by web/ceezy-engine.js, which allocates
the voices as the Cmajor processor does) and with `cmaj render`, and compares
them as tests/parity.py does: within -60 dB of the reference peak.

The cases: those of tests/parity.py, then what only a host that allocates
the voices as Cmajor does can play: more notes than voices (a sounding voice
is damped, then starts its note), four voices with two lines, solo and Tone
Mix (one voice, the keys held, the portamento gliding between them), a
note-off for a note that waits for its voice, all notes off, the MIDI channel.

With --engine juce, the same cases are rendered by the engine of the JUCE
plugin (juce/Source/CeezyEngine.h, the voice and the output stage as C++ from
faust-rs) through generated/engine-render (make juce-check builds it).

Usage: tests/web_parity.py [-k SUBSTRING] [--tolerance-db -60] [--json FILE] [--only-web] [--engine web|juce]
Environment: CMAJ, NODE (default: from PATH).
"""

import argparse
import array
import json
import math
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests"))
import parity  # noqa: E402

NODE = os.environ.get("NODE", "node")

# Known differences (README), measured but not judged; none at present. The
# noise and vibrato cases that are informative in tests/parity.py (one per
# voice in a Faust polyphonic host) are judged here: the engines hand the
# voices the processor's (web:noise-*, web:vibrato-*).
INFORMATIVE = set()


def change(ms, endpoint, value):
    """A parameter of the panel set during the render, at the start of a frame."""
    return (ms, ("set", endpoint, float(value)))


def is_change(message):
    return isinstance(message, tuple)


def on(ms, pitch, channel=1):
    return (ms, [0x90 | (channel - 1), pitch, 100])


def off(ms, pitch, channel=1):
    return (ms, [0x80 | (channel - 1), pitch, 0])


def notes(*triples, channel=1):
    out = []
    for a, b, p in triples:
        out += [on(a, p, channel), off(b, p, channel)]
    return out


def web_cases():
    """(name, settings, [(ms, bytes)], length in ms)."""
    tone = parity.tone
    adsr = parity.envelope
    legato = notes((20, 500, 48), (300, 800, 55), (600, 1100, 60), (1300, 1500, 52))
    stack = [on(20, 48), on(200, 55), on(400, 60), off(600, 60), off(800, 55), off(1000, 48)]
    cases = [
        ("ten-notes-stealing", {}, notes(*[(20 + 60 * k, 1500, 40 + 3 * k) for k in range(10)]), 1900),
        ("ten-notes-stealing-brass", tone("BRASS ENSEMBLE"),
         notes(*[(20 + 80 * k, 1400, 45 + 2 * k) for k in range(10)]), 1900),
        ("two-lines-five-notes", tone("STRING SECTION"),
         notes(*[(20 + 100 * k, 1200, 48 + 4 * k) for k in range(5)]), 1700),
        ("steal-released-voices", tone("ELECTRIC PIANO"),
         notes(*[(20 + 120 * k, 100 + 120 * k, 50 + 5 * (k % 5)) for k in range(12)]), 2200),
        ("same-note-held-twice", {}, [on(20, 60), on(300, 60), off(600, 60), off(900, 60)], 1200),
        ("note-off-while-waiting", adsr("dca1", "99/99s,30/0"),
         notes(*[(20 + 10 * k, 1000, 40 + k) for k in range(8)]) + [on(200, 70), off(201, 70)], 1500),
        ("solo", {"solo": 1}, stack, 1400),
        ("solo-legato", {"solo": 1}, legato, 1800),
        ("solo-portamento", {"solo": 1, "portamentoOn": 1, "portamentoTime": 40}, legato, 1800),
        ("solo-portamento-stack", {"solo": 1, "portamentoOn": 1, "portamentoTime": 60}, stack, 1400),
        ("solo-portamento-fast", {"solo": 1, "portamentoOn": 1, "portamentoTime": 2}, legato, 1800),
        ("solo-two-lines", {**tone("SYNC LEAD"), "solo": 1, "portamentoOn": 1}, legato, 1800),
        ("tone-mix-is-solo", {**tone("FLUTE"), "toneMix": 1}, stack, 1400),
        ("solo-vibrato", {**tone("SOLO WHISTLE"), "solo": 1, "vibratoOn": 1}, [on(20, 72), off(900, 72)], 1200),
        ("all-notes-off", tone("GLASS PAD"),
         notes((20, 2000, 48), (20, 2000, 55)) + [(500, [0xB0, 123, 0])], 1800),
        ("all-sound-off-solo", {"solo": 1}, [on(20, 48), on(200, 55), (400, [0xB0, 120, 0]), on(600, 60),
                                              off(800, 60)], 1100),
        ("midi-channel-2", {"midiChannel": 2},
         notes((20, 300, 48)) + notes((100, 400, 60), channel=2) + [(10, [0xE1, 0, 100])], 700),
        ("pitch-wheel-moves", {"bendRange": 12}, notes((20, 900, 57)) + [(300, [0xE0, 0, 0]), (600, [0xE0, 127, 127])],
         1100),
        ("velocity-zero-note-off", {}, [on(20, 60), (300, [0x90, 60, 0])], 600),
        # One random state for the processor, drawn by the voices in turn
        ("noise-drum-chord", tone("NOISE DRUM"), notes(*[(20, 900, p) for p in (48, 55, 60, 64)]), 2200),
        ("noise-staggered", tone("NOISE DRUM"),
         notes((20, 700, 48), (47, 1100, 55), (93, 500, 60), (151, 1300, 64)), 2200),
        ("noise-stealing", {**tone("NOISE DRUM"), "dca1End": 8, "dca2End": 8},
         notes(*[(20 + 70 * k, 900 + 40 * k, 45 + 3 * k) for k in range(7)]), 2000),
        ("noise-short-tails", {**adsr("dca2", "99/99,40/0"), "lineSelect": 3, "noise": 1},
         notes(*[(20 + 13 * k, 200 + 61 * k, 50 + 2 * k) for k in range(4)]) + notes((900, 1200, 57)), 1600),
        # One vibrato for the processor, started again by a key that is alone
        ("vibrato-overlap", {"vibratoOn": 1, "vibratoRate": 60, "vibratoDepth": 30},
         notes((20, 400, 48), (600, 1000, 60), (300, 900, 55)), 1200),
        ("vibrato-delay-chord", {"vibratoOn": 1, "vibratoRate": 80, "vibratoDepth": 40, "vibratoDelay": 30},
         notes((20, 900, 48), (250, 1100, 55), (700, 1300, 60), (1500, 1800, 64)), 2000),
        ("vibrato-waiting-voice", {**adsr("dca1", "99/99s,20/0"), "vibratoOn": 1, "vibratoRate": 70,
                                   "vibratoDepth": 50, "vibratoWave": 1},
         notes(*[(20 + 30 * k, 1000, 40 + k) for k in range(8)]) + notes((400, 1200, 70)), 1500),
        # The panel changed during the notes: retarget() every 32 frames, for held keys only
        ("change-sustain-level", adsr("dca1", "80/99,60/70s,40/0"),
         notes((20, 1500, 48), (300, 1500, 55)) + [change(700, "dca1Level2", 30), change(1001, "dca1Level2", 90)],
         1900),
        ("change-attack-rate", adsr("dcw1", "10/99,50/40s,30/0"),
         notes((20, 900, 52)) + [change(103, "dcw1Rate1", 80), change(337, "dcw1Level2", 70)], 1300),
        ("change-after-release", adsr("dca1", "99/99s,25/0"),
         notes((20, 300, 60), (20, 1200, 64)) + [change(400, "dca1Rate2", 90), change(640, "dca1Rate2", 5)], 1600),
        ("change-pitch-envelope", {**adsr("dco1", "70/40,30/70s,50/0"), "dco1Sustain": 2},
         notes((20, 800, 57)) + [change(211, "dco1Level2", 20), change(523, "dco1Rate2", 90)], 1200),
        ("change-end-step", tone("ELECTRIC PIANO"),
         notes((20, 1000, 60), (150, 1000, 67)) + [change(450, "dca1End", 2), change(451, "dca2Rate1", 60)], 1400),
        ("change-two-lines", tone("STRING SECTION"),
         notes((20, 1200, 50), (40, 1200, 57)) + [change(500, "dca2Level1", 40), change(800, "dcw2Rate2", 99)], 1600),
    ]
    return cases


def snap_events(events, rate):
    """(ms, message) -> (tick, frame, message), off the 512-frame starts of cmaj render's blocks
    (a parameter change keeps its frame: it is no MIDI event)."""
    out = []
    for ms, msg in events:
        tick = ms
        while not is_change(msg) and int(round(tick * rate / 1000)) % 512 == 0:
            tick += 1
        out.append((tick, int(round(tick * rate / 1000)), msg))
    return out


def automated_cmajor(patch, changes):
    """The patch's processor in a graph with a processor that sends it the
    parameter changes, each at the start of its frame."""
    source = patch.parent / "Ceezy.cmajor"
    text = source.read_text()
    if text.count("processor Ceezy  [[ main ]]") != 1:
        raise ValueError("processor Ceezy  [[ main ]] not found")
    text = text.replace("processor Ceezy  [[ main ]]", "processor Ceezy")
    # The host sets the endpoints of the main graph to their init values: the
    # graph has the processor's, with their annotations, forwarded to it
    panel = re.findall(r"^\s*(input (?:value|event) (?:float|bool)\s+(\w+)\s+\[\[.*?\]\];)", text, re.M)
    endpoints = sorted({e for _, e, _ in changes})
    lines = ["", "processor Automation", "{"]
    lines += [f"    output event float {e};" for e in endpoints]
    lines += ["", "    void main()", "    {", "        loop", "        {"]
    for frame, e, v in changes:
        lines.append(f"            if (frame == {frame}) {e} <- {v!r}f;")
    lines += ["            ++frame;", "            advance();", "        }", "    }", "", "    int frame;", "}", "",
              "graph Automated  [[ main ]]", "{",
              "    input event std::midi::Message midiIn;", "    output stream float<2> out;"]
    lines += [f"    {declaration}" for declaration, _ in panel]
    lines += ["", "    node ceezy = Ceezy;", "    node automation = Automation;", "",
              "    connection", "    {", "        midiIn -> ceezy.midiIn;"]
    lines += [f"        {name} -> ceezy.{name};" for _, name in panel]
    lines += [f"        automation.{e} -> ceezy.{e};" for e in endpoints]
    lines += ["        ceezy.out -> out;", "    }", "}", ""]
    source.write_text(text + "\n".join(lines))


def render_cmajor(settings, events, frames, rate, folder):
    patch = parity.patched_cmajor(settings, folder)
    changes = [(f, m[1], m[2]) for _, f, m in events if is_change(m)]
    if changes:
        automated_cmajor(patch, changes)
    parity.write_midi(folder / "notes.mid", [(t, m) for t, _, m in events if not is_change(m)],
                      parity.TICKS_PER_QUARTER, parity.TEMPO_US)
    out = folder / "cmajor.wav"
    subprocess.run([parity.CMAJ, "render", f"--length={frames}", f"--rate={rate}", "--channels=2",
                    f"--midi={folder / 'notes.mid'}", f"--output={out}", str(patch)],
                   check=True, capture_output=True)
    return parity.read_wav(out)[1]


def render_web(settings, events, frames, rate, folder):
    (folder / "case.json").write_text(json.dumps({
        "values": settings, "frames": frames, "sampleRate": rate,
        "events": [[f, *m, *([0] * (3 - len(m)))] if not is_change(m) else [f, m[1], m[2]]
                   for _, f, m in events]}))
    subprocess.run([NODE, str(ROOT / "tests" / "render-web.mjs"), str(folder / "case.json"),
                    str(folder / "web.f32")], check=True, cwd=ROOT)
    samples = array.array("f")
    samples.frombytes((folder / "web.f32").read_bytes())
    return [samples[0::2], samples[1::2]]


def render_juce(settings, events, frames, rate, folder):
    lines = [f"rate {rate}", f"frames {frames}"]
    lines += [f"value {k} {v!r}" for k, v in settings.items()]
    lines += ["event {} {} {} {}".format(f, *m, *([0] * (3 - len(m)))) if not is_change(m)
              else f"set {f} {m[1]} {m[2]!r}" for _, f, m in events]
    (folder / "case.txt").write_text("\n".join(lines) + "\n")
    subprocess.run([str(ROOT / "generated" / "engine-render"), str(folder / "case.txt"),
                    str(folder / "juce.f32")], check=True, cwd=ROOT)
    samples = array.array("f")
    samples.frombytes((folder / "juce.f32").read_bytes())
    return [samples[0::2], samples[1::2]]


def all_cases(only_web):
    out = []
    if not only_web:
        for c in parity.build_cases():
            events = []
            if c["wheel"] is not None:
                events.append((5, [0xE0, c["wheel"] & 0x7F, c["wheel"] >> 7]))
            for a, b, p, v in c["notes"]:
                events += [(a, [0x90, p, v]), (b, [0x80, p, 0])]
            out.append((c["name"], c["settings"], events, c["ms"], c["rate"]))
    out += [(f"web:{name}", s, e, ms, 48000) for name, s, e, ms in web_cases()]
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("-k", default="")
    parser.add_argument("--tolerance-db", type=float, default=-60.0)
    parser.add_argument("--json", type=pathlib.Path)
    parser.add_argument("--only-web", action="store_true", help="only the cases a Faust polyphonic host cannot play")
    parser.add_argument("--engine", choices=["web", "juce"], default="web",
                        help="web: the WASM modules in Node; juce: the C++ engine of the plugin")
    args = parser.parse_args()
    render = render_juce if args.engine == "juce" else render_web
    results, failures = [], 0
    for name, settings, events, ms, rate in all_cases(args.only_web):
        if args.k not in name:
            continue
        events = sorted(snap_events(events, rate), key=lambda e: e[0])
        frames = int(ms * rate / 1000)
        with tempfile.TemporaryDirectory() as tmp:
            folder = pathlib.Path(tmp)
            ref = render_cmajor(settings, events, frames, rate, folder)
            got = render(settings, events, frames, rate, folder)
            result = {"case": name, **parity.compare(ref, got)}
        if name in INFORMATIVE:
            results.append({**result, "informative": True})
            print(f"info {name:44s} peak {result['peak']:.3f}  max err {result['max_error_db']:7.1f} dB  "
                  f"rms err {result['rms_error_db']:7.1f} dB  (one noise per voice)", flush=True)
            continue
        ok = result["peak"] > 1e-4 and result["max_error_db"] <= args.tolerance_db
        failures += not ok
        results.append({**result, "pass": ok})
        print(f"{'ok' if ok else 'FAIL':4s} {name:44s} peak {result['peak']:.3f}  "
              f"max err {result['max_error_db']:7.1f} dB  rms err {result['rms_error_db']:7.1f} dB"
              f"  (frame {result['worst_frame']})", flush=True)
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(results, indent=1))
    judged = [r for r in results if not r.get("informative")]
    worst = max((r["max_error_db"] for r in judged), default=-math.inf)
    print(f"\n{len(judged) - failures}/{len(judged)} cases pass within {args.tolerance_db} dB "
          f"of the reference peak (worst {worst:.1f} dB)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
