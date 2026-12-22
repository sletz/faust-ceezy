"""The 144 parameters of the Cmajor patch, read from its endpoint annotations.

`reference/ceezy/patch/Ceezy.cmajor` is the single source of truth for names,
ranges and defaults: the parity tests derive both the Cmajor and the Faust
side from it, `check_faust_params()` verifies that `dsp/ceezy.dsp` and
`dsp/effect.dsp` expose the same controls, and `check_web_params()` that the
table the web and JUCE hosts read (`web/ceezy-params.json`) is the same.

Usage: python3 scripts/ceezy_params.py [--write-web]
"""

import json
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
CMAJOR_SOURCE = ROOT / "reference" / "ceezy" / "patch" / "Ceezy.cmajor"
WEB_PARAMS = ROOT / "web" / "ceezy-params.json"

_ENDPOINT = re.compile(r"input (event|value) (float|bool)\s+(\w+)\s+\[\[\s*(.*?)\s*\]\];")
_FIELD = re.compile(r'(\w+)\s*:\s*("[^"]*"|-?[\d.]+|true|false)')


def cmajor_parameters(source=CMAJOR_SOURCE):
    """[{id, name, group, min, max, step, init, kind, items}] in declaration order.
    kind: 'float', 'bool' or 'enum' (a text annotation: an index 0..N-1)."""
    params = []
    for _io, typ, endpoint, annotation in _ENDPOINT.findall(pathlib.Path(source).read_text()):
        fields = {}
        for k, v in _FIELD.findall(annotation):
            fields[k] = v.strip('"') if v.startswith('"') else (
                1.0 if v == "true" else 0.0 if v == "false" else float(v))
        flags = re.findall(r"(?:^|,)\s*(boolean|automatable: false)", annotation)
        p = {"id": endpoint, "name": fields["name"], "group": fields.get("group", ""),
             "init": float(fields.get("init", 0.0)), "items": None,
             "automatable": "automatable: false" not in annotation}
        if typ == "bool" or "boolean" in flags:
            p.update(kind="bool", min=0.0, max=1.0, step=1.0)
        elif "text" in fields:
            items = fields["text"].split("|")
            p.update(kind="enum", min=0.0, max=float(len(items) - 1), step=1.0, items=items)
        else:
            p.update(kind="float", min=fields["min"], max=fields["max"], step=fields.get("step", 0.0))
        if "unit" in fields:
            p["unit"] = fields["unit"]
        params.append(p)
    return params


def faust_label(param):
    return param["name"].replace(" ", "_")


def faust_path(param):
    """The faustprobe path of a parameter: Volume lives in the effect."""
    return ("/effect/" if param["id"] == "volume" else "/Ceezy/") + faust_label(param)


def list_faust_params(faustprobe, dsp):
    out = subprocess.run([faustprobe, "--list-params", str(dsp)], check=True,
                         capture_output=True, text=True, cwd=ROOT).stdout
    rows = {}
    for line in out.splitlines()[1:]:
        cols = line.split()
        if len(cols) == 6:
            rows[cols[0]] = tuple(float(c) for c in cols[2:])
    return rows


# Controls of the voice that are not parameters of the patch: what a host
# sets (the note, the gate, the two flags of the allocation) and the MIDI
# pitch wheel, which Cmajor reads from its MIDI input.
VOICE_CONTROLS = {"/Ceezy/key", "/Ceezy/gate", "/Ceezy/damp", "/Ceezy/glides", "/Ceezy/Pitch_Wheel",
                  "/Ceezy/sync", "/Ceezy/vibrato_phase", "/Ceezy/vibrato_wait", "/Ceezy/follow_count", "/Ceezy/noise_sync",
                  "/Ceezy/noise_seed_hi", "/Ceezy/noise_seed_lo", "/Ceezy/noise_stride"}


def check_faust_params(faustprobe="faustprobe"):
    """Returns a list of mismatches between the Cmajor annotations and Faust."""
    faust = {**list_faust_params(faustprobe, ROOT / "dsp" / "ceezy.dsp"),
             **list_faust_params(faustprobe, ROOT / "dsp" / "effect.dsp")}
    errors = []
    known = set(VOICE_CONTROLS)
    for p in cmajor_parameters():
        path = faust_path(p)
        known.add(path)
        if path not in faust:
            errors.append(f"{p['id']}: no Faust control {path}")
            continue
        init, lo, hi, _step = faust[path]
        if (init, lo, hi) != (p["init"], p["min"], p["max"]):
            errors.append(f"{p['id']}: Cmajor init/min/max {p['init']}/{p['min']}/{p['max']}, "
                          f"Faust {init}/{lo}/{hi}")
    errors += [f"{path}: a Faust control the patch does not have" for path in faust if path not in known]
    return errors


def web_table():
    return [{k: p[k] for k in ("id", "name", "group", "kind", "min", "max", "step", "init", "items")}
            | {"path": faust_path(p), "automatable": p["automatable"]}
            for p in cmajor_parameters()]


def check_web_params():
    if not WEB_PARAMS.exists():
        return [f"{WEB_PARAMS.relative_to(ROOT)} missing: python3 scripts/ceezy_params.py --write-web"]
    if json.loads(WEB_PARAMS.read_text()) != web_table():
        return [f"{WEB_PARAMS.relative_to(ROOT)} differs from the Cmajor annotations: "
                "python3 scripts/ceezy_params.py --write-web"]
    return []


if __name__ == "__main__":
    import os
    if "--write-web" in sys.argv:
        WEB_PARAMS.parent.mkdir(parents=True, exist_ok=True)
        WEB_PARAMS.write_text(json.dumps(web_table(), indent=1) + "\n")
    problems = check_faust_params(os.environ.get("FAUSTPROBE", "faustprobe")) + check_web_params()
    print("\n".join(problems) or f"{len(cmajor_parameters())} parameters match")
    raise SystemExit(1 if problems else 0)
