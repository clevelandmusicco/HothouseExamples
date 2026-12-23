#!/usr/bin/env python3
"""ngspice reference for MisterTweedy: a stock Fender 5E3 Deluxe.

Part values are Fender's 5E3 schematic as annotated on robrobinette.com.
Things the schematic doesn't give (pot tapers, the power and output
transformers) are in ASSUMED and called out in the README.

    python3 tweedsim.py bias [control=value ...]
    python3 tweedsim.py sweep [control=value ...]
    python3 tweedsim.py refs [case ...]
"""

import math
import os
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
NGSPICE = os.environ.get("NGSPICE", "ngspice")

# Fender 5E3 schematic values
PARTS = {
    "r_input": 1e6,  # Hi jack input resistor, V1 grid leak
    "r_stop": 68e3,  # two per channel, one per jack
    "r_v1_plate": 100e3,
    "r_v1_cathode": 820.0,  # shared by both V1 triodes
    "c_v1_cathode": 25e-6,
    "c_v1_couple": 0.1e-6,
    "r_volume": 1e6,  # signal into the wiper, one end to V2A's grid
    "c_bright": 500e-12,
    "r_tone": 1e6,
    "c_tone": 0.005e-6,
    "r_v2a_plate": 100e3,
    "r_v2a_cathode": 1500.0,
    "c_v2a_cathode": 25e-6,
    "c_v2a_couple": 0.02e-6,
    "r_pi_grid": 1e6,  # returns to the bias/tail junction
    "r_pi_plate": 56e3,
    "r_pi_bias": 1500.0,
    "r_pi_tail": 56e3,
    "c_pi_couple": 0.1e-6,
    "r_pwr_grid": 220e3,
    "r_pwr_stop": 1500.0,
    "r_pwr_cathode": 250.0,  # shared by both 6V6s
    "c_pwr_cathode": 25e-6,
    "c_filter": 16e-6,  # each of B+1, B+2, B+3
    "r_drop_screen": 5000.0,  # B+1 to B+2
    "r_drop_preamp": 22e3,  # B+2 to B+3
    "ot_z_primary": 8000.0,  # plate to plate
    "ot_z_secondary": 8.0,
}

# Not on the schematic. Fitted to the 5E3 voltage chart where marked.
ASSUMED = {
    "pot_taper": "audio",  # all three pots; (e^(ln81 r) - 1) / 80
    "pt_vrms": 360.0,  # each side of the centre tap (fitted: B+1 370 V)
    "pt_r": 100.0,  # winding resistance per side
    "ot_l_primary": 10.0,  # henries, plate to plate
    "ot_k": 0.995,  # coupling, sets leakage inductance
    "ot_r_half": 200.0,  # per primary half (fitted: 362 V plates at 370 V B+1)
    "ot_r_secondary": 0.3,
    # Half the primary-to-secondary capacitance from each plate; the
    # secondary sits at ground
    "ot_c_plate": 111.5e-12,
}

# Weber's "5E3 Typical Voltages" chart (robrobinette.com)
CHART = {
    "bp1": 370.0, "bp2": 318.0, "bp3": 247.0,
    "pwr_p1": 362.0, "pwr_p2": 362.0, "pwr_k": 20.0,
    "v2a_p": 164.0, "v2a_k": 1.2, "pi_p": 200.0, "pi_k": 45.0,
    "v1a_p": 138.0, "v1b_p": 135.0, "v1_k": 1.9,
}

DEFAULT_CONTROLS = {"vol_normal": 0.5, "vol_bright": 0.5, "tone": 0.5,
                    "jumper": 1}

# Settled B+1 from 'bias', held fixed for small-signal runs
BP1_IDLE = 370.9

OUT = os.path.join(HERE, "out")


def taper(rotation):
    """Fraction of the track from the ground (or treble-cut) end."""
    return (math.exp(math.log(81.0) * rotation) - 1.0) / 80.0


def split(r_total, fraction):
    """Pot halves, never quite zero so the netlist stays solvable."""
    a = max(r_total * fraction, 1.0)
    b = max(r_total * (1.0 - fraction), 1.0)
    return a, b


def netlist(controls, source_line, analysis, supply="rectifier",
            load="p12q"):
    """supply: 'rectifier' (sags) or 'dc' (B+1 fixed). load: 'p12q' or 'r8'."""
    p, a = PARTS, ASSUMED
    c = dict(DEFAULT_CONTROLS, **controls)
    lines = [f"* MisterTweedy 5E3 {c}", f".include {HERE}/models.lib"]
    lines.append(source_line)  # drives node 'gtr'

    # --- Input jacks: guitar in Bright Hi ---
    # Empty Lo jacks tie their 68k to the Hi tip; empty Hi jacks short
    # the tip to ground. The jumper is a cable from Bright Lo to Normal Hi.
    lines.append(f"Rin_b gtr 0 {p['r_input']}")
    lines.append(f"Rst_bh gtr g1b {p['r_stop']}")
    if c["jumper"]:
        lines.append(f"Rst_bl nhi g1b {p['r_stop']}")
        lines.append(f"Rin_n nhi 0 {p['r_input']}")
    else:
        lines.append(f"Rst_bl gtr g1b {p['r_stop']}")
        lines.append("Vnhi nhi 0 0")
    lines.append(f"Rst_nh nhi g1a {p['r_stop']}")
    lines.append(f"Rst_nl nhi g1a {p['r_stop']}")

    # --- V1: 12AY7 pair, shared cathode ---
    lines += [
        "X1a v1a_p g1a v1_k 12AY7", "X1b v1b_p g1b v1_k 12AY7",
        f"Rp1a bp3 v1a_p {p['r_v1_plate']}", f"Rp1b bp3 v1b_p {p['r_v1_plate']}",
        f"Rk1 v1_k 0 {p['r_v1_cathode']}", f"Ck1 v1_k 0 {p['c_v1_cathode']}",
        f"Cc1a v1a_p wn {p['c_v1_couple']}", f"Cc1b v1b_p wb {p['c_v1_couple']}",
    ]

    # --- Volumes and tone: wipers take the signal, one end to V2A's grid ---
    vn_g, vn_m = split(p["r_volume"], taper(c["vol_normal"]))
    vb_g, vb_m = split(p["r_volume"], taper(c["vol_bright"]))
    t_cut, t_top = split(p["r_tone"], taper(c["tone"]))
    lines += [
        f"Rvn_g wn 0 {vn_g}", f"Rvn_m wn mix {vn_m}",
        f"Rvb_g wb 0 {vb_g}", f"Rvb_m wb mix {vb_m}",
        f"Cbr wb t_top {p['c_bright']}",
        f"Rt_top t_top mix {t_top}", f"Rt_cut mix t_cut {t_cut}",
        f"Ct t_cut 0 {p['c_tone']}",
    ]

    # --- V2A gain stage ---
    lines += [
        "X2a v2a_p mix v2a_k 12AX7",
        f"Rp2a bp3 v2a_p {p['r_v2a_plate']}",
        f"Rk2a v2a_k 0 {p['r_v2a_cathode']}", f"Ck2a v2a_k 0 {p['c_v2a_cathode']}",
        f"Cc2a v2a_p pi_g {p['c_v2a_couple']}",
    ]

    # --- Cathodyne phase inverter ---
    lines += [
        "X2b pi_p pi_g pi_k 12AX7",
        f"Rpi_p bp3 pi_p {p['r_pi_plate']}",
        f"Rpi_b pi_k pi_j {p['r_pi_bias']}", f"Rpi_t pi_j 0 {p['r_pi_tail']}",
        f"Rpi_g pi_g pi_j {p['r_pi_grid']}",
        f"Ccp1 pi_p pg1 {p['c_pi_couple']}", f"Ccp2 pi_k pg2 {p['c_pi_couple']}",
    ]

    # --- 6V6 pair, shared cathode, no feedback ---
    lines += [
        f"Rgl1 pg1 0 {p['r_pwr_grid']}", f"Rgl2 pg2 0 {p['r_pwr_grid']}",
        f"Rgs1 pg1 g6a {p['r_pwr_stop']}", f"Rgs2 pg2 g6b {p['r_pwr_stop']}",
        "X3 pwr_p1 g6a pwr_k bp2 6V6GT", "X4 pwr_p2 g6b pwr_k bp2 6V6GT",
        f"Rk6 pwr_k 0 {p['r_pwr_cathode']}", f"Ck6 pwr_k 0 {p['c_pwr_cathode']}",
    ]

    # --- Output transformer into the P12Q ---
    turns = math.sqrt(p["ot_z_primary"] / p["ot_z_secondary"])
    l_half = a["ot_l_primary"] / 4.0  # inductance goes with turns squared
    l_sec = a["ot_l_primary"] / turns**2
    lines += [
        f"Rot1 pwr_p1 ot1 {a['ot_r_half']}", f"Lot1 ot1 bp1 {l_half}",
        f"Rot2 pwr_p2 ot2 {a['ot_r_half']}", f"Lot2 bp1 ot2 {l_half}",
        f"Lots spk 0 {l_sec}",
        f"Kot12 Lot1 Lot2 {a['ot_k']}", f"Kot1s Lot1 Lots {a['ot_k']}",
        f"Kot2s Lot2 Lots {a['ot_k']}",
        f"Rots spk spk_a {a['ot_r_secondary']}",
        f"Cot1 pwr_p1 0 {a['ot_c_plate']}", f"Cot2 pwr_p2 0 {a['ot_c_plate']}",
        "Xspk spk_a 0 P12Q8" if load == "p12q" else "Rspk spk_a 0 8",
    ]

    # --- Supply: centre-tapped PT, 5Y3, three filter nodes ---
    vpk = a["pt_vrms"] * math.sqrt(2.0)
    if supply == "dc":
        lines.append(f"Vbp1 bp1 0 {BP1_IDLE}")
    else:
        lines += [
            f"Vpt1 pt1 0 sin(0 {vpk} 60)", f"Vpt2 pt2 0 sin(0 {-vpk} 60)",
            f"Rpt1 pt1 pa1 {a['pt_r']}", f"Rpt2 pt2 pa2 {a['pt_r']}",
            "Xr1 pa1 bp1 RECT5Y3", "Xr2 pa2 bp1 RECT5Y3",
            f"Cf1 bp1 0 {p['c_filter']}",
        ]
    lines += [
        f"Rd1 bp1 bp2 {p['r_drop_screen']}", f"Cf2 bp2 0 {p['c_filter']}",
        f"Rd2 bp2 bp3 {p['r_drop_preamp']}", f"Cf3 bp3 0 {p['c_filter']}",
    ]
    lines += analysis
    lines.append(".end")
    return "\n".join(lines) + "\n"


def run(net, outputs, raw_name):
    """Runs ngspice in batch mode; returns the sweep variable and each output.

    A plain node name is read as v(node); anything with brackets is passed
    through, e.g. vdb(spk_a).
    """
    with tempfile.TemporaryDirectory() as tmp:
        cir = os.path.join(tmp, "tweed.cir")
        data = os.path.join(tmp, raw_name)
        body = net.replace(".end\n", "")
        body += ".control\nrun\n"
        exprs = [o if "(" in o else f"v({o})" for o in outputs]
        body += f"wrdata {data} " + " ".join(exprs) + "\n"
        body += ".endc\n.end\n"
        with open(cir, "w") as f:
            f.write(body)
        res = subprocess.run([NGSPICE, "-b", cir], capture_output=True, text=True)
        if res.returncode != 0 or not os.path.exists(data):
            sys.exit(res.stdout[-3000:] + res.stderr[-3000:])
        d = np.loadtxt(data)
    t = d[:, 0]
    return t, {o: d[:, 2 * i + 1] for i, o in enumerate(outputs)}


def run_raw(net, outputs, raw_name):
    """Like run(), but linearized to the .tran step and read back from a
    binary rawfile, which keeps long transients out of text."""
    with tempfile.TemporaryDirectory() as tmp:
        cir = os.path.join(tmp, "tweed.cir")
        data = os.path.join(tmp, raw_name)
        body = net.replace(".end\n", "")
        body += ".control\nrun\nlinearize\nset filetype=binary\n"
        body += f"write {data} " + " ".join(f"v({o})" for o in outputs) + "\n"
        body += ".endc\n.end\n"
        with open(cir, "w") as f:
            f.write(body)
        res = subprocess.run([NGSPICE, "-b", cir], capture_output=True, text=True)
        if res.returncode != 0 or not os.path.exists(data):
            sys.exit(res.stdout[-3000:] + res.stderr[-3000:])
        with open(data, "rb") as f:
            raw = f.read()
    head, body = raw.split(b"Binary:\n", 1)
    meta = dict(line.split(":", 1) for line in head.decode().splitlines()
                if ":" in line and not line.startswith("\t"))
    n_vars = int(meta["No. Variables"])
    n_pts = int(meta["No. Points"])
    d = np.frombuffer(body[:8 * n_vars * n_pts], "<f8").reshape(n_pts, n_vars)
    return d[:, 0], {o: d[:, i + 1] for i, o in enumerate(outputs)}


def parse_controls(args):
    c = {}
    for arg in args:
        k, v = arg.split("=")
        if k not in DEFAULT_CONTROLS:
            sys.exit(f"unknown control {k}; have {list(DEFAULT_CONTROLS)}")
        c[k] = float(v)
    return c


def cmd_bias(args):
    controls = parse_controls(args)
    # The 22k * 16 uF preamp node needs a few seconds to settle
    analysis = [".options method=gear reltol=1e-3",
                ".tran 50u 5 0 50u"]
    net = netlist(controls, "Vgtr gtr 0 0", analysis)
    nodes = list(CHART) + ["v1_k", "g6a", "pi_g", "spk"]
    nodes = list(dict.fromkeys(nodes))
    t, v = run(net, nodes, "bias.txt")
    tail = t > t[-1] - 0.1
    print(f"{'node':8s} {'sim':>8s} {'chart':>8s}")
    for n in nodes:
        avg = float(np.mean(v[n][tail]))
        chart = CHART.get(n)
        ref = f"{chart:8.1f}" if chart is not None else ""
        print(f"{n:8s} {avg:8.1f} {ref}")
    ripple = np.ptp(v["bp1"][tail])
    drift = np.mean(v["bp3"][tail]) - np.mean(v["bp3"][(t > t[-1] - 0.6) & (t < t[-1] - 0.5)])
    print(f"B+1 ripple {ripple:.1f} V p-p, B+3 drift over last 0.5 s {drift:+.2f} V")


# Clean response cases: name, controls, speaker load
SWEEP_CASES = [
    ("noon", {}, "p12q"),
    ("noon_r8", {}, "r8"),
    ("tone_0", {"tone": 0.0}, "p12q"),
    ("tone_1", {"tone": 1.0}, "p12q"),
    ("vols_low", {"vol_normal": 0.25, "vol_bright": 0.25}, "p12q"),
    ("vols_full", {"vol_normal": 1.0, "vol_bright": 1.0}, "p12q"),
    ("bright_n0", {"jumper": 0, "vol_normal": 0.0}, "p12q"),
    ("bright_n05", {"jumper": 0, "vol_normal": 0.5}, "p12q"),
    ("bright_n1", {"jumper": 0, "vol_normal": 1.0}, "p12q"),
]
SWEEP_FREQS = [40, 90, 200, 400, 800, 1600, 3200, 6400, 10000]


def sweep_case(controls, load):
    """Small-signal guitar-to-speaker gain in dB, on a 1/24-octave grid."""
    analysis = [".ac dec 72 20 20000"]
    net = netlist(controls, "Vgtr gtr 0 dc 0 ac 1", analysis, supply="dc",
                  load=load)
    f, v = run(net, ["vdb(spk_a)"], "sweep.txt")
    return f, v["vdb(spk_a)"]


def cmd_sweep(args):
    if args:
        cases = [("custom", parse_controls(args), "p12q")]
    else:
        cases = SWEEP_CASES
    os.makedirs(os.path.join(OUT, "sweep"), exist_ok=True)
    print(f"{'case':11s}" + "".join(f"{hz:>7d}" for hz in SWEEP_FREQS)
          + "   (guitar to speaker, dB)")
    for name, controls, load in cases:
        f, db = sweep_case(controls, load)
        np.savetxt(os.path.join(OUT, "sweep", f"{name}.txt"),
                   np.column_stack([f, db]), fmt="%.6g")
        row = np.interp(np.log(SWEEP_FREQS), np.log(f), db)
        print(f"{name:11s}" + "".join(f"{x:7.1f}" for x in row))


FS = 48000.0
REF_OVERSAMPLE = 4  # simulate at 192 kHz, decimate to FS

# Long enough for the 22k / 16 uF preamp supply to settle (~8 time constants)
REF_SETTLE = 3.0
REF_NOTE = 1.2  # rounded to whole cycles so the note ends at a zero crossing
REF_RELEASE = 0.3
REF_PRE = 0.05  # idle kept ahead of the note, for the idle levels
REF_STEADY = 0.2  # measured at the end of the note, in whole cycles

REF_NODES = ["gtr", "g1a", "g1b", "v1a_p", "v1b_p", "v1_k", "mix", "v2a_p",
             "v2a_k", "pi_g", "pi_p", "pi_k", "g6a", "g6b", "pwr_p1",
             "pwr_p2", "pwr_k", "bp1", "bp2", "bp3", "spk_a"]

NOON = {"vol_normal": 0.5, "vol_bright": 0.5}
CRANKED = {"vol_normal": 1.0, "vol_bright": 1.0}

# Clipped transient cases: name, controls, guitar volts peak, Hz
REF_CASES = [
    ("noon_a005_f330", NOON, 0.05, 330),
    ("noon_a02_f82", NOON, 0.2, 82),
    ("noon_a02_f330", NOON, 0.2, 330),
    ("noon_a1_f330", NOON, 1.0, 330),
    ("crank_a005_f330", CRANKED, 0.05, 330),
    ("crank_a02_f82", CRANKED, 0.2, 82),
    ("crank_a02_f330", CRANKED, 0.2, 330),
    ("crank_a1_f82", CRANKED, 1.0, 82),
    ("crank_a02_f1000", CRANKED, 0.2, 1000),
    ("bright05_a02_f330", {"jumper": 0, "vol_bright": 0.5, "vol_normal": 0.0},
     0.2, 330),
    ("bright1_a02_f330", {"jumper": 0, "vol_bright": 1.0, "vol_normal": 0.0},
     0.2, 330),
    ("bright07_n1_a02_f330", {"jumper": 0, "vol_bright": 0.7,
                              "vol_normal": 1.0}, 0.2, 330),
    ("crank_t0_a02_f330", dict(CRANKED, tone=0.0), 0.2, 330),
    ("crank_t1_a02_f330", dict(CRANKED, tone=1.0), 0.2, 330),
]


def note_length(hz):
    return round(REF_NOTE * hz) / hz


def ref_case(case):
    """Runs one case; returns the 48 kHz node traces, t = 0 at note start."""
    import scipy.signal

    name, controls, amp, hz = case
    t0, dur = REF_SETTLE, note_length(hz)
    step = 1.0 / (FS * REF_OVERSAMPLE)
    stop = t0 + dur + REF_RELEASE
    source = (f"Bgtr gtr 0 v = {amp}*sin(6.2831853*{hz}*(time-{t0}))"
              f"*u(time-{t0})*u({t0 + dur}-time)")
    analysis = [".options method=gear reltol=1e-4",
                f".tran {step} {stop} {t0 - REF_PRE} {step}"]
    t, v = run_raw(netlist(controls, source, analysis), REF_NODES,
                   f"{name}.raw")
    out = {n: scipy.signal.resample_poly(v[n], 1, REF_OVERSAMPLE,
                                             padtype="line")
           .astype(np.float32) for n in REF_NODES}
    out["t"] = (np.arange(len(out["gtr"])) / FS - REF_PRE).astype(np.float32)
    return out


def steady_slice(hz):
    """The last REF_STEADY s of the note, in whole cycles, as a slice of a
    refs trace."""
    end = round((REF_PRE + note_length(hz)) * FS)
    return slice(end - round(round(REF_STEADY * hz) / hz * FS), end)


def harmonics_db(v, hz, orders=(2, 3, 5)):
    """Harmonics relative to the fundamental, dB, projected at their exact
    frequencies over v, which holds whole cycles."""
    t = np.arange(len(v)) / FS
    v = np.asarray(v, dtype=float)
    h = [abs(np.mean(v * np.exp(-2j * np.pi * k * hz * t)))
         for k in (1, *orders)]
    return [20 * np.log10(x / h[0] + 1e-12) for x in h[1:]]


def bias_shifts(r, idle, steady):
    """How far the PI and a 6V6 grid have moved from idle against their
    cathodes: grid blocking."""
    return [np.mean(r[g][steady] - r[k][steady]) -
            np.mean(r[g][idle] - r[k][idle])
            for g, k in (("pi_g", "pi_k"), ("g6a", "pwr_k"))]


def ref_summary(name, r, hz):
    t = r["t"]
    idle = t < 0
    steady = steady_slice(hz)
    end = t > t[-1] - 0.01
    spk = r["spk_a"][steady]
    sag1 = np.mean(r["bp1"][idle]) - np.mean(r["bp1"][steady])
    sag3 = np.mean(r["bp3"][idle]) - np.mean(r["bp3"][steady])
    left3 = np.mean(r["bp3"][idle]) - np.mean(r["bp3"][end])
    shift = bias_shifts(r, idle, steady)
    h = harmonics_db(spk, hz)
    return (f"{name:21s}{np.std(spk):7.2f}" + "".join(f"{x:6.1f}" for x in h)
            + f"{sag1:7.1f}{sag3:7.1f}{left3:7.1f}"
            + "".join(f"{x:7.2f}" for x in shift))


def cmd_refs(args):
    from concurrent.futures import ThreadPoolExecutor

    out_dir = os.path.join(OUT, "refs")
    os.makedirs(out_dir, exist_ok=True)
    cases = [c for c in REF_CASES if not args or c[0] in args]

    def one(case):
        path = os.path.join(out_dir, f"{case[0]}.npz")
        if not os.path.exists(path):
            np.savez(path, **ref_case(case))
        return case

    with ThreadPoolExecutor(max_workers=os.cpu_count()) as pool:
        done = list(pool.map(one, cases))
    print(f"{'case':21s}{'spk V':>7s}{'H2':>6s}{'H3':>6s}{'H5':>6s}"
          f"{'sag1':>7s}{'sag3':>7s}{'left3':>7s}{'pi gk':>7s}{'6v6 gk':>7s}")
    for name, _, _, hz in done:
        r = np.load(os.path.join(out_dir, f"{name}.npz"))
        print(ref_summary(name, r, hz))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    cmd, args = sys.argv[1], sys.argv[2:]
    cmds = {"bias": cmd_bias, "sweep": cmd_sweep, "refs": cmd_refs}
    cmds.get(cmd, lambda _: sys.exit(__doc__))(args)


if __name__ == "__main__":
    main()
