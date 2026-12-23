#!/usr/bin/env python3
"""Fits Koren's pentode model to 6V6GT datasheet operating points.

Nobody publishes a Koren parameter set for the 6V6, so this works one out
from the typical-operation table and prints the .SUBCKT parameter line.
"""

import numpy as np

EX = 1.35  # Koren: typical tubes sit between 1.3 and 1.4
# Triode-connected gm * rp (5 mA/V, 1.96k); the pentode points can't pin it
MU = 9.8

# (plate V, screen V, grid V, plate mA, transconductance mA/V or None,
#  plate resistance kohm)
POINTS = [
    (250.0, 250.0, -12.5, 45.0, 4.1, 52.0),
    (315.0, 225.0, -13.0, 34.0, None, 77.0),
]
SCREEN_MA = (250.0, 250.0, -12.5, 4.5)  # screen current at the first point


def plate_ma(p, vp, vg2, vg):
    kg1, kp, kvb = p
    mu = MU
    e1 = vg2 / kp * np.log1p(np.exp(kp * (1.0 / mu + vg / vg2)))
    return 2.0 * e1**EX / kg1 * np.arctan(vp / kvb) * 1e3


def cost(p):
    if min(p) <= 0:
        return 1e9
    err = 0.0
    for vp, vg2, vg, ip, gm, rp in POINTS:
        i = plate_ma(p, vp, vg2, vg)
        err += np.log(i / ip) ** 2
        if gm is not None:
            g = (plate_ma(p, vp, vg2, vg + 0.05) - plate_ma(p, vp, vg2, vg - 0.05)) / 0.1
            err += np.log(g / gm) ** 2
        r = 1.0 / ((plate_ma(p, vp + 0.5, vg2, vg) - plate_ma(p, vp - 0.5, vg2, vg)) / 1.0)
        err += 0.5 * np.log(r / rp) ** 2
    return err


def nelder_mead(f, x0, steps, iters=4000):
    pts = [np.array(x0, float)]
    for k, s in enumerate(steps):
        x = np.array(x0, float)
        x[k] += s
        pts.append(x)
    vals = [f(x) for x in pts]
    for _ in range(iters):
        order = np.argsort(vals)
        pts = [pts[i] for i in order]
        vals = [vals[i] for i in order]
        c = np.mean(pts[:-1], axis=0)
        xr = c + (c - pts[-1])
        fr = f(xr)
        if fr < vals[0]:
            xe = c + 2.0 * (c - pts[-1])
            fe = f(xe)
            pts[-1], vals[-1] = (xe, fe) if fe < fr else (xr, fr)
        elif fr < vals[-2]:
            pts[-1], vals[-1] = xr, fr
        else:
            xc = c + 0.5 * (pts[-1] - c)
            fc = f(xc)
            if fc < vals[-1]:
                pts[-1], vals[-1] = xc, fc
            else:
                for i in range(1, len(pts)):
                    pts[i] = pts[0] + 0.5 * (pts[i] - pts[0])
                    vals[i] = f(pts[i])
    i = int(np.argmin(vals))
    return pts[i], vals[i]


def main():
    # Start from Koren's 6L6GC, the nearest published beam tetrode
    best, err = nelder_mead(cost, [1460.0, 48.0, 12.0], [300.0, 10.0, 5.0])
    kg1, kp, kvb = best
    mu = MU
    vp, vg2, vg, ig2 = SCREEN_MA
    kg2 = (vg + vg2 / mu) ** EX / (ig2 * 1e-3)
    print(f"cost {err:.2e}")
    for vp_, vg2_, vg_, ip, gm, rp in POINTS:
        i = plate_ma(best, vp_, vg2_, vg_)
        g = (plate_ma(best, vp_, vg2_, vg_ + 0.05) - plate_ma(best, vp_, vg2_, vg_ - 0.05)) / 0.1
        r = 1.0 / (plate_ma(best, vp_ + 0.5, vg2_, vg_) - plate_ma(best, vp_ - 0.5, vg2_, vg_))
        print(f"  {vp_:.0f}/{vg2_:.0f}/{vg_:.1f} V: {i:.1f} mA (sheet {ip}), "
              f"gm {g:.2f} (sheet {gm}), rp {r:.0f}k (sheet {rp})")
    # The 5E3 itself: 20 V cathode, 362 V plate, 317 V screen (Weber chart)
    print(f"  5E3 idle 342/297/-20 V: {plate_ma(best, 342, 297, -20):.1f} mA "
          f"(chart: about 40 per tube)")
    print(f"+ PARAMS: MU={mu:.3g} EX={EX} KG1={kg1:.4g} KG2={kg2:.4g} "
          f"KP={kp:.4g} KVB={kvb:.4g}")


if __name__ == "__main__":
    main()
