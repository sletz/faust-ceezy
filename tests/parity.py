#!/usr/bin/env python3
"""Differential test: the Faust port vs the original Cmajor patch.

For every case, the original `reference/ceezy/patch/Ceezy.cmajor` is
rendered with `cmaj render` (its parameter defaults rewritten to the case's
settings, notes and pitch wheel given as a MIDI file) and `dsp/ceezy.dsp`
with faustprobe (the same settings through --set, the same notes through
--note, 8 voices, `dsp/effect.dsp` on their sum). Both run in single
precision. A case passes when the largest sample difference stays 60 dB
under the reference peak (--tolerance-db).

The cases are those a Faust polyphonic host plays as the Cmajor processor
does: notes that never take a sounding voice (Cmajor damps it first, the
Faust host lets the gate fall for half a block), no solo, no more notes than
the processor has voices (four with two lines). Those are tested on the web
engine, which allocates the voices as Cmajor does (tests/web_parity.py).

Usage: tests/parity.py [-k SUBSTRING] [--keep DIR] [--tolerance-db -60] [--json FILE]
Environment: CMAJ, FAUSTPROBE (default: from PATH).
"""

import argparse
import json
import math
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
from ceezy_params import cmajor_parameters, faust_path, check_faust_params  # noqa: E402
from wavio import read_wav, write_midi  # noqa: E402

CMAJ = os.environ.get("CMAJ", "cmaj")
FAUSTPROBE = os.environ.get("FAUSTPROBE", "faustprobe")
PARAMS = {p["id"]: p for p in cmajor_parameters()}
TONES = json.loads((ROOT / "presets" / "tones.json").read_text())

# MIDI timing: 500 ticks per quarter at 0.5 s per quarter = one tick per
# millisecond, which cmaj converts to frames without rounding at 48 and 96 kHz
# (and 44.1 frames a tick at 44.1 kHz, rounded the same way on both sides).
TICKS_PER_QUARTER, TEMPO_US = 500, 500000


def frames_per_tick(rate):
    return rate / 1000.0


def avoid_cmaj_block_starts(frame, step):
    """cmaj render drops a MIDI event that falls exactly on the start of one of
    its 512-frame blocks (cmajor-lang/cmajor#148): move it by one grid step."""
    return frame + step if frame % 512 == 0 else frame


def snap(notes, rate):
    """Note times in milliseconds -> (tick, frame) pairs on the grid both engines share."""
    fpt = frames_per_tick(rate)
    out = []
    for on, off, pitch, vel in notes:
        pair = []
        for ms in (on, off):
            tick = ms
            while int(round(tick * fpt)) % 512 == 0:
                tick += 1
            pair.append((tick, int(round(tick * fpt))))
        out.append((pair[0], pair[1], pitch, vel))
    return out


def tone(name):
    return next(t["values"] for t in TONES if t["name"] == name)


def case(name, settings=None, notes=None, ms=600, rate=48000, wheel=None):
    """notes: [(on_ms, off_ms, pitch)]; wheel: a 14-bit pitch wheel value sent before them."""
    notes = notes if notes is not None else [(20, 300, 60)]
    return {"name": name, "settings": settings or {}, "notes": [(a, b, p, 100) for a, b, p in notes],
            "ms": ms, "rate": rate, "wheel": wheel}


def envelope(prefix, steps):
    """{prefixRate1: r, prefixLevel1: l, ..., Sustain, End} from 'r/l,r/ls,...' (CeezyPanel::makeTone)."""
    values, sustain = {}, 0
    parts = steps.split(",")
    for i, step in enumerate(parts):
        rate, level = step.split("/")
        values[f"{prefix}Rate{i + 1}"] = float(rate)
        values[f"{prefix}Level{i + 1}"] = float(level.rstrip("s"))
        if step.endswith("s"):
            sustain = i + 1
    values[f"{prefix}Sustain"] = float(sustain)
    values[f"{prefix}End"] = float(len(parts))
    return values


def build_cases():
    cases = []
    phrase = [(20, 500, 48), (700, 1200, 55), (1400, 1900, 64), (2100, 2700, 36)]
    chord = [(20, 900, p) for p in (48, 55, 60, 64)]

    # The 32 tones of the preset and internal memories.
    # A noise tone in a chord: informative_cases().
    for t in TONES:
        label = f"{t['bank']}{t['number']:02d}-{t['name'].replace(' ', '_')}"
        cases.append(case(label + "-phrase", t["values"], phrase, 3600))
        if not t["values"]["noise"]:
            cases.append(case(label + "-chord", t["values"], chord, 2200))

    # Every wave against every second wave, the bend moving through its range.
    sweep = {**envelope("dcw1", "30/99,40/0s,60/0"), **envelope("dca1", "99/99s,70/0")}
    for first in range(8):
        for second in range(9):
            cases.append(case(f"wave{first}-second{second}",
                              {**sweep, "dco1WaveFirst": first, "dco1WaveSecond": second},
                              [(20, 400, 45)], 600))

    two = {"dco2WaveFirst": 3, **envelope("dcw2", "50/80,40/20s,60/0"), **envelope("dca2", "80/95s,60/0")}
    for select in range(4):
        for ring in (0, 1):
            cases.append(case(f"line-select{select}-ring{ring}",
                              {**two, "lineSelect": select, "ring": ring, "detuneNote": 7},
                              [(20, 500, 57)], 800))
        cases.append(case(f"line-select{select}-noise", {**two, "lineSelect": select, "noise": 1},
                          [(20, 500, 50)], 800))
    for polarity in (0, 1):
        for octave, note, fine in ((0, 0, 1), (0, 0, 16), (0, 0, 60), (1, 0, 0), (3, 11, 60), (2, 5, 31)):
            cases.append(case(f"detune{'+-'[polarity]}{octave}-{note}-{fine}",
                              {"lineSelect": 3, "detunePolarity": polarity, "detuneOctave": octave,
                               "detuneNote": note, "detuneFine": fine}, [(20, 400, 60)], 600))

    # Key follow: the volume's rates and the bend's levels, low to high keys.
    keys = [(20, 250, 24), (300, 550, 48), (600, 850, 72), (900, 1150, 96), (1200, 1450, 110)]
    for follow in range(10):
        cases.append(case(f"dca-key-follow{follow}",
                          {"dca1KeyFollow": follow, **envelope("dca1", "70/99,50/60s,55/0")}, keys, 1700))
        cases.append(case(f"dcw-key-follow{follow}",
                          {"dcw1KeyFollow": follow, **envelope("dcw1", "60/99,50/50s,55/0")}, keys, 1700))

    # The pitch envelope, in sixteenths and whole tones; the multiples and levels.
    for levels in ("99/16,50/0", "70/64,40/66s,60/0", "40/99,30/30s,50/0", "99/63,99/0"):
        cases.append(case(f"dco-envelope-{levels.replace('/', '_').replace(',', '-')}",
                          envelope("dco1", levels), [(20, 600, 52)], 1000))
    for multiple in range(9):
        cases.append(case(f"multiple{multiple}", {"line1Multiple": multiple, "line1Level": 10 + 10 * (multiple % 9)},
                          [(20, 300, 64)], 500))

    # Steps: no sustain, short and long envelopes, release in the attack, retriggers.
    cases += [
        case("no-sustain", {**envelope("dca1", "60/99,50/40,40/0"), **envelope("dcw1", "70/99,40/0")},
             [(20, 900, 55)], 1400),
        case("end-step", {"dca1End": 2, "dcw1End": 1, "dco1End": 1}, [(20, 300, 55)], 500),
        case("eight-steps", envelope("dca1", "90/99,80/40,70/90,60/30,50/80,40/20,30/70s,70/0"),
             [(20, 2500, 55)], 3200),
        case("sustain-last", envelope("dca1", "60/99,50/50,40/70s"), [(20, 700, 55)], 1200),
        case("release-in-attack", envelope("dca1", "70/99s,60/0"), [(20, 60, 55)], 600),
        case("retrigger-same-note", {}, [(20, 200, 60), (260, 500, 60), (560, 800, 60)], 1100),
        case("slow-release", envelope("dca1", "99/99s,10/0"), [(20, 200, 60)], 3000),
        case("dca-level-1", envelope("dca1", "99/1s,50/0"), [(20, 300, 60)], 600),
    ]

    # Portamento between successive notes of one voice, and the glide times.
    for time in (0, 3, 20, 50, 80, 99):
        cases.append(case(f"portamento{time}", {"portamentoOn": 1, "portamentoTime": time,
                                                **envelope("dca1", "99/99s,99/0")},
                          [(20, 400, 48), (600, 1000, 60), (1200, 1600, 43)], 1900))

    # Vibrato: waves, delay, rate, depth (on a single note and a chord struck together).
    for wave in range(4):
        cases.append(case(f"vibrato-wave{wave}", {"vibratoOn": 1, "vibratoWave": wave, "vibratoRate": 70,
                                                 "vibratoDepth": 40}, [(20, 900, 60)], 1100))
    cases += [
        case("vibrato-delay", {"vibratoOn": 1, "vibratoDelay": 60, "vibratoRate": 60, "vibratoDepth": 30},
             [(20, 1500, 60)], 1700),
        case("vibrato-max", {"vibratoOn": 1, "vibratoRate": 99, "vibratoDepth": 99}, [(20, 600, 60)], 800),
        case("vibrato-min", {"vibratoOn": 1, "vibratoRate": 0, "vibratoDepth": 0}, [(20, 600, 60)], 800),
        case("vibrato-chord", {"vibratoOn": 1, "vibratoRate": 50, "vibratoDepth": 20},
             [(20, 900, p) for p in (48, 52, 55)], 1100),
        case("vibrato-off-settings", {"vibratoRate": 70, "vibratoDepth": 99}, [(20, 400, 60)], 600),
    ]

    # Tuning: master tune, transpose, octave, the bend parameter and range, the MIDI wheel.
    cases += [
        case("master-tune+100", {"masterTune": 100}), case("master-tune-37", {"masterTune": -37}),
        case("transpose-5", {"keyTranspose": -5}), case("transpose+6", {"keyTranspose": 6}),
        case("octave-1", {"octave": -1, "dca1KeyFollow": 5}), case("octave+1", {"octave": 1, "dcw1KeyFollow": 5}),
        case("pitch-bend0-range12", {"pitchBend": 0, "bendRange": 12}),
        case("pitch-bend0.8-range2", {"pitchBend": 0.8}),
        case("pitch-wheel-up", {"bendRange": 7}, wheel=16383),
        case("pitch-wheel-down", {"bendRange": 3}, wheel=1000),
        case("volume0.3", {"volume": 0.3}), case("volume1", {"volume": 1}),
        case("extreme-notes", {}, [(20, 200, 0), (300, 500, 127), (600, 800, 21), (900, 1100, 108)], 1300),
        case("highest-resonance", {"dco1WaveFirst": 7, "octave": 1, "keyTranspose": 6}, [(20, 300, 120)], 500),
    ]

    # Other sample rates.
    for rate in (44100, 96000):
        for name in ("BRASS ENSEMBLE", "ELECTRIC PIANO", "RESO BASS", "BELLS"):
            cases.append(case(f"{name.replace(' ', '_')}-{rate}", tone(name), phrase[:2], 1400, rate))
        cases.append(case(f"portamento-{rate}", {"portamentoOn": 1}, [(20, 400, 48), (600, 1000, 60)], 1200, rate))
        cases.append(case(f"vibrato-{rate}", {"vibratoOn": 1, "vibratoRate": 60, "vibratoDepth": 30},
                          [(20, 1000, 48)], 1200, rate))
    return cases


def informative_cases():
    """Known differences (README), measured but not judged: one random state
    and one vibrato for the processor in Cmajor, one per voice here."""
    return [
        case("noise-drum-chord (one noise per voice)", tone("NOISE DRUM"),
             [(20, 900, p) for p in (48, 55, 60, 64)], 2200),
        case("vibrato-overlap (one vibrato per voice)", {"vibratoOn": 1, "vibratoRate": 60, "vibratoDepth": 30},
             [(20, 400, 48), (600, 1000, 60)], 1200),
    ]


def endpoint_value(param, value):
    if param["kind"] == "bool":
        return "true" if value else "false"
    return repr(float(value))


def patched_cmajor(settings, folder):
    """A copy of the patch with the init annotations of its endpoints replaced by the case's settings."""
    source = ROOT / "reference" / "ceezy" / "patch"
    text = (source / "Ceezy.cmajor").read_text()
    for endpoint, value in settings.items():
        pattern = re.compile(r"(input (?:event|value) (?:float|bool)\s+" + endpoint
                             + r"\s+\[\[.*?init:\s*)(-?[\d.]+|true|false)")
        text, n = pattern.subn(lambda m: m.group(1) + endpoint_value(PARAMS[endpoint], value), text)
        if n != 1:
            raise ValueError(f"unknown endpoint {endpoint}")
    (folder / "Ceezy.cmajor").write_text(text)
    shutil.copy(source / "Ceezy.cmajorpatch", folder / "Ceezy.cmajorpatch")
    return folder / "Ceezy.cmajorpatch"


def render_cmajor(c, notes, frames, folder):
    patch = patched_cmajor(c["settings"], folder)
    events = []
    if c["wheel"] is not None:
        events.append((5, [0xE0, c["wheel"] & 0x7F, c["wheel"] >> 7]))
    for (on, _), (off, _), pitch, vel in notes:
        events += [(on, [0x90, pitch, vel]), (off, [0x80, pitch, 0])]
    events.sort(key=lambda e: e[0])
    write_midi(folder / "notes.mid", events, TICKS_PER_QUARTER, TEMPO_US)
    out = folder / "cmajor.wav"
    subprocess.run([CMAJ, "render", f"--length={frames}", f"--rate={c['rate']}", "--channels=2",
                    f"--midi={folder / 'notes.mid'}", f"--output={out}", str(patch)],
                   check=True, capture_output=True)
    return read_wav(out)[1]


def faust_command(c, notes, frames, out):
    command = [FAUSTPROBE, "--nvoices", "8", "--effect", str(ROOT / "dsp" / "effect.dsp"),
               "--sr", str(c["rate"]), "-n", str(frames), "--quiet", "--out", str(out)]
    for endpoint, value in c["settings"].items():
        command += ["--set", f"{faust_path(PARAMS[endpoint])}={float(value)}"]
    if c["wheel"] is not None:
        command += ["--set", f"/Ceezy/Pitch_Wheel={(c['wheel'] - 8192) / 8192}"]
    for (_, on), (_, off), pitch, vel in notes:
        command += ["--note", f"{pitch}:{vel}@{on}..{off}"]
    return command + [str(ROOT / "dsp" / "ceezy.dsp")]


def render_faust(c, notes, frames, folder):
    out = folder / "faust.wav"
    subprocess.run(faust_command(c, notes, frames, out), check=True, capture_output=True, cwd=ROOT)
    return read_wav(out)[1]


def compare(reference, candidate):
    """Largest and rms difference over both channels, in dB of the reference's peak."""
    peak, worst, where, total, count = 0.0, 0.0, 0, 0.0, 0
    for ref, got in zip(reference, candidate):
        n = min(len(ref), len(got))
        peak = max(peak, max(abs(x) for x in ref[:n]))
        for i in range(n):
            e = abs(ref[i] - got[i])
            total += e * e
            if e > worst:
                worst, where = e, i
        count += n
    db = (lambda x: 20 * math.log10(x / peak) if x > 0 and peak > 0 else -math.inf)
    return {"peak": peak, "max_error_db": db(worst), "rms_error_db": db(math.sqrt(total / count)),
            "worst_frame": where}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("-k", default="", help="only run cases whose name contains this")
    parser.add_argument("--keep", type=pathlib.Path, help="keep the renders in this folder")
    parser.add_argument("--tolerance-db", type=float, default=-60.0)
    parser.add_argument("--json", type=pathlib.Path, help="write the results as JSON")
    args = parser.parse_args()

    mismatches = check_faust_params(FAUSTPROBE)
    if mismatches:
        print("parameter mismatch:\n  " + "\n  ".join(mismatches))
        return 1

    results, failures = [], 0
    informative = {c["name"] for c in informative_cases()}
    for c in build_cases() + informative_cases():
        if args.k not in c["name"]:
            continue
        notes = snap(c["notes"], c["rate"])
        frames = int(c["ms"] * c["rate"] / 1000)
        with tempfile.TemporaryDirectory() as tmp:
            folder = pathlib.Path(tmp)
            ref = render_cmajor(c, notes, frames, folder)
            got = render_faust(c, notes, frames, folder)
            result = {"case": c["name"], "rate": c["rate"], **compare(ref, got)}
            if args.keep:
                target = args.keep / c["name"]
                target.mkdir(parents=True, exist_ok=True)
                for f in ("cmajor.wav", "faust.wav", "notes.mid"):
                    shutil.copy(folder / f, target / f)
        if c["name"] in informative:
            results.append({**result, "informative": True})
            print(f"info {c['name']:44s} peak {result['peak']:.3f}  max err {result['max_error_db']:7.1f} dB  "
                  f"rms err {result['rms_error_db']:7.1f} dB", flush=True)
            continue
        ok = result["peak"] > 1e-4 and result["max_error_db"] <= args.tolerance_db
        failures += not ok
        results.append({**result, "pass": ok})
        print(f"{'ok' if ok else 'FAIL':4s} {c['name']:44s} peak {result['peak']:.3f}  "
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
