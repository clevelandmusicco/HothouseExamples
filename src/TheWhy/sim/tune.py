#!/usr/bin/env python3
"""Grid search over Variant overrides against the refs from `muffsim.py refs`.

usage: tune.py <variant> field=v1,v2,... [field=v1,v2,...]
Prints level error and second/third harmonic error for every combination.
"""

import itertools
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import muffsim as m  # noqa: E402


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in m.VARIANTS:
        print(__doc__)
        sys.exit(1)
    variant = sys.argv[1]
    grid = [a.split("=") for a in sys.argv[2:]]
    names = [g[0] for g in grid]
    values = [[float(x) for x in g[1].split(",")] for g in grid]
    refs = [(c, np.load(m.ref_path(variant, c))) for c in m.REF_CASES]
    trim = m.output_trim(variant, ())
    for combo in itertools.product(*values):
        overrides = [f"{n}={x}" for n, x in zip(names, combo)]
        level, h2, h3 = [], [], []
        for (sus, tone, amp, hz), r in refs:
            y = m.host_run(variant, 1.0, tone, sus, r["in"], overrides) / trim
            n = len(y) // 2
            vo = r["out"][n:] - r["out"][n:].mean()
            yo = y[n:] - y[n:].mean()
            level.append(20 * np.log10(np.std(yo) / np.std(vo)))
            hs, hh = m.harmonics(vo, hz), m.harmonics(yo, hz)
            if hs[0] > -45:  # only second harmonics loud enough to matter
                h2.append(hh[0] - hs[0])
            h3.append(hh[1] - hs[1])
        level, h2 = np.array(level), np.array(h2)
        h2_rms = np.sqrt(np.mean(h2 ** 2)) if len(h2) else 0.0
        print(" ".join(overrides) +
              f" | level rms {np.sqrt(np.mean(level ** 2)):.2f}"
              f" worst {np.max(np.abs(level)):.2f} mean {level.mean():+.2f}"
              f" | H2 rms {h2_rms:.1f} | H3 mean {np.mean(h3):+.1f}",
              flush=True)


if __name__ == "__main__":
    main()
