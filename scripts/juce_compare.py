#!/usr/bin/env python3
"""Compare the 32 tones rendered through the plugin (CeezySnapshot,
<dir>/<index>.f32) with the same tones rendered by its engine alone
(generated/engine-render --tones): the same C++ on both sides, so the samples
must be identical; any difference comes from the host parameters, the
programs or the MIDI path of the plugin.

    python3 scripts/juce_compare.py test-results/juce/render test-results/juce/engine
"""
import array
import math
import pathlib
import sys


def main(a, b):
    bad = 0
    for i in range(32):
        x = array.array("f", (pathlib.Path(a) / f"{i}.f32").read_bytes())
        y = array.array("f", (pathlib.Path(b) / f"{i}.f32").read_bytes())
        if x == y:
            continue
        bad += 1
        peak = max((abs(v) for v in y), default=0.0)
        err = max((abs(p - q) for p, q in zip(x, y)), default=math.inf) if len(x) == len(y) else math.inf
        db = 20 * math.log10(err / peak) if peak > 0 and 0 < err < math.inf else math.inf
        print(f"tone {i:2d}: differs (lengths {len(x)}/{len(y)}, max error {db:.1f} dB of the peak)")
    print(f"{32 - bad}/32 tones identical through the plugin and through the engine alone")
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1], sys.argv[2]))
