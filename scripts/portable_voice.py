#!/usr/bin/env python3
"""Writes the voice without `ondemand`, for a Faust compiler that does not have
the primitive (faust 2.98 has not): line 2 computed on every frame, as before
dsp/ceezy.dsp clocked it. The outputs are the same whenever the tone keeps its
number of lines from one note to the next; compile it with `-I dsp`.

    python3 scripts/portable_voice.py OUT.dsp
"""

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
CLOCKED = ": ondemand(line(1));"
ALWAYS = ": (!, line(1));"


def portable_voice():
    text = (ROOT / "dsp" / "ceezy.dsp").read_text()
    if text.count(CLOCKED) != 1:
        sys.exit(f"dsp/ceezy.dsp: expected one `{CLOCKED}`")
    return text.replace(CLOCKED, ALWAYS)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = pathlib.Path(sys.argv[1])
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(portable_voice())
