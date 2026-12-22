"""The tones of ceezy's memories, as its panel makes them (CeezyPanel.cpp).

The 16 preset tones (`presetTones`) and the 16 tones the internal memory
starts with (the CeezyPanel constructor) are descriptions: the parameters
that differ from an initialized tone, an envelope written as its steps
`rate/level`, the one ending in `s` the sustain step and the last one the
end step (CeezyPanel::makeTone). This script reads them from the C++ source
and writes `presets/tones.json`: for each tone, its bank, number, name and the
value of every tone parameter (CeezyPanel::getToneParameterIDs()), which the
parity tests, the web page and the JUCE plugin share.

Usage: python3 scripts/ceezy_presets.py [--check]
"""

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
from ceezy_params import cmajor_parameters  # noqa: E402

PANEL = ROOT / "reference" / "ceezy" / "source" / "CeezyPanel.cpp"
OUT = ROOT / "presets" / "tones.json"


def tone_parameter_ids():
    """CeezyPanel::getToneParameterIDs()."""
    ids = ["lineSelect", "octave", "ring", "noise", "detunePolarity", "detuneOctave", "detuneNote",
           "detuneFine", "vibratoWave", "vibratoDelay", "vibratoRate", "vibratoDepth"]
    for line in (1, 2):
        ids += [f"dco{line}WaveFirst", f"dco{line}WaveSecond", f"dcw{line}KeyFollow",
                f"dca{line}KeyFollow", f"line{line}Level", f"line{line}Multiple"]
        for envelope in ("dco", "dcw", "dca"):
            prefix = f"{envelope}{line}"
            ids += [f"{prefix}Rate{s}" for s in range(1, 9)]
            ids += [f"{prefix}Level{s}" for s in range(1, 9)]
            ids += [f"{prefix}Sustain", f"{prefix}End"]
    return ids


def make_tone(description, initial):
    """CeezyPanel::makeTone()."""
    result = dict(initial)
    for token in description.split():
        key, value = token.split("=", 1)
        if "/" not in value:
            assert key in result, key
            result[key] = float(value)
            continue
        steps = value.split(",")
        sustain = 0
        for index, step in enumerate(steps):
            rate, level = step.split("/")
            result[f"{key}Rate{index + 1}"] = float(rate)
            result[f"{key}Level{index + 1}"] = float(level.rstrip("s"))
            if step.endswith("s"):
                sustain = index + 1
        result[f"{key}Sustain"] = float(sustain)
        result[f"{key}End"] = float(len(steps))
    return result


def tones():
    defaults = {p["id"]: p["init"] for p in cmajor_parameters()}
    initial = {i: defaults[i] for i in tone_parameter_ids()}
    source = PANEL.read_text()
    table = source[source.index("presetTones[] = {"):source.index("};", source.index("presetTones[] = {"))]
    presets = re.findall(r'\{\s*"([^"]+)",\s*"([^"]*)"\s*\}', table)
    assert len(presets) == 16, len(presets)
    result = [{"bank": "preset", "number": n + 1, "name": name, "values": make_tone(desc, initial)}
              for n, (name, desc) in enumerate(presets)]
    # The constructor: "dco1WaveFirst=" + (index % 8) + " dcw1=85/99,55/60s,55/0 dca1=95/99s,62/0"
    # + (index < 8 ? "" : " lineSelect=3 detuneFine=12")
    assert 'dcw1=85/99,55/60s,55/0 dca1=95/99s,62/0' in source and 'lineSelect=3 detuneFine=12' in source
    waves = ["SAWTOOTH", "SQUARE", "PULSE", "DOUBLE SINE", "SAW PULSE", "RESONANCE I",
             "RESONANCE II", "RESONANCE III"]
    for index in range(16):
        desc = (f"dco1WaveFirst={index % 8} dcw1=85/99,55/60s,55/0 dca1=95/99s,62/0"
                + ("" if index < 8 else " lineSelect=3 detuneFine=12"))
        result.append({"bank": "internal", "number": index + 1,
                       "name": waves[index % 8] + ("" if index < 8 else " 1+1'"),
                       "values": make_tone(desc, initial)})
    return result


if __name__ == "__main__":
    text = json.dumps(tones(), indent=1) + "\n"
    if "--check" in sys.argv:
        ok = OUT.exists() and OUT.read_text() == text
        print("presets/tones.json is up to date" if ok else "presets/tones.json is stale: make presets")
        raise SystemExit(0 if ok else 1)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(text)
    print(f"{OUT.relative_to(ROOT)}: {len(tones())} tones")
