#!/usr/bin/env python3
"""CPU comparison of the Cmajor ceezy and its Faust port.

The same four workloads (bench/workload.h) on every engine, 48 kHz, 512-frame
blocks, best of RUNS:

  Ahead-of-time C++ (bench/bench.cpp, clang++ -std=c++17 -O3, same harness):
    cmajor-cpp      `cmaj generate --target=cpp` of the original patch
    faust-cpp       `faust -lang cpp` of dsp/, hosted by juce/Source/CeezyEngine.h
    faustrs-cpp     `faust-rs -lang cpp` of dsp/, the same host (the JUCE plugin)
  JIT:
    cmajor-jit      `cmaj render` (LLVM); cost = render(L + 1 s) - render(1 s), so
                    the compilation and start-up cancel out (WAV writing stays)
    faustrs-cranelift / faustrs-llvm   faustprobe of faust-rs (--nvoices 8 --effect:
                    the Faust mydsp_poly host), its `--time` compute figure, at its
                    engines' default levels (the llvm row is skipped when that build
                    has no LLVM engine)
  WebAssembly:
    faustrs-wasm    web/dsp/*.wasm (make web) hosted by web/ceezy-engine.js in Node
                    (bench/wasm-bench.mjs), as the AudioWorklet runs them

The engines are given every parameter: the C++ of `cmaj generate` does not
apply the patch's init annotations (bench/gen_bench.py). The C++ and WASM rows
print the RMS of their output: they must render the same sound.

Writes test-results/bench.json and prints a Markdown table.
Usage: bench/run.py [--seconds 30] [--runs 5] [--skip-build] [--only ENGINE,...]
"""

import argparse
import json
import os
import pathlib
import platform
import re
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
BENCH = ROOT / "bench"
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(BENCH))
from ceezy_params import cmajor_parameters, faust_path  # noqa: E402
from wavio import write_midi  # noqa: E402
import parity  # noqa: E402  (patched_cmajor)
from gen_bench import WORKLOAD_TONES, faust_variants, tone_settings  # noqa: E402

RATE, BLOCK = 48000, 512
CMAJ = os.environ.get("CMAJ", "cmaj")
FAUST = os.environ.get("FAUST", "faust")
FAUSTPROBE = os.environ.get("FAUSTPROBE", "faustprobe")
NODE = os.environ.get("NODE", "node")
PARAMS = cmajor_parameters()


def workloads(frames):
    """The note sequences of bench/workload.h: (name, tone, [(frame, on, note, vel)])."""
    full = [(0, True, 48 + 3 * k, 100) for k in range(8)]
    lines = [(0, True, 48 + 4 * k, 100) for k in range(4)]
    bass, pattern = [], [36, 36, 48, 43, 36, 46, 48, 41]
    step, hold = RATE // 4, RATE // 5
    t, i = 0, 0
    while t + hold < frames:
        note = pattern[i % 8]
        bass += [(t // BLOCK * BLOCK, True, note, 100), ((t + hold) // BLOCK * BLOCK, False, note, 0)]
        t, i = t + step, i + 1
    return [("8-voices", 0, full), ("4-voices-2-lines", 1, lines), ("bass-line", 2, bass), ("idle", 0, [])]


def cpp_tags():
    return ["cmajor"] + [tag for tag, _, _ in faust_variants()]


def build_cpp():
    subprocess.run([sys.executable, "-I", str(BENCH / "gen_bench.py")], check=True, cwd=ROOT)
    (BENCH / "build").mkdir(exist_ok=True)
    common = ["clang++", "-std=c++17", "-O3", "-I", str(BENCH)]
    subprocess.run(common + ["-DENGINE_CMAJOR", str(BENCH / "bench.cpp"), "-o", str(BENCH / "build" / "bench-cmajor")],
                   check=True)
    for tag, _, _ in faust_variants():
        subprocess.run(common + ["-Wno-unused-parameter", "-DFAUSTFLOAT=float", "-DENGINE_FAUST", f"-DFAUST_TAG={tag}",
                                 "-I", str(BENCH / "generated" / tag), "-I", str(BENCH / "generated"),
                                 "-I", str(ROOT / "juce" / "Source"), str(BENCH / "bench.cpp"),
                                 "-o", str(BENCH / "build" / f"bench-{tag}")], check=True)


def run_cpp(seconds, runs, wanted):
    rows = []
    for tag in [t for t in cpp_tags() if wanted(f"{t}-cpp")]:
        out = subprocess.run([str(BENCH / "build" / f"bench-{tag}"), str(seconds), str(runs)],
                             check=True, capture_output=True, text=True).stdout
        rows += [json.loads(line) for line in out.splitlines() if line.startswith("{")]
    return rows


def midi_ticks(events):
    """Frames to 1 ms ticks (48 frames), off the 512-frame block starts at which
    `cmaj render` drops or delays an event (cmajor-lang/cmajor#148)."""
    out = []
    for f, on, note, vel in events:
        tick = f // 48
        while tick * 48 % 512 == 0:
            tick += 1
        out.append((tick, [0x90 if on else 0x80, note, vel]))
    return out


def cmajor_jit(name, tone, events, seconds, runs):
    with tempfile.TemporaryDirectory() as tmp:
        folder = pathlib.Path(tmp)
        patch = parity.patched_cmajor(tone_settings(WORKLOAD_TONES[tone]), folder)
        write_midi(folder / "w.mid", midi_ticks(events), 500, 500000)

        def render(frames):
            best = float("inf")
            for _ in range(runs):
                start = time.perf_counter()
                subprocess.run([CMAJ, "render", f"--length={frames}", f"--rate={RATE}", "--channels=2",
                                f"--blockSize={BLOCK}", f"--midi={folder / 'w.mid'}",
                                f"--output={folder / 'out.wav'}", str(patch)], check=True, capture_output=True)
                best = min(best, time.perf_counter() - start)
            return best

        short, long_ = RATE, int(RATE * (seconds + 1))
        elapsed = render(long_) - render(short)
    return {"engine": "cmajor-jit", "workload": name, "ns_per_frame": elapsed / (long_ - short) * 1e9,
            "core_percent": 100 * elapsed / seconds}


def faustprobe_jit(engine, extra, name, tone, events, seconds, runs):
    frames = int(RATE * seconds)
    values = tone_settings(WORKLOAD_TONES[tone])
    command = [FAUSTPROBE, *extra, "--nvoices", "8", "--effect", str(ROOT / "dsp" / "effect.dsp"),
               "--block", str(BLOCK), "--sr", str(RATE), "-n", str(frames), "--time", "--quiet"]
    for p in PARAMS:
        command += ["--set", f"{faust_path(p)}={values[p['id']]}"]
    ons, notes = {}, []
    for f, on, note, vel in events:
        if on:
            ons[note] = (f, vel)
        else:
            start, v = ons.pop(note)
            notes.append((note, v, start, f))
    notes += [(note, v, start, frames) for note, (start, v) in ons.items()]
    for note, vel, start, end in notes:
        command += ["--note", f"{note}:{vel}@{start}..{end}"]
    command.append(str(ROOT / "dsp" / "ceezy.dsp"))
    best = float("inf")
    for _ in range(runs):
        out = subprocess.run(command, capture_output=True, text=True, cwd=ROOT)
        text = out.stdout + out.stderr
        if out.returncode != 0:
            if "llvm" in text.lower() and "feature" in text.lower() or "not in this build" in text:
                print(f"{engine}: skipped, {text.strip().splitlines()[-1]}", file=sys.stderr)
                return None
            raise RuntimeError(f"{engine}: exit {out.returncode}\n{text}")
        match = re.search(r"compute ([\d.]+) (ms|s|us)", text)
        if not match:
            raise RuntimeError(f"{engine}: no compute time in\n{text}")
        scale = {"s": 1.0, "ms": 1e-3, "us": 1e-6}[match.group(2)]
        best = min(best, float(match.group(1)) * scale)
    return {"engine": engine, "workload": name, "ns_per_frame": best / frames * 1e9,
            "core_percent": 100 * best / seconds}


def wasm(seconds, runs):
    frames = int(RATE * seconds)
    spec = [{"name": name, "values": tone_settings(WORKLOAD_TONES[tone]), "frames": frames,
             "events": [[f, 0x90 if on else 0x80, note, vel] for f, on, note, vel in events]}
            for name, tone, events in workloads(frames)]
    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp) / "workloads.json"
        path.write_text(json.dumps(spec))
        out = subprocess.run([NODE, str(BENCH / "wasm-bench.mjs"), str(path), str(runs)],
                             check=True, capture_output=True, text=True, cwd=ROOT).stdout
    return [json.loads(line) for line in out.splitlines() if line.startswith("{")]


def version(command):
    try:
        out = subprocess.run(command, capture_output=True, text=True, check=True)
        return (out.stdout + out.stderr).strip().splitlines()[0]
    except (OSError, subprocess.CalledProcessError, IndexError) as error:
        return f"unavailable: {error}"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--seconds", type=float, default=30.0)
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--only", help="comma-separated engines to run, all by default")
    args = parser.parse_args()
    only = set(args.only.split(",")) if args.only else None
    wanted = lambda engine: only is None or engine in only

    if not args.skip_build:
        build_cpp()
    rows = run_cpp(args.seconds, args.runs, wanted)
    frames = int(RATE * args.seconds)
    skipped = set()
    for name, tone, events in workloads(frames):
        if wanted("cmajor-jit"):
            rows.append(cmajor_jit(name, tone, events, args.seconds, args.runs))
        for engine in ("cranelift", "llvm"):
            if wanted(f"faustrs-{engine}") and engine not in skipped:
                row = faustprobe_jit(f"faustrs-{engine}", ["--engine", engine], name, tone, events,
                                     args.seconds, args.runs)
                if row is None:
                    skipped.add(engine)
                else:
                    rows.append(row)
    if wanted("faustrs-wasm"):
        rows += wasm(args.seconds, args.runs)

    machine = f"{platform.machine()} {platform.mac_ver()[0] or platform.platform()}"
    tools = {"cmaj": version([CMAJ, "version"]), "faust": version([FAUST, "--version"]),
             "faust-rs": version(["faust-rs", "--version"]), "faustprobe": version([FAUSTPROBE, "--version"]),
             "clang++": version(["clang++", "--version"]), "node": version([NODE, "--version"])}
    result = {"machine": machine, "seconds": args.seconds, "runs": args.runs, "tools": tools, "rows": rows}
    target = ROOT / "test-results" / ("bench.json" if only is None else "bench-only.json")
    target.parent.mkdir(exist_ok=True)
    target.write_text(json.dumps(result, indent=1))

    engines = list(dict.fromkeys(r["engine"] for r in rows))
    names = list(dict.fromkeys(r["workload"] for r in rows))
    cell = {(r["engine"], r["workload"]): r for r in rows}
    print(f"\n{machine}, {args.seconds:g} s per run, best of {args.runs}; "
          "ns per frame (% of one core at 48 kHz)\n")
    print("| engine | " + " | ".join(names) + " |")
    print("| --- |" + " --- |" * len(names))
    for e in engines:
        print(f"| {e} | " + " | ".join(
            f"{cell[(e, n)]['ns_per_frame']:.0f} ({cell[(e, n)]['core_percent']:.2f} %)"
            if (e, n) in cell else "—" for n in names) + " |")
    print("\nRMS (left channel):")
    for e in engines:
        if any("rms" in cell.get((e, n), {}) for n in names):
            print(f"  {e:14s} " + "  ".join(f"{n} {cell[(e, n)]['rms']:.6f}" for n in names if "rms" in cell.get((e, n), {})))


if __name__ == "__main__":
    main()
