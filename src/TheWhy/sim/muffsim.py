#!/usr/bin/env python3
"""Fits TheWhy's Variant numbers to ngspice runs of each traced circuit.

usage: muffsim.py <command> <variant> [field=value ...]
  bias      operating point and in-circuit hFE of each transistor
  linear    Q4 and Q1 fits from AC sweeps, plus the bias fields
  refs      transient reference runs, saved under out/<variant>/
  compare   host build of circuit.h against the refs; overrides are passed
            through to the host harness for trying values
  sweep     host against ngspice with no clipping, 30 Hz to 8 kHz, over a
            grid of Sustain and Tone
  lowe      a low E note with ten harmonics, clipped, octave by octave
  alias     inharmonic energy from sine inputs, host only
  level     output_trim that matches this variant's loudness to the V2 "Ram's Head" (#3)
  mids      MIDS switch caps against the mod's own values, and the host
            build against ngspice at each switch position

Needs ngspice (set NGSPICE to override the binary), numpy and g++.
"""

import os
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out")
NGSPICE = os.environ.get("NGSPICE", "ngspice")
FS = 48000.0

# Kit Rae's traces. Same topology for all; part labels match the schematics.
VARIANTS = {
    "v2_rams_head": dict(
        Q="2N5133", D="D1N4148", R27="100Meg", R2="33k", C1="0.1u",
        R13="10k", R22="100", R14="100k", R9="470k", C10="470p",
        C4="0.1u", R23="560", C5="0.1u", R19="10k",
        R18="10k", R21="100", R20="100k", R17="470k", C12="470p",
        C6="0.1u", C13="0.1u", R12="10k",
        R11="10k", R10="100", R16="100k", R15="470k", C11="470p",
        C7="0.1u",
        R8="33k", C8="12n", C9="4n", R5="33k", C3="0.1u",
        R7="470k", R3="100k", R6="10k", R4="2.7k", C2="0.1u"),
    "v2_violet": dict(
        Q="2N5133", D="D1N4148", R27="100Meg", R2="33k", C1="0.1u",
        R13="12k", R22="100", R14="100k", R9="470k", C10="470p",
        C4="0.1u", R23="560", C5="0.1u", R19="8.2k",
        R18="12k", R21="100", R20="100k", R17="470k", C12="470p",
        C6="0.1u", C13="0.1u", R12="8.2k",
        R11="12k", R10="100", R16="100k", R15="470k", C11="470p",
        C7="0.1u",
        R8="33k", C8="10n", C9="4n", R5="33k", C3="0.1u",
        R7="470k", R3="100k", R6="12k", R4="2.7k", C2="0.1u"),
    # R13 is traced as 10k or 15k, R11 as 15k (12k rare)
    "v1_triangle": dict(
        Q="2N5133", D="D1N4148", R27="100Meg", R2="33k", C1="0.1u",
        R13="10k", R22="100", R14="100k", R9="470k", C10="500p",
        C4="0.1u", R23="820", C5="0.1u", R19="8.2k",
        R18="10k", R21="100", R20="100k", R17="470k", C12="500p",
        C6="0.1u", C13="0.1u", R12="8.2k",
        R11="15k", R10="100", R16="100k", R15="470k", C11="500p",
        C7="0.1u",
        R8="33k", C8="10n", C9="4n", R5="33k", C3="0.1u",
        R7="390k", R3="100k", R6="12k", R4="2.7k", C2="0.1u"),
}

# MIDS switch: position -> (the mod's caps on its 22k R5, the caps circuit.h
# uses with the variants' 33k R5). Scooped is each variant's stock C8/C9.
MIDS_REF = dict(R5="22k", R8="33k")
MIDS = {
    "flat": (dict(C8="10n", C9="10n"), dict(C8="10n", C9="6.8n")),
    "boosted": (dict(C8="5.6n", C9="10n"), dict(C8="5.6n", C9="6.8n")),
}

# Bf of the stand-in 2N5133 model; gives hFE ~200 at 0.4 mA (see `bias`)
BF5133 = 240

CIRCUIT = """\
.include {lib}
.param BF5133={bf}
Vcc vcc 0 9
R27 in 0 {R27}
R2 in n1 {R2}
C1 n1 b4 {C1}
R13 vcc c4 {R13}
Q4 c4 b4 e4 {Q}
R22 e4 0 {R22}
R14 b4 0 {R14}
R9 c4 b4 {R9}
C10 c4 b4 {C10}
C4 c4 st {C4}
R24a st sw {{100k*(1-SUS)+1}}
R24b sw sb {{100k*SUS+1}}
R23 sb 0 {R23}
C5 sw n3 {C5}
R19 n3 b3 {R19}
R18 vcc c3 {R18}
Q3 c3 b3 e3 {Q}
R21 e3 0 {R21}
R20 b3 0 {R20}
R17 c3 b3 {R17}
C12 c3 b3 {C12}
C6 c3 d3 {C6}
D3 d3 b3 {D}
D4 b3 d3 {D}
C13 c3 n2 {C13}
R12 n2 b2 {R12}
R11 vcc c2 {R11}
Q2 c2 b2 e2 {Q}
R10 e2 0 {R10}
R16 b2 0 {R16}
R15 c2 b2 {R15}
C11 c2 b2 {C11}
C7 c2 d2 {C7}
D1 d2 b2 {D}
D2 b2 d2 {D}
R8 c2 tl {R8}
C8 tl 0 {C8}
C9 c2 th {C9}
R5 th 0 {R5}
R25a tl tw {{100k*TONE+1}}
R25b tw th {{100k*(1-TONE)+1}}
C3 tw b1 {C3}
R7 vcc b1 {R7}
R3 b1 0 {R3}
R6 vcc c1 {R6}
Q1 c1 b1 e1 {Q}
R4 e1 0 {R4}
C2 c1 vt {C2}
R26a vt out {{100k*(1-VOL)+1}}
R26b out 0 {{100k*VOL+1}}
Rload out 0 1Meg
"""

NODES = ["in", "c4", "sw", "c3", "c2", "b1", "out"]

# Transient reference grid: (sustain, tone, input volts peak, input Hz)
REF_CASES = [
    (1.0, 0.5, 0.1, 220), (1.0, 0.5, 0.5, 220), (0.5, 0.5, 0.1, 220),
    (0.2, 0.5, 0.1, 220), (0.0, 0.5, 0.5, 220), (0.3, 0.5, 0.01, 220),
    (0.0, 0.5, 0.02, 220), (0.7, 0.2, 0.03, 220), (1.0, 0.0, 0.1, 220),
    (1.0, 1.0, 0.1, 220), (1.0, 0.5, 0.3, 82), (0.5, 0.5, 0.05, 82),
    (1.0, 0.5, 0.1, 660), (1.0, 0.5, 1.0, 82), (1.0, 0.0, 0.5, 82),
    (0.6, 0.0, 1.0, 82),
]


def netlist(variant, sus=1.0, tone=0.5, vol=1.0, extra="", parts=None):
    parts = dict(VARIANTS[variant], **(parts or {}))
    body = CIRCUIT.format(lib=os.path.join(HERE, "models.lib"), bf=BF5133,
                          **parts)
    return (f"* {variant}\n.param SUS={sus} TONE={tone} VOL={vol}\n" + body +
            extra + "\n.end\n")


def run(cir, vectors):
    """Runs a netlist whose .control block wrdata's `vectors` to OUTFILE."""
    with tempfile.TemporaryDirectory() as tmp:
        out = os.path.join(tmp, "data.txt")
        path = os.path.join(tmp, "run.cir")
        with open(path, "w") as f:
            f.write(cir.replace("OUTFILE", out))
        subprocess.run([NGSPICE, "-b", path], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        d = np.loadtxt(out)
    # wrdata writes (x, y) pairs, or (x, re, im) triples for complex data
    return d


def ac(variant, sus, tone, parts=None):
    vec = " ".join(f"v({n})" for n in NODES[1:])
    cir = netlist(variant, sus, tone, parts=parts, extra=f"""
Vin in 0 AC 1
.control
ac dec 40 1 40k
wrdata OUTFILE {vec}
.endc""")
    d = run(cir, vec)
    fr = d[:, 0]
    h = {n: d[:, 3 * i + 1] + 1j * d[:, 3 * i + 2]
         for i, n in enumerate(NODES[1:])}
    h["in"] = np.ones_like(fr)
    return fr, h


def fit_stage(fr, h, band=(1.0, 30000.0)):
    """Fits k * HP(fl) * LP(fh) to a magnitude response."""
    m = (fr >= band[0]) & (fr <= band[1])
    fr, mag = fr[m], np.abs(h[m])
    best = None
    for fl in np.geomspace(0.3, 200, 90):
        for fh in np.geomspace(200, 40000, 120):
            s = 1j * fr
            model = np.abs((s / fl) / (1 + s / fl) / (1 + s / fh))
            k = np.exp(np.mean(np.log(mag / model)))
            err = np.max(np.abs(20 * np.log10(mag / (k * model))))
            if best is None or err < best[0]:
                best = (err, k, fl, fh)
    return best


def value(text):
    mult = {"f": 1e-15, "p": 1e-12, "n": 1e-9, "u": 1e-6, "m": 1e-3,
            "k": 1e3, "Meg": 1e6}
    for suffix in ("Meg", "f", "p", "n", "u", "m", "k"):
        if text.endswith(suffix):
            return float(text[: -len(suffix)]) * mult[suffix]
    return float(text)


def cmd_bias(variant):
    names = ["c4", "b4", "e4", "c3", "b3", "e3", "c2", "b2", "e2", "c1",
             "b1", "e1"]
    q = ["q4", "q3", "q2", "q1"]
    vec = " ".join(f"v({n})" for n in names) + " " + " ".join(
        f"@{x}[ic] @{x}[ib]" for x in q)
    cir = netlist(variant, extra=f"""
Vin in 0 0
.control
op
print {vec}
.endc""")
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "op.cir")
        with open(path, "w") as f:
            f.write(cir)
        r = subprocess.run([NGSPICE, "-b", path], capture_output=True,
                           text=True)
    vals = {}
    for line in r.stdout.splitlines():
        parts = line.split(" = ")
        if len(parts) == 2:
            try:
                vals[parts[0].strip()] = float(parts[1])
            except ValueError:
                pass
    for i, x in enumerate(q):
        st = x[1]
        ic, ib = vals[f"@{x}[ic]"], vals[f"@{x}[ib]"]
        print(f"Q{st}: Vc {vals[f'v(c{st})']:.2f} V  Ve {vals[f'v(e{st})']:.3f}"
              f" V  Ic {ic * 1e3:.3f} mA  hFE {ic / ib:.0f}")
    return vals


def cmd_linear(variant):
    p = VARIANTS[variant]
    vals = cmd_bias(variant)
    res = {}
    # Q4 with C4 lifted, so c4 is its open-circuit collector
    cir = netlist(variant, parts=dict(C4="1f"), extra="""
Vin in 0 AC 1
.control
ac dec 40 1 40k
wrdata OUTFILE v(c4)
.endc""")
    d = run(cir, None)
    fr, voc = d[:, 0], d[:, 1] + 1j * d[:, 2]
    e, k, fl, fh = fit_stage(fr, voc, band=(10.0, 20000.0))
    res.update(input_hp_hz=fl, q4_gain=k, q4_lp_hz=fh)
    print(f"Q4 open circuit: k {k:.3f} fl {fl:.1f} fh {fh:.0f} err {e:.2f} dB")

    # Q1: gain and the C2 corner, out/b1 with the volume pot full up
    fr, h = ac(variant, 1.0, 0.5)
    m = (fr >= 15) & (fr <= 10000)
    best = None
    for fl in np.geomspace(5, 60, 200):
        s = 1j * fr[m]
        model = np.abs((s / fl) / (1 + s / fl))
        mag = np.abs(h["out"][m] / h["b1"][m])
        k = np.exp(np.mean(np.log(mag / model)))
        err = np.max(np.abs(20 * np.log10(mag / (k * model))))
        if best is None or err < best[0]:
            best = (err, k, fl)
    res.update(q1_gain=best[1], output_hp_hz=best[2])
    print(f"Q1 out/b1: k {best[1]:.3f} fl {best[2]:.1f} err {best[0]:.2f} dB")

    vc4, ve4 = vals["v(c4)"], vals["v(e4)"]
    res.update(q4_headroom=0.9 * (9.0 - vc4), q4_floor=-(vc4 - ve4 - 0.2))
    # Q1 swings into C2 and the volume pot (100k || 1M)
    vc1, ve1 = vals["v(c1)"], vals["v(e1)"]
    r6, rl = value(p["R6"]), 1 / (1 / 100e3 + 1 / 1e6)
    res.update(q1_headroom=(9.0 - vc1) * rl / (rl + r6),
               q1_floor=-(vc1 - ve1 - 0.2))
    for q in ("q4", "q3", "q2", "q1"):
        res[f"{q}_ic"] = vals[f"@{q}[ic]"]
    res["hfe"] = np.mean([vals[f"@{q}[ic]"] / vals[f"@{q}[ib]"]
                          for q in ("q4", "q3", "q2", "q1")])
    print("\nSuggested fields (q4_curve and q4_load_r come from compare; part"
          " values are the schematic's):")
    for k, v in res.items():
        print(f"  {k} = {v:.4g}")


# --- Whole-circuit references and the host comparison ---

def ref_path(variant, case):
    sus, tone, amp, hz = case
    return os.path.join(OUT, variant, f"s{sus}_t{tone}_a{amp}_f{hz}.npz")


def cmd_refs(variant):
    os.makedirs(os.path.join(OUT, variant), exist_ok=True)
    procs = []
    for case in REF_CASES:
        if os.path.exists(ref_path(variant, case)):
            continue
        sus, tone, amp, hz = case
        settle = 0.4
        cir = netlist(variant, sus, tone, extra=f"""
Vin in 0 SIN(0 {amp} {hz})
.control
tran 5u {settle + 0.1} {settle}
linearize
wrdata OUTFILE {' '.join(f'v({n})' for n in NODES)}
.endc""")
        procs.append((case, cir))
    for case, cir in procs:
        d = run(cir, None)
        t = d[:, 0]
        tt = np.arange(t[0], t[-1], 1 / FS)
        nodes = {n: np.interp(tt, t, d[:, 2 * i + 1])
                 for i, n in enumerate(NODES)}
        np.savez(ref_path(variant, case), **nodes)
        print("wrote", os.path.relpath(ref_path(variant, case), HERE))


def host_binary():
    exe = os.path.join(OUT, "host")
    srcs = [os.path.join(HERE, "host.cpp"), os.path.join(HERE, "..",
                                                         "circuit.h")]
    if (not os.path.exists(exe) or
            max(os.path.getmtime(s) for s in srcs) > os.path.getmtime(exe)):
        os.makedirs(OUT, exist_ok=True)
        subprocess.run(["g++", "-O2", "-std=gnu++14",
                        f"-I{os.path.join(HERE, '..')}",
                        f"-I{os.path.join(HERE, '..', '..', '..', 'DaisySP', 'Source')}",
                        srcs[0], "-o", exe], check=True)
    return exe


def host_run(variant, vol, tone, sus, x, overrides=()):
    # Three passes of the input so caps and smoothing settle
    xin = np.tile(x.astype(np.float32), 3)
    r = subprocess.run([host_binary(), variant, str(vol), str(tone), str(sus)]
                       + list(overrides), input=xin.tobytes(),
                       capture_output=True, check=True)
    return np.frombuffer(r.stdout, np.float32)[-len(x):].astype(float)


def harmonics(v, hz):
    sp = np.abs(np.fft.rfft(v * np.hanning(len(v))))
    fr = np.fft.rfftfreq(len(v), 1 / FS)
    h = [sp[np.argmin(np.abs(fr - hz * k))] for k in (1, 2, 3, 5, 7)]
    return [20 * np.log10(x / h[0] + 1e-12) for x in h[1:]]


def cmd_compare(variant, overrides):
    lv = []
    print(f"{'case':24} level  | H2,3,5,7 spice -> host (dB)")
    for case in REF_CASES:
        sus, tone, amp, hz = case
        r = np.load(ref_path(variant, case))
        y = host_run(variant, 1.0, tone, sus, r["in"], overrides)
        # Undo output_trim so the comparison is circuit volts
        trim = output_trim(variant, overrides)
        n = len(y) // 2
        vo = r["out"][n:] - r["out"][n:].mean()
        yo = y[n:] / trim
        yo -= yo.mean()
        err = 20 * np.log10(np.std(yo) / np.std(vo))
        lv.append(err)
        hs, hh = harmonics(vo, hz), harmonics(yo, hz)
        print(f"s{sus} t{tone} {amp} V {hz} Hz".ljust(24) +
              f"{err:+5.2f}  | " +
              " ".join(f"{a:6.1f}->{b:6.1f}" for a, b in zip(hs, hh)))
    lv = np.array(lv)
    print(f"level error: rms {np.sqrt(np.mean(lv ** 2)):.2f} dB, "
          f"worst {np.max(np.abs(lv)):.2f} dB")


def output_trim(variant, overrides):
    for o in overrides:
        if o.startswith("output_trim="):
            return float(o.split("=")[1])
    with open(os.path.join(HERE, "..", "circuit.h")) as f:
        src = f.read()
    name = {"v2_rams_head": "kV2_RamsHead",
            "v1_triangle": "kV1_Triangle", "v2_violet": "kV2_Violet"}[variant]
    block = src.split(f"constexpr Variant {name} = {{")[1].split("};")[0]
    nums = [x.strip() for line in block.splitlines()
            for x in line.split("//")[0].split(",") if x.strip()]
    return float(nums[-1].rstrip("f"))


def cmd_level(variant):
    """Matches RMS at noon settings to the V2 "Ram's Head" (#3), then checks the worst peak."""
    t = np.arange(int(FS)) / FS
    x = 0.1 * np.sin(2 * np.pi * 220 * t)

    def rms(v, ov=()):
        y = host_run(v, 1.0, 0.5, 0.5, x, ov)
        return np.std(y[len(y) // 2:])

    target = rms("v2_rams_head")
    trim = output_trim(variant, ())
    new_trim = trim * target / rms(variant)
    worst = 0.0
    for tone in (0.0, 0.5, 1.0):
        for amp in (0.1, 1.0):
            y = host_run(variant, 1.0, tone, 1.0, amp / 0.1 * x,
                         [f"output_trim={new_trim}"])
            worst = max(worst, np.max(np.abs(y[len(y) // 2:])))
    print(f"output_trim {new_trim:.4g} matches the V2 Ram's Head (#3) at noon; worst peak "
          f"with everything up is {worst:.2f} (codec full scale is 1.0)")


def cmd_mids(variant):
    band = (40.0, 8000.0)
    tones = (0.0, 0.25, 0.5, 0.75, 1.0)
    print("Fit, Sustain up: dB error vs the mod's caps on a 22k R5, 40 Hz"
          " to 8 kHz")
    print(f"{'':10}" + "".join(f"  tone {t:<4}" for t in tones) + "   rms")
    for pos, (ref, ours) in MIDS.items():
        errs = []
        for t in tones:
            fr, h = ac(variant, 1.0, t, ours)
            _, g = ac(variant, 1.0, t, dict(MIDS_REF, **ref))
            m = (fr >= band[0]) & (fr <= band[1])
            errs.append(20 * np.log10(np.abs(h["out"][m] / g["out"][m])))
        print(f"{pos:10}" + "".join(f"  {np.max(np.abs(e)):9.2f}" for e in errs)
              + f"  {np.sqrt(np.mean(np.concatenate(errs) ** 2)):5.2f}")

    # Small signal at Sustain 0 keeps the diodes out of it
    print("\nHost vs ngspice, Sustain 0, 1 mV in: dB error at 100 Hz, 400 Hz,"
          " 1 kHz, 3 kHz")
    trim = output_trim(variant, ())
    freqs = (100, 400, 1000, 3000)
    t = np.arange(int(FS // 2)) / FS
    for pos in ("scooped",) + tuple(MIDS):
        parts = MIDS[pos][1] if pos in MIDS else None
        row = []
        for tone in (0.0, 0.5, 1.0):
            fr, h = ac(variant, 0.0, tone, parts)
            for hz in freqs:
                x = 1e-3 * np.sin(2 * np.pi * hz * t)
                y = host_run(variant, 1.0, tone, 0.0, x, [f"mids={pos}"])
                y = y[len(y) // 2:] / trim
                spice = 1e-3 * np.abs(np.interp(hz, fr, h["out"]))
                row.append(20 * np.log10(np.std(y) * np.sqrt(2) / spice))
        print(f"{pos:10}" + " | ".join(
            f"tone {tn}: " + " ".join(f"{e:+5.2f}" for e in row[4 * i:4 * i + 4])
            for i, tn in enumerate((0.0, 0.5, 1.0))))


def cmd_sweep(variant, overrides):
    """Impulse into the host against ngspice AC, both with nothing clipping."""
    trim = output_trim(variant, overrides)
    n = int(FS)
    x = np.zeros(n)
    x[0] = 1e-5
    freqs = (30, 50, 82, 100, 150, 250, 500, 1000, 2000, 4000, 8000)
    print("Host vs ngspice, dB; second block is the same relative to 1 kHz")
    print(f"{'sus tone':10}" + "".join(f"{f:>7}" for f in freqs))
    rows = []
    for sus in (0.0, 0.1, 0.25, 0.5, 0.75, 1.0):
        for tone in (0.0, 0.5, 1.0):
            y = host_run(variant, 1.0, tone, sus, x, overrides) / trim
            spec = np.abs(np.fft.rfft(y)) / 1e-5
            fr_h = np.fft.rfftfreq(n, 1 / FS)
            fr, h = ac(variant, sus, tone)
            row = [20 * np.log10(spec[np.argmin(np.abs(fr_h - f))] /
                                 np.interp(f, fr, np.abs(h["out"])))
                   for f in freqs]
            rows.append(row)
            print(f"{sus:4} {tone:4} " + "".join(f"{e:+7.2f}" for e in row))
    rows = np.array(rows)
    rel = rows - rows[:, [freqs.index(1000)]]
    upto4k = [i for i, f in enumerate(freqs) if f <= 4000]
    print(f"worst 30 Hz to 4 kHz: {np.max(np.abs(rows[:, upto4k])):.2f} dB, "
          f"relative to 1 kHz {np.max(np.abs(rel[:, upto4k])):.2f} dB; "
          f"8 kHz {np.max(np.abs(rows[:, -1])):.2f} dB")


# Low E (82.4 Hz) with harmonics 1/k: (sustain, volts of the fundamental)
LOWE_F0 = 82.4
LOWE_CASES = [(0.15, 0.2), (0.3, 0.05), (0.6, 0.05), (1.0, 0.05), (1.0, 0.3)]
OCTAVES = (60, 120, 240, 480, 960, 1920, 3840)


def lowe_ref(variant, sus, amp):
    path = os.path.join(OUT, variant, f"lowe_s{sus}_a{amp}.npz")
    if os.path.exists(path):
        return np.load(path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    lines, node = [], "in"
    for k in range(1, 11):
        nxt = "0" if k == 10 else f"s{k}"
        lines.append(f"Vs{k} {node} {nxt} SIN(0 {amp / k} {LOWE_F0 * k})")
        node = nxt
    cir = netlist(variant, sus, 0.5, extra="\n" + "\n".join(lines) + """
.control
tran 5u 0.9 0.4
linearize
wrdata OUTFILE v(in) v(out)
.endc""")
    d = run(cir, None)
    t = d[:, 0]
    tt = np.arange(t[0], t[-1], 1 / FS)
    np.savez(path, inp=np.interp(tt, t, d[:, 1]), out=np.interp(tt, t, d[:, 3]))
    print("wrote", os.path.relpath(path, HERE))
    return np.load(path)


def cmd_lowe(variant, overrides):
    trim = output_trim(variant, overrides)

    def bands(z):
        z = z - z.mean()
        sp = np.abs(np.fft.rfft(z * np.hanning(len(z)))) ** 2
        fr = np.fft.rfftfreq(len(z), 1 / FS)
        return np.array([sp[(fr >= lo) & (fr < 2 * lo)].sum()
                         for lo in OCTAVES]), np.std(z)

    print("Octave bands, host minus ngspice in dB, after matching level")
    print(f"{'case':18} level |" + "".join(f"{lo:>6}" for lo in OCTAVES))
    worst = 0.0
    for sus, amp in LOWE_CASES:
        r = lowe_ref(variant, sus, amp)
        y = host_run(variant, 1.0, 0.5, sus, r["inp"], overrides) / trim
        n = len(y) // 2
        a, sa = bands(r["out"][n:])
        b, sb = bands(y[n:])
        level = 20 * np.log10(sb / sa)
        e = 10 * np.log10(b / a) - level
        worst = max(worst, np.max(np.abs(e)))
        print(f"s{sus} {amp} V".ljust(18) + f"{level:+5.2f} |" +
              "".join(f"{x:+6.1f}" for x in e))
    print(f"worst band {worst:.2f} dB")


def cmd_alias(variant, overrides):
    """Sustain and Tone full; anything off the harmonic series is aliasing."""
    n = int(FS)
    t = np.arange(n) / FS
    for f0 in (659.3, 1318.5, 2637.0):
        for amp in (0.1, 1.0):
            y = host_run(variant, 1.0, 1.0, 1.0,
                         amp * np.sin(2 * np.pi * f0 * t), overrides)
            sp = np.abs(np.fft.rfft(y * np.blackman(n))) ** 2
            fr = np.fft.rfftfreq(n, 1 / FS)
            harm = np.zeros_like(sp, bool)
            for k in range(1, int(24000 / f0) + 1):
                harm |= np.abs(fr - k * f0) < 6
            band = (fr > 20) & (fr < 16000)
            r = 10 * np.log10(sp[band & ~harm].sum() / sp[band & harm].sum())
            print(f"{f0:7.1f} Hz {amp} V: inharmonic {r:6.1f} dB")


def main():
    if len(sys.argv) < 3 or sys.argv[2] not in VARIANTS:
        print(__doc__)
        sys.exit(1)
    cmd, variant, rest = sys.argv[1], sys.argv[2], sys.argv[3:]
    {"bias": lambda: cmd_bias(variant),
     "linear": lambda: cmd_linear(variant),
     "refs": lambda: cmd_refs(variant),
     "compare": lambda: cmd_compare(variant, rest),
     "sweep": lambda: cmd_sweep(variant, rest),
     "lowe": lambda: cmd_lowe(variant, rest),
     "alias": lambda: cmd_alias(variant, rest),
     "level": lambda: cmd_level(variant),
     "mids": lambda: cmd_mids(variant)}[cmd]()


if __name__ == "__main__":
    main()
