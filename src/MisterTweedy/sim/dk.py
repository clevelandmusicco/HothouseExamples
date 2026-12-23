#!/usr/bin/env python3
"""DK-method state-space extraction for MisterTweedy.

Reads the circuit tweedsim.netlist() hands ngspice, so the matrices and the
reference can't drift apart. Each tube is a set of ports: grid (vgk, ig),
plate (vpk, ip) and, for the 6V6, screen (vg2k, is). Trapezoidal companions
throughout; see the README for the matrix definitions.

    python3 dk.py stages [control=value ...]
    python3 dk.py coupling [caps=all|miller|preamp|none]
    python3 dk.py ac
    python3 dk.py check
    python3 dk.py compare [case ...] [fs=192000] [caps=all]
    python3 dk.py rates [case ...]
"""

import os
import re
import sys
import tempfile
import subprocess

import numpy as np

import tweedsim as ts

FS = 96000.0
VT = 0.025852  # thermal voltage of ngspice's default 27 C
DIODE_IS, DIODE_RS = 1e-9, 1.0  # the grid diode in models.lib

OUT = os.path.join(ts.OUT, "dk")


# --- models.lib parameters ---

def parse_value(s):
    s = s.strip().lower().rstrip("hfv")
    scale = {"meg": 1e6, "g": 1e9, "k": 1e3, "m": 1e-3, "u": 1e-6,
             "n": 1e-9, "p": 1e-12}
    m = re.fullmatch(r"([-+0-9.e]+)(meg|g|k|m|u|n|p)?", s)
    if not m:
        raise ValueError(f"can't read value {s!r}")
    return float(m.group(1)) * scale.get(m.group(2), 1.0)


def load_models():
    """Subckt name -> its params: dict, from models.lib."""
    text = open(os.path.join(ts.HERE, "models.lib")).read()
    text = re.sub(r"\n\+", " ", text)
    models = {}
    for line in text.splitlines():
        if line.lower().startswith(".subckt"):
            head, _, params = line.partition("params:")
            name = head.split()[1]
            models[name] = {k: parse_value(v) for k, v in
                            re.findall(r"(\w+)=([^\s]+)", params)}
    return models


MODELS = load_models()


# --- Tube currents (Koren, as in models.lib) ---

def triode_ip(m, vgk, vpk):
    arg = np.minimum(m["kp"] * (1 / m["mu"] + vgk / np.sqrt(m["kvb"] + vpk**2)),
                     80)
    e1 = vpk / m["kp"] * np.log1p(np.exp(arg))
    return 2 * np.maximum(e1, 0) ** m["ex"] / m["kg1"]


def pentode_ip(m, vgk, vpk, vg2k):
    arg = np.minimum(m["kp"] * (1 / m["mu"] + vgk / np.maximum(vg2k, 1)), 80)
    e1 = vg2k / m["kp"] * np.log1p(np.exp(arg))
    return (2 * np.maximum(e1, 0) ** m["ex"] / m["kg1"]
            * np.arctan(np.maximum(vpk, 0) / m["kvb"]))


def pentode_is(m, vgk, vg2k):
    return np.maximum(vg2k / m["mu"] + vgk, 0) ** m["ex"] / m["kg2"]


def grid_ig(m, vgk):
    """RGI in series with the grid diode, solved for the current."""
    v = np.asarray(vgk, dtype=float)
    r = m["rgi"] + DIODE_RS
    # Newton on s = ln(1 + i/Is): convex and increasing, started to the right
    vp = np.maximum(v, 1e-9)
    s = np.minimum(vp / VT, np.log1p(vp / (DIODE_IS * r)))
    for _ in range(60):
        es = np.exp(s)
        s = s - (DIODE_IS * (es - 1) * r + VT * s - vp) / (DIODE_IS * es * r + VT)
    ig = DIODE_IS * np.expm1(s)
    return np.where(v > 0, ig, DIODE_IS * np.expm1(np.maximum(v, -40 * VT) / VT))


def tube_currents(model, pv):
    """pv: port voltages in port order (g, p[, s]; d for a rectifier).
    Returns port currents."""
    m = MODELS[model]
    if model == "RECT5Y3":
        return [m["kc"] * np.maximum(pv[0], 0) ** 1.5]
    if model == "6V6GT":
        vgk, vpk, vg2k = pv
        return [grid_ig(m, vgk), pentode_ip(m, vgk, vpk, vg2k),
                pentode_is(m, vgk, vg2k)]
    vgk, vpk = pv
    return [grid_ig(m, vgk), triode_ip(m, vgk, vpk)]


def tube_jacobian(model, pv, h=1e-3):
    """d(port currents)/d(port voltages), central differences."""
    pv = [np.asarray(x, dtype=float) for x in pv]
    n = len(pv)
    jac = np.zeros((n, n) + pv[0].shape)
    for c in range(n):
        up = [x + (h if k == c else 0) for k, x in enumerate(pv)]
        dn = [x - (h if k == c else 0) for k, x in enumerate(pv)]
        iu, idn = tube_currents(model, up), tube_currents(model, dn)
        for r in range(n):
            jac[r, c] = (iu[r] - idn[r]) / (2 * h)
    return jac


# --- Netlist to elements ---

TUBE_NODES = {"12AX7": "pgk", "12AY7": "pgk", "6V6GT": "pgks", "RECT5Y3": "pk"}


TUBE_CAPS = ("all", "miller", "preamp", "none")
# Tubes with voltage gain from grid to plate; the PI and 6V6 Miller caps
# move the response by under 0.1 dB
GAIN_TUBES = {"X1a", "X1b", "X2a"}


def parse_netlist(net, tube_caps="all"):
    """Returns (elements, tubes). Element: (kind, name, nodes, value).

    tube_caps: 'all' three interelectrode caps (as ngspice has them),
    'miller' grid-plate only, which also breaks the g-k-p cap loop,
    'preamp' grid-plate on GAIN_TUBES only, 'none'.
    """
    elems, tubes = [], []
    for line in net.splitlines():
        if not line or line[0] in "*." or line[0] in "B":
            continue
        f = line.split()
        name, kind = f[0], f[0][0].upper()
        if kind in "RCL":
            elems.append((kind, name, f[1:3], parse_value(f[3])))
        elif kind == "K":
            elems.append(("K", name, f[1:3], float(f[3])))
        elif kind == "V":
            elems.append(("V", name, f[1:3], 0.0))
        elif kind == "X":
            model, nodes = f[-1], f[1:-1]
            if model in TUBE_NODES:
                t = dict(zip(TUBE_NODES[model], nodes), name=name, model=model)
                tubes.append(t)
                m = MODELS[model]
                if model == "RECT5Y3":
                    continue
                if tube_caps in ("all", "miller") or (
                        tube_caps == "preamp" and name in GAIN_TUBES):
                    gp = m.get("cgp", m.get("cpg1"))
                    elems.append(("C", f"{name}.cgp", [t["g"], t["p"]], gp))
                if tube_caps == "all":
                    elems += [("C", f"{name}.cgk", [t["g"], t["k"]], m["ccg"]),
                              ("C", f"{name}.cpk", [t["p"], t["k"]], m["ccp"])]
            elif model == "P12Q8":
                m, (a, b) = MODELS[model], nodes
                n1, n2, n3 = f"{name}.n1", f"{name}.n2", f"{name}.n3"
                w = 2 * np.pi * m["fs"]
                elems += [("R", f"{name}.re", [a, n1], m["re"]),
                          ("L", f"{name}.le1", [n1, n3], m["le1"]),
                          ("L", f"{name}.le2", [n3, n2], m["le2"]),
                          ("R", f"{name}.r2", [n3, n2], m["r2"]),
                          ("R", f"{name}.res", [n2, b], m["res"]),
                          ("C", f"{name}.cmes", [n2, b], m["qes"] / (w * m["re"])),
                          ("L", f"{name}.lces", [n2, b], m["re"] / (w * m["qes"]))]
            else:
                raise ValueError(f"no DK expansion for {model}")
        else:
            raise ValueError(f"can't place {line!r}")
    return elems, tubes


def tube_ports(tubes):
    """(tube, kind, +node, -node); current flows + to - through the tube."""
    ports = []
    for t in tubes:
        if t["model"] == "RECT5Y3":
            ports.append((t, "d", t["p"], t["k"]))
            continue
        ports.append((t, "g", t["g"], t["k"]))
        ports.append((t, "p", t["p"], t["k"]))
        if "s" in t:
            ports.append((t, "s", t["s"], t["k"]))
    return ports


# --- DK system ---

class DK:
    """v = Dx x + Du u + K i;  x' = A x + B u + C i;  y = Ex x + Eu u + Ei i.

    u: voltage sources (their values), then current injections into nodes.
    i: tube port currents. y: node voltages and source currents (delivered
    into the circuit by the source).
    """

    def __init__(self, elems, tubes, fs=FS, drive=(), inject=(), outputs=()):
        elems = list(elems) + [("V", f"Vdrv_{n}", [n, "0"], 0.0) for n in drive]
        nodes = sorted(({n for k, _, ns, _ in elems if k != "K" for n in ns} |
                        {t[k] for t in tubes for k in TUBE_NODES[t["model"]]})
                       - {"0"})
        idx = {n: i for i, n in enumerate(nodes)}
        vsrc = [e for e in elems if e[0] == "V"]
        nn, nv = len(nodes), len(vsrc)
        n = nn + nv

        def col(a, b=None):
            c = np.zeros(n)
            if a != "0":
                c[idx[a]] += 1
            if b is not None and b != "0":
                c[idx[b]] -= 1
            return c

        M = np.zeros((n, n))
        for kind, _, (a, b), val in elems:
            if kind == "R":
                c = col(a, b)
                M += np.outer(c, c) / val
        caps = [e for e in elems if e[0] == "C"]
        inds = [e for e in elems if e[0] == "L"]
        # Inductance matrix with the K couplings, then T/2 L^-1
        lname = {e[1]: k for k, e in enumerate(inds)}
        lmat = np.diag([e[3] for e in inds]).astype(float)
        for kind, _, (l1, l2), k in elems:
            if kind == "K":
                i, j = lname[l1], lname[l2]
                lmat[i, j] = lmat[j, i] = k * np.sqrt(lmat[i, i] * lmat[j, j])
        gam_l = np.linalg.inv(lmat) / (2 * fs) if inds else np.zeros((0, 0))
        gam_c = np.diag([2 * fs * e[3] for e in caps])
        ns = len(caps) + len(inds)
        gam = np.zeros((ns, ns))
        gam[:len(caps), :len(caps)] = gam_c
        gam[len(caps):, len(caps):] = gam_l
        Nb = np.column_stack([col(*e[2]) for e in caps + inds]) if ns else \
            np.zeros((n, 0))
        M += Nb @ gam @ Nb.T
        for k, (_, _, (a, b), _) in enumerate(vsrc):
            c = col(a, b)
            M[:, nn + k] += c
            M[nn + k, :] += c
        # History currents: +x into a cap's first node, -x for an inductor
        sign = np.array([1.0] * len(caps) + [-1.0] * len(inds))
        Rx = Nb * sign
        Ru = np.zeros((n, nv + len(inject)))
        for k in range(nv):
            Ru[nn + k, k] = 1.0
        for k, node in enumerate(inject):
            Ru[idx[node], nv + k] = 1.0
        ports = tube_ports(tubes)
        Np = np.column_stack([col(p, q) for _, _, p, q in ports]) if ports \
            else np.zeros((n, 0))
        Ri = -Np
        Minv = np.linalg.inv(M)
        No = []
        for o in outputs:
            if o.startswith("i:"):
                c = np.zeros(n)
                c[nn + [e[1] for e in vsrc].index(o[2:])] = -1.0
                No.append(c)
            else:
                No.append(col(o))
        No = np.column_stack(No) if No else np.zeros((n, 0))
        Z = np.diag(-sign)
        self.Dx, self.Du, self.K = (Np.T @ Minv @ R for R in (Rx, Ru, Ri))
        self.A = Z + 2 * gam @ Nb.T @ Minv @ Rx
        self.B = 2 * gam @ Nb.T @ Minv @ Ru
        self.C = 2 * gam @ Nb.T @ Minv @ Ri
        self.Ex, self.Eu, self.Ei = (No.T @ Minv @ R for R in (Rx, Ru, Ri))
        self.states = [e[1] for e in caps + inds]
        self.inputs = [e[1] for e in vsrc] + [f"inj_{x}" for x in inject]
        self.ports = ports
        self.port_names = [f"{t['name']}.{k}" for t, k, _, _ in ports]
        self.outputs = list(outputs)
        self.n_unknowns = n

    def jacobian(self, op):
        """Block-diagonal d(i)/d(v) at node voltages op (dict)."""
        nport = len(self.ports)
        df = np.zeros((nport, nport))
        for t in dict.fromkeys(id(p[0]) for p in self.ports):
            sub = [j for j, p in enumerate(self.ports) if id(p[0]) == t]
            tube = self.ports[sub[0]][0]
            pv = [op[self.ports[j][2]] - op[self.ports[j][3]] for j in sub]
            df[np.ix_(sub, sub)] = tube_jacobian(tube["model"], pv)
        return df

    def linearised(self, df):
        """Incremental state space (A, B, C, D) with the tubes linearised."""
        w = np.linalg.inv(np.eye(len(df)) - self.K @ df)
        a = self.A + self.C @ df @ w @ self.Dx
        b = self.B + self.C @ df @ w @ self.Du
        c = self.Ex + self.Ei @ df @ w @ self.Dx
        d = self.Eu + self.Ei @ df @ w @ self.Du
        return a, b, c, d


def freq_response(ss, f, fs, in_col, out_row):
    a, b, c, d = ss
    z = np.exp(2j * np.pi * np.asarray(f) / fs)
    eye = np.eye(len(a))
    return np.array([c[out_row] @ np.linalg.solve(zz * eye - a, b[:, in_col])
                     + d[out_row, in_col] for zz in z])


# --- ngspice operating point ---

def op_point(controls, load="p12q"):
    net = ts.netlist(controls, "Vgtr gtr 0 0", [], supply="dc", load=load)
    elems, tubes = parse_netlist(net)
    nodes = sorted({n for k, _, ns, _ in elems if k != "K" for n in ns} - {"0"})
    nodes = [n for n in nodes if "." not in n]
    with tempfile.TemporaryDirectory() as tmp:
        cir, data = os.path.join(tmp, "op.cir"), os.path.join(tmp, "op.txt")
        body = net.replace(".end\n", "") + ".control\nop\n"
        body += f"wrdata {data} " + " ".join(f"v({x})" for x in nodes)
        body += "\n.endc\n.end\n"
        open(cir, "w").write(body)
        res = subprocess.run([ts.NGSPICE, "-b", cir], capture_output=True,
                             text=True)
        if res.returncode != 0 or not os.path.exists(data):
            sys.exit(res.stdout[-3000:] + res.stderr[-3000:])
        d = np.loadtxt(data)
    op = {x: d[2 * k + 1] for k, x in enumerate(nodes)}
    op["0"] = 0.0
    return op


def whole_amp(controls, fs=FS, load="p12q", tube_caps="all", drive=(),
              supply="dc"):
    net = ts.netlist(controls, "Vgtr gtr 0 0", [], supply=supply, load=load)
    elems, tubes = parse_netlist(net, tube_caps)
    if drive:
        supply = {"Rd1", "Cf2", "Rd2", "Cf3"}
        elems = [e for e in elems if e[1] not in supply]
    return DK(elems, tubes, fs, drive=drive, outputs=["spk_a"])


# --- Stages, as the decoupled firmware design cuts them ---

# Coupling caps and grid leaks go with the stage driving them; the next
# stage sees that node as a voltage source and hands back its grid current.
# The PI's leak returns to pi_j, so both stages hold it: V2a with pi_j as
# an input (a sample late), the PI with its own pi_j.
STAGES = [
    ("v1", ["Rin_b", "Rst_bh", "Rst_bl", "Rin_n", "Vnhi", "Rst_nh",
            "Rst_nl", "X1a", "X1b", "Rp1a", "Rp1b", "Rk1", "Ck1", "Cc1a",
            "Cc1b", "Rvn_g", "Rvn_m", "Rvb_g", "Rvb_m", "Cbr", "Rt_top",
            "Rt_cut", "Ct", "Vgtr"],
     ["bp3"], ["mix"], ["mix", "i:Vdrv_bp3"]),
    ("v2a", ["X2a", "Rp2a", "Rk2a", "Ck2a", "Cc2a", "Rpi_g"],
     ["mix", "bp3", "pi_j"], ["pi_g"], ["pi_g", "i:Vdrv_mix", "i:Vdrv_bp3"]),
    ("pi", ["X2b", "Rpi_p", "Rpi_b", "Rpi_t", "Rpi_g", "Ccp1", "Ccp2",
            "Rgl1", "Rgl2"],
     ["pi_g", "bp3"], ["pg1", "pg2"],
     ["pg1", "pg2", "i:Vdrv_pi_g", "i:Vdrv_bp3"]),
    ("power", ["Rgs1", "Rgs2", "X3", "X4", "Rk6", "Ck6", "Rot1", "Lot1",
               "Rot2", "Lot2", "Lots", "Kot12", "Kot1s", "Kot2s", "Rots",
               "Cot1", "Cot2", "Xspk"],
     ["pg1", "pg2", "bp1", "bp2"], [],
     ["spk_a", "i:Vdrv_pg1", "i:Vdrv_pg2", "i:Vdrv_bp1", "i:Vdrv_bp2"]),
    ("supply", ["Vbp1", "Rd1", "Cf2", "Rd2", "Cf3"],
     [], ["bp2", "bp3"], ["bp2", "bp3"]),
]
STAGE_OF_TUBE = {"X1a": 0, "X1b": 0, "X2a": 1, "X2b": 2, "X3": 3, "X4": 3}


def stage_dk(controls, stage, fs=FS, tube_caps="all"):
    name, members, drive, inject, outputs = stage
    net = ts.netlist(controls, "Vgtr gtr 0 0", [], supply="dc")
    elems, tubes = parse_netlist(net, tube_caps)
    base = lambda s: s.split(".")[0]
    placed = {e for st in STAGES for e in st[1]}
    stray = {base(e[1]) for e in elems} - placed
    stray |= {t["name"] for t in tubes} - placed
    if stray:
        sys.exit(f"elements in no stage: {sorted(stray)}")
    elems = [e for e in elems if base(e[1]) in members]
    tubes = [t for t in tubes if t["name"] in members]
    return DK(elems, tubes, fs, drive=drive, inject=inject, outputs=outputs)


def marginal(dk, a):
    """Modes on the unit circle, and whether any input or port current
    reaches them (left eigenvector against B and C)."""
    w, vl = np.linalg.eig(a.T)
    on = [k for k in range(len(w)) if abs(w[k]) > 0.99999]
    if not on:
        return "no modes on |z| = 1"
    parts = []
    for k in on:
        drive = np.abs(vl[:, k] @ np.hstack([dk.B, dk.C])).max()
        parts.append(f"z={w[k].real:+.4f} " +
                     ("driven" if drive > 1e-9 else "unreachable"))
    return "modes " + ", ".join(parts)


def cmd_stages(args):
    controls = ts.parse_controls(args)
    c = dict(ts.DEFAULT_CONTROLS, **controls)
    op = op_point(c)
    os.makedirs(OUT, exist_ok=True)
    corners = [dict(c, vol_normal=a, vol_bright=b, tone=t)
               for a in (0, 1) for b in (0, 1) for t in (0, 1)]
    corners.append(dict(c, jumper=1 - c["jumper"]))
    print(f"controls {c}, fs {FS:.0f}\n")
    for st in STAGES:
        name = st[0]
        for caps in TUBE_CAPS:
            dk = stage_dk(c, st, tube_caps=caps)
            tag = f"tube caps {caps}"
            rho = max(abs(np.linalg.eigvals(dk.A))) if dk.states else 0.0
            line = (f"{name:7s} {tag:15s} states {len(dk.states):2d}  "
                    f"inputs {len(dk.inputs)}  ports {len(dk.ports)}  "
                    f"MNA {dk.n_unknowns}x{dk.n_unknowns}  rho(A) {rho:.6f}")
            if dk.ports:
                a, _, _, _ = dk.linearised(dk.jacobian(op))
                eig = np.linalg.eigvals(a) if len(a) else np.zeros(0)
                line += (f"  rho(A lin) {max(abs(eig), default=0):.6f}"
                         f"  {marginal(dk, a)}")
            print(line)
        dk = stage_dk(c, st, tube_caps="miller")
        print("  states (miller):", " ".join(dk.states))
        print("  inputs:", " ".join(dk.inputs))
        varies = set()
        for cc in corners:
            other = stage_dk(cc, st, tube_caps="miller")
            for m in ("A", "B", "C", "Dx", "Du", "K", "Ex", "Eu", "Ei"):
                x, y = getattr(dk, m), getattr(other, m)
                if x.shape != y.shape or not np.allclose(x, y, rtol=1e-9,
                                                         atol=1e-15):
                    varies.add(m)
        print("  change with knobs/jumper:",
              " ".join(sorted(varies)) if varies else "none")
        np.savez(os.path.join(OUT, f"{name}.npz"), A=dk.A, B=dk.B, C=dk.C,
                 Dx=dk.Dx, Du=dk.Du, K=dk.K, Ex=dk.Ex, Eu=dk.Eu, Ei=dk.Ei,
                 states=dk.states, inputs=dk.inputs, ports=dk.port_names,
                 outputs=dk.outputs)
    print("\nSource resistance each stage sees at its input, tubes at idle:")
    for st in STAGES[:3]:
        dk = stage_dk(c, st)
        _, _, _, d = dk.linearised(dk.jacobian(op))
        nv = len(dk.inputs) - len(st[3])
        for j, node in enumerate(st[3]):
            row = dk.outputs.index(node)
            r_now = d[row, nv + j]
            rs = []
            for cc in corners[:-1]:
                o = stage_dk(cc, st)
                _, _, _, dd = o.linearised(o.jacobian(op_point(cc)))
                rs.append(dd[row, nv + j])
            print(f"  {node:5s} from {st[0]:4s}: {r_now / 1e3:7.1f}k now, "
                  f"{min(rs) / 1e3:.1f}k to {max(rs) / 1e3:.1f}k over the "
                  f"knob corners")


# --- Coupling check against the refs traces ---

# Solver layouts: port groups in solve order. Inside a group everything is
# solved together; a group sees later groups' currents a sample late.
LAYOUTS = {
    "bench": [["X1a.g", "X1b.g"], ["X1a.p", "X1b.p"], ["X2a.g", "X2a.p"],
              ["X2b.g", "X2b.p"], ["X3.g", "X4.g"], ["X3.p", "X4.p"],
              ["X3.s", "X4.s"]],
    "pair grids in newton": [
        ["X1a.g", "X1b.g", "X1a.p", "X1b.p"], ["X2a.g", "X2a.p"],
        ["X2b.g", "X2b.p"], ["X3.g", "X4.g", "X3.p", "X4.p"],
        ["X3.s", "X4.s"]],
    "next grid upstream": [
        ["X1a.g", "X1b.g", "X1a.p", "X1b.p", "X2a.g"], ["X2a.p"],
        ["X2b.g", "X2b.p", "X3.g", "X4.g"], ["X3.p", "X4.p"],
        ["X3.s", "X4.s"]],
    "v2a+pi merged": [
        ["X1a.g", "X1b.g", "X1a.p", "X1b.p", "X2a.g"],
        ["X2a.p", "X2b.g", "X2b.p", "X3.g", "X4.g"], ["X3.p", "X4.p"],
        ["X3.s", "X4.s"]],
}


def late_terms(dk, layout):
    """The part of K a layout takes a sample late: port b's current into
    port a's voltage, b solved in a later group than a."""
    group = {p: g for g, ports in enumerate(layout) for p in ports}
    order = [group[n] for n in dk.port_names]
    late = np.zeros_like(dk.K)
    for a in range(len(order)):
        for b in range(len(order)):
            if order[b] > order[a]:
                late[a, b] = dk.K[a, b]
    return late


def trace_ports(dk, r):
    """Port voltages, currents and Jacobians over a refs trace."""
    n, t_len = len(dk.ports), len(r["t"])
    volts, amps = np.zeros((n, t_len)), np.zeros((n, t_len))
    df = np.zeros((t_len, n, n))
    for t in dict.fromkeys(id(p[0]) for p in dk.ports):
        sub = [j for j, p in enumerate(dk.ports) if id(p[0]) == t]
        tube = dk.ports[sub[0]][0]
        pv = [r[dk.ports[j][2]].astype(float) -
              (r[dk.ports[j][3]].astype(float) if dk.ports[j][3] != "0" else 0)
              for j in sub]
        volts[sub] = pv
        amps[sub] = tube_currents(tube["model"], pv)
        df[:, sub[0]:sub[-1] + 1, sub[0]:sub[-1] + 1] = \
            np.moveaxis(tube_jacobian(tube["model"], pv), -1, 0)
    return volts, amps, df


def cmd_coupling(args):
    """For each solver layout, the error the late terms put on the tube
    currents (through each tube's linearised response, with everything the
    layout keeps in place), against each current's own swing, worst over
    the refs."""
    caps = "preamp"
    for arg in args:
        if not arg.startswith("caps=") or arg[5:] not in TUBE_CAPS:
            sys.exit(f"coupling takes caps=<{'|'.join(TUBE_CAPS)}>")
        caps = arg[5:]
    ref_dir = os.path.join(ts.OUT, "refs")
    if not os.path.isdir(ref_dir):
        sys.exit("run 'tweedsim.py refs' first")
    for fs in (FS, FS / 2):
        worst = {}
        for name, controls, _, _ in ts.REF_CASES:
            c = dict(ts.DEFAULT_CONTROLS, **controls)
            r = np.load(os.path.join(ref_dir, f"{name}.npz"))
            full = whole_amp(c, fs, tube_caps=caps)
            # B+2 and B+3 held ideal: the supply's part of K, always late
            held = whole_amp(c, fs, tube_caps=caps, drive=["bp2", "bp3"])
            _, i, df = trace_ports(full, r)
            # Current step per solver sample; refs are at 48 kHz
            step = np.diff(i, axis=1) * (ts.FS / fs)
            df = df[1:]
            n = len(full.ports)
            # A grid that barely conducts has no swing worth comparing with
            swing = np.maximum(np.std(i, axis=1), 10e-6)
            cases = {k: late_terms(held, v) for k, v in LAYOUTS.items()}
            cases["(supply, any layout)"] = full.K - held.K
            for kind, late in cases.items():
                kept = held.K - (late if kind in LAYOUTS else 0)
                lhs = np.eye(n) - df @ kept
                ev = (late @ step).T[:, :, None]
                di = np.linalg.solve(lhs, df @ ev)[:, :, 0].T
                rms = np.sqrt(np.mean(di ** 2, axis=1))
                rel = rms / swing
                for pk in ("p", "g"):
                    idx = [j for j, p in enumerate(full.ports) if p[1] == pk]
                    a = idx[int(np.argmax(rel[idx]))]
                    db = 20 * np.log10(rel[a] + 1e-30)
                    w = worst.setdefault(kind, {})
                    if pk not in w or db > w[pk][0]:
                        w[pk] = (db, rms[a], full.port_names[a], name)
        print(f"\nfs {fs:.0f}, tube caps {caps}: worst current error rms vs "
              f"that current's swing over refs (dB, then rms uA; swing floored at 10 uA)")
        print(f"  {'layout':21s} {'plate':>6s} {'uA':>6s}  {'port, case':26s}"
              f" {'grid':>6s} {'uA':>6s}  port, case")
        for kind, w in worst.items():
            print(f"  {kind:21s}" + "".join(
                f" {w[k][0]:6.1f} {w[k][1] * 1e6:6.1f}  "
                f"{w[k][2] + ', ' + w[k][3]:26s}" for k in ("p", "g")))
    print("\nGroup sizes (ports solved together):")
    for kind, layout in LAYOUTS.items():
        print(f"  {kind:21s} " + "  ".join(str(len(g)) for g in layout))


# --- Linear check against ngspice ---

def cmd_ac(args):
    f_check = np.array(ts.SWEEP_FREQS, dtype=float)
    print(f"Linearised whole-amp DK vs ngspice .ac, dB error "
          f"(DK - ngspice). 'dewarped' evaluates the DK at the bilinear "
          f"pre-warped frequency, so only modelling differences are left.")
    print(f"{'case':11s} {'fs':>6s} {'mode':9s}" +
          "".join(f"{hz:>7d}" for hz in ts.SWEEP_FREQS) + "  worst")
    for name, controls, load in ts.SWEEP_CASES:
        c = dict(ts.DEFAULT_CONTROLS, **controls)
        f_sp, db_sp = ts.sweep_case(c, load)
        op = op_point(c, load)
        for fs in (FS, FS / 2):
            dk = whole_amp(c, fs, load)
            ss = dk.linearised(dk.jacobian(op))
            keep = f_sp <= 10500  # the 1/72-decade grid steps over 10k
            grid, ref = f_sp[keep], db_sp[keep]
            for mode in ("dewarped", "as run"):
                fd = grid if mode == "as run" else \
                    fs / np.pi * np.arctan(np.pi * grid / fs)
                h = freq_response(ss, fd, fs, dk.inputs.index("Vgtr"), 0)
                err = 20 * np.log10(np.abs(h)) - ref
                row = np.interp(np.log(f_check), np.log(grid), err)
                print(f"{name:11s} {fs / 1e3:5.0f}k {mode:9s}" +
                      "".join(f"{x:7.2f}" for x in row) +
                      f"  {np.max(np.abs(err)):7.2f}")


# --- The firmware's builder (../dk.h) against this one ---

CHECK_TOL = 1e-9
# A direct gain this small is a path the circuit doesn't have, left over
# from rounding: compared in absolute terms against CHECK_ABS
ZERO_GAIN, CHECK_ABS = 1e-6, 1e-12


def check_parts(exe):
    out = subprocess.run([exe, "parts"], capture_output=True, text=True,
                         check=True).stdout
    want = dict(ts.PARTS, BP1_IDLE=ts.BP1_IDLE, DIODE_IS=DIODE_IS,
                DIODE_RS=DIODE_RS, VT=VT,
                **{k: v for k, v in ts.ASSUMED.items()
                   if isinstance(v, (int, float))})
    bad = []
    seen, models = set(), set()
    for line in out.splitlines():
        f = line.split()
        if f[0] == "part":
            seen.add(f[1])
            if f[1] not in want or float(f[2]) != want[f[1]]:
                bad.append(f"{f[1]} dk.h {f[2]}, tweedsim {want.get(f[1])}")
        else:
            models.add(f[1])
            got = dict(zip(f[2::2], map(float, f[3::2])))
            ref = MODELS[f[1]]
            for k in set(got) | set(ref):
                if k not in got or k not in ref or \
                        abs(got[k] - ref[k]) > 1e-12 * abs(ref[k]):
                    bad.append(f"{f[1]} {k}: dk.h {got.get(k)}, "
                               f"models.lib {ref.get(k)}")
    bad += [f"{k} missing from dk.h" for k in
            (set(want) - seen) | (set(MODELS) - models)]
    print(f"parts and models: {len(seen)} parts, {len(MODELS)} models, " +
          ("match" if not bad else "MISMATCH"))
    for b in bad:
        print("  " + b)
    return not bad


TUBE_TOL, JAC_TOL = 1e-9, 1e-5


def check_tubes(exe):
    """dk.h's port currents against tube_currents, and its analytic
    Jacobian against central differences, over random port voltages away
    from the equations' kinks."""
    rng = np.random.default_rng(1)
    ranges = {"12AX7": [(-60, 5), (-50, 450)], "12AY7": [(-60, 5), (-50, 450)],
              "6V6GT": [(-80, 10), (-50, 500), (-10, 400)],
              "RECT5Y3": [(-600, 150)]}
    lines, pts = [], []
    for model, rg in ranges.items():
        m = MODELS[model]
        v = np.column_stack([rng.uniform(a, b, 4000) for a, b in rg])
        near = np.any(np.abs(v) < 0.01, axis=1)
        if model == "6V6GT":
            near |= (np.abs(v[:, 2] - 1) < 0.01) | \
                (np.abs(v[:, 2] / m["mu"] + v[:, 0]) < 0.01)
        v = v[~near]
        pts.append((model, v))
        lines += [model + "".join(f" {float(x)!r}" for x in row) + "\n" for row in v]
    out = subprocess.run([exe, "tubes"], input="".join(lines),
                         capture_output=True, text=True, check=True).stdout
    got = np.array([list(map(float, x.split())) for x in out.splitlines()],
                   dtype=object)
    row, ok = 0, True
    h = 1e-4
    for model, v in pts:
        n = v.shape[1]
        g = np.array([np.array(x, dtype=float) for x in got[row:row + len(v)]])
        row += len(v)
        ref = np.array(tube_currents(model, list(v.T)))
        err_i = np.max(np.abs(g[:, :n].T - ref) / (np.abs(ref) + 1e-15))
        jac = np.zeros((n, n, len(v)))
        for c in range(n):
            up, dn = v.copy(), v.copy()
            up[:, c] += h
            dn[:, c] -= h
            jac[:, c] = (np.array(tube_currents(model, list(up.T))) -
                         np.array(tube_currents(model, list(dn.T)))) / (2 * h)
        gj = g[:, n:].T.reshape(n, n, len(v))
        floor = 1e-6 * np.max(np.abs(jac), axis=2, keepdims=True) + 1e-15
        err_j = np.max(np.abs(gj - jac) / (np.abs(jac) + floor))
        good = err_i <= TUBE_TOL and err_j <= JAC_TOL
        ok &= good
        print(f"  {model:8s} {len(v)} points: currents {err_i:.1e}, "
              f"Jacobian {err_j:.1e} {'' if good else 'FAIL'}")
    return ok


def parse_dkcheck(out):
    cases, cur = [], None
    for line in out.splitlines():
        f = line.split()
        if f[0] == "case":
            cur = {"case": " ".join(f[1:])}
            cases.append(cur)
        elif f[0] == "failed":
            cur["failed"] = True
        elif f[0] == "unknowns":
            cur["unknowns"] = int(f[1])
        elif f[0] in ("states", "inputs", "ports"):
            cur[f[0]] = f[1:]
        elif f[0] == "mat":
            r, c = int(f[2]), int(f[3])
            cur[f[1]] = np.array(f[4:], dtype=float).reshape(r, c)
    return cases


def cmd_check(args):
    """dk.h's parts, models and matrices against this file's."""
    exe = build_host("dkcheck")
    ok = check_parts(exe)
    print(f"port currents (limit {TUBE_TOL:.0e}) and Jacobians (limit "
          f"{JAC_TOL:.0e} against central differences), worst relative:")
    ok &= check_tubes(exe)
    controls = [dict(ts.DEFAULT_CONTROLS)]
    controls += [dict(ts.DEFAULT_CONTROLS, vol_normal=a, vol_bright=b, tone=t)
                 for a in (0, 1) for b in (0, 1) for t in (0, 1)]
    controls.append(dict(ts.DEFAULT_CONTROLS, jumper=0))
    stages = {st[0]: st for st in STAGES}
    jobs = []
    for c in controls:
        for fs in (FS, FS / 2):
            for caps in TUBE_CAPS:
                for name in list(stages) + ["whole", "whole_held"]:
                    whole = name.startswith("whole")
                    for load in (("p12q", "r8") if name == "whole"
                                 else ("p12q",)):
                        for supply in (("dc", "rectifier") if whole
                                       else ("dc",)):
                            jobs.append((c, fs, caps, load, supply, name))
    lines = "".join(f"{c['vol_normal']!r} {c['vol_bright']!r} {c['tone']!r} "
                    f"{c['jumper']} {fs!r} {caps} {load} {supply} {name}\n"
                    for c, fs, caps, load, supply, name in jobs)
    out = subprocess.run([exe], input=lines, capture_output=True, text=True,
                         check=True).stdout
    got = parse_dkcheck(out)
    if len(got) != len(jobs):
        sys.exit(f"dkcheck answered {len(got)} of {len(jobs)} cases")
    mats = ("A", "B", "C", "Dx", "Du", "K", "Ex", "Eu", "Ei")
    worst = {}
    for (c, fs, caps, load, supply, name), g in zip(jobs, got):
        if name in stages:
            ref = stage_dk(c, stages[name], fs, caps)
        else:
            drive = ["bp2", "bp3"] if name == "whole_held" else ()
            ref = whole_amp(c, fs, load, caps, drive, supply)
        tag = f"{name} {caps} {load} {supply} fs {fs:.0f} {c}"
        if g.get("failed"):
            print(f"  {tag}: dk.h build failed")
            ok = False
            continue
        names = {"states": ref.states, "inputs": ref.inputs,
                 "ports": ref.port_names}
        for k, v in names.items():
            if g[k] != list(v):
                print(f"  {tag}: {k} dk.h {g[k]}, dk.py {list(v)}")
                ok = False
        if g["unknowns"] != ref.n_unknowns:
            print(f"  {tag}: {g['unknowns']} unknowns, dk.py "
                  f"{ref.n_unknowns}")
            ok = False
        for m in mats:
            x, y = g[m], getattr(ref, m)
            if x.shape != y.shape:
                print(f"  {tag}: {m} shape {x.shape}, dk.py {y.shape}")
                ok = False
                continue
            if not y.size:
                continue
            scale = np.max(np.abs(y))
            diff = np.max(np.abs(x - y))
            if scale == 0 or (m in ("Du", "Eu") and scale < ZERO_GAIN):
                err, absolute = diff / CHECK_ABS * CHECK_TOL, True
            else:
                err, absolute = diff / scale, False
            w = worst.setdefault((name, m), (0.0, False, ""))
            if err > w[0]:
                worst[(name, m)] = (err, absolute, tag)
    print(f"matrices: {len(jobs)} cases (knob corners, jumper, fs {FS:.0f} "
          f"and {FS / 2:.0f}, every tube cap set, fixed B+1 and the "
          f"rectifier); worst max|dk.h - dk.py| "
          f"over max|dk.py|, per matrix. 'a': no direct path (max gain under "
          f"{ZERO_GAIN:.0e}), max|dk.h - dk.py| shown, limit {CHECK_ABS:.0e}")
    targets = list(stages) + ["whole", "whole_held"]
    print(f"  {'stage':10s}" + "".join(f"{m:>10s}" for m in mats))
    for name in targets:
        row = [worst.get((name, m), (0.0, False, "")) for m in mats]
        print(f"  {name:10s}" + "".join(
            f"{e * CHECK_ABS / CHECK_TOL:9.1e}a" if a else f"{e:9.1e} "
            for e, a, _ in row))
        ok &= max(e for e, _, _ in row) <= CHECK_TOL
    print(f"{'PASS' if ok else 'FAIL'} (tolerance {CHECK_TOL:.0e})")
    if not ok:
        sys.exit(1)


# --- The whole-amp truth model (host/truth.cpp) against the refs ---

# Pass limits; the floors keep tiny quantities from failing on relative terms
BIAS_REL, BIAS_ABS = 0.002, 0.01
LEVEL_DB, HARM_DB, HARM_FLOOR = 0.2, 1.0, -40.0
SAG_REL, SAG_ABS = 0.05, 0.5
SHIFT_REL, SHIFT_ABS = 0.10, 0.2
COMPARE_LP = 10000.0
HARMONICS = range(2, 10)


def build_host(name):
    exe = os.path.join(ts.OUT, name)
    src = os.path.join(ts.HERE, "host", f"{name}.cpp")
    os.makedirs(ts.OUT, exist_ok=True)
    cmd = ["g++", "-std=gnu++14", "-O2", "-Wall", "-Wextra", "-Werror",
           f"-I{os.path.dirname(ts.HERE)}", "-o", exe, src]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        sys.exit(res.stderr)
    return exe


def truth_run(exe, case, fs, caps):
    """Runs one refs case; returns 48 kHz node traces like the refs, and
    truth's Newton stats."""
    import scipy.signal

    _, controls, amp, hz = case
    c = dict(ts.DEFAULT_CONTROLS, **controls)
    args = [exe] + [repr(float(c[k])) for k in
                    ("vol_normal", "vol_bright", "tone")]
    args += [str(int(c["jumper"])), repr(float(amp)), repr(float(hz)),
             repr(fs), caps, repr(ts.REF_SETTLE), repr(ts.note_length(hz)),
             repr(ts.REF_RELEASE), repr(ts.REF_PRE)] + ts.REF_NODES
    res = subprocess.run(args, capture_output=True)
    if res.returncode != 0:
        sys.exit(res.stderr.decode())
    v = np.frombuffer(res.stdout, dtype=np.float32).reshape(
        -1, len(ts.REF_NODES)).astype(float)
    k = int(round(fs / ts.FS))
    out = {n: scipy.signal.resample_poly(v[:, j], 1, k, padtype="line")
           for j, n in enumerate(ts.REF_NODES)}
    return out, res.stderr.decode().strip()


def compare_case(ref, got, hz):
    """Measures from both traces through the same 10 kHz lowpass."""
    import scipy.signal

    sos = scipy.signal.butter(8, COMPARE_LP, fs=ts.FS, output="sos")
    n = min(len(ref["t"]), len(got["gtr"]))
    ref = {x: np.asarray(ref[x][:n], dtype=float) for x in ts.REF_NODES}
    got = {x: np.asarray(got[x][:n], dtype=float) for x in ts.REF_NODES}
    t = np.arange(n) / ts.FS - ts.REF_PRE
    idle, steady = t < 0, ts.steady_slice(hz)
    end = t > t[-1] - 0.01

    def lp(x):
        return scipy.signal.sosfiltfilt(sos, x)

    m = {}
    bias = [abs(np.mean(got[x][idle]) - np.mean(ref[x][idle])) /
            (BIAS_REL * abs(np.mean(ref[x][idle])) + BIAS_ABS)
            for x in ts.REF_NODES if x != "gtr"]
    m["bias"] = max(bias)  # in units of the limit
    a, b = lp(ref["spk_a"])[steady], lp(got["spk_a"])[steady]
    m["level"] = 20 * np.log10(np.std(b) / np.std(a))
    ha = np.array(ts.harmonics_db(a, hz, HARMONICS))
    hb = np.array(ts.harmonics_db(b, hz, HARMONICS))
    big = ha > HARM_FLOOR
    m["harm"] = np.max(np.abs(hb - ha)[big]) if big.any() else 0.0
    m["harm_at"] = (list(HARMONICS)[int(np.argmax(np.where(big, np.abs(
        hb - ha), -1)))] if big.any() else 0)
    m["wave"] = 20 * np.log10(np.std(b - a) / np.std(a))

    def sag(x, where):
        return np.mean(x[idle]) - np.mean(x[where])

    def rel(gv, rv, r_lim, a_lim):
        return abs(gv - rv) / (r_lim * abs(rv) + a_lim)

    m["sag"] = max(rel(sag(got[x], w), sag(ref[x], w), SAG_REL, SAG_ABS)
                   for x in ("bp1", "bp3") for w in (steady, end))
    m["shift"] = max(rel(g, r, SHIFT_REL, SHIFT_ABS) for g, r in zip(
        ts.bias_shifts(got, idle, steady), ts.bias_shifts(ref, idle, steady)))
    m["hum"] = (np.std(lp(ref["spk_a"])[idle]) * 1e3,
                np.std(lp(got["spk_a"])[idle]) * 1e3)
    m["pass"] = (m["bias"] <= 1 and abs(m["level"]) <= LEVEL_DB and
                 m["harm"] <= HARM_DB and m["sag"] <= 1 and m["shift"] <= 1)
    return m


def newton_summary(stats):
    """'mean/worst iterations, samples continued, failures' from truth."""
    w = stats.split()

    def after(key):
        return w[w.index(key) + 1]

    return (f"{after('mean')}/{after('worst')} {after('continued'):>4s} "
            f"{after('failures')}")


def cmd_compare(args):
    """truth against every refs case (or those named)."""
    from concurrent.futures import ThreadPoolExecutor

    fs, caps, names = 192000.0, "all", []
    for arg in args:
        if arg.startswith("fs="):
            fs = float(arg[3:])
        elif arg.startswith("caps=") and arg[5:] in TUBE_CAPS:
            caps = arg[5:]
        else:
            names.append(arg)
    ref_dir = os.path.join(ts.OUT, "refs")
    cases = [c for c in ts.REF_CASES if not names or c[0] in names]
    exe = build_host("truth")

    def one(case):
        return case, truth_run(exe, case, fs, caps)

    with ThreadPoolExecutor(max_workers=os.cpu_count()) as pool:
        runs = list(pool.map(one, cases))
    print(f"truth at {fs:.0f} Hz, tube caps {caps}, against refs; both "
          f"through a {COMPARE_LP / 1e3:.0f} kHz lowpass")
    print(f"bias, sag, shift: worst error over its limit (bias "
          f"{BIAS_REL:.1%} + {BIAS_ABS} V, sag {SAG_REL:.0%} + {SAG_ABS} V, "
          f"blocking shift {SHIFT_REL:.0%} + {SHIFT_ABS} V); level and "
          f"harmonics in dB (limits {LEVEL_DB}, {HARM_DB} on H2-H9 above "
          f"{HARM_FLOOR:.0f} dB); wave: error rms vs signal; hum: idle mV "
          f"ref/truth")
    print(f"{'case':21s}{'bias':>6s}{'level':>7s}{'harm':>6s}{'at':>3s}"
          f"{'sag':>6s}{'shift':>6s}{'wave':>7s}{'hum':>12s}  newton: "
          f"iterations mean/worst, samples continued, failures")
    ok = True
    for (name, _, _, hz), (got, stats) in runs:
        ref = np.load(os.path.join(ref_dir, f"{name}.npz"))
        m = compare_case(ref, got, hz)
        ok &= m["pass"]
        print(f"{name:21s}{m['bias']:6.2f}{m['level']:+7.2f}{m['harm']:6.2f}"
              f"{m['harm_at']:3d}{m['sag']:6.2f}{m['shift']:6.2f}"
              f"{m['wave']:7.1f}{m['hum'][0]:6.1f}/{m['hum'][1]:<5.1f}"
              f"  {newton_summary(stats)}"
              f"{'' if m['pass'] else '  FAIL'}")
    print("PASS" if ok else "FAIL")


# --- Sample rate study: truth at each rate against truth at RATES_REF ---

RATES = (48000.0, 96000.0, 192000.0, 384000.0)
RATES_REF = 768000.0
RATES_NOTE = 1.6  # long note so the window sits after the sag has settled
RATES_WINDOW = 0.8  # last part of the note; 1.25 Hz bins
RATES_MASK = 6.0  # Hz either side of a harmonic, past the window's main lobe
RATES_BAND = (20.0, COMPARE_LP)  # below 20 Hz is the sag still moving
RATES_EXCESS_DB, RATES_MARGINAL_DB = -60.0, -50.0
RATES_HARM_DB, RATES_HARM_FLOOR = 0.5, -60.0
# Each stage's output: an alias first shows up at the stage that makes it
RATES_NODES = ["mix", "pi_g", "pi_p", "g6a", "pwr_p1", "spk_a"]

# Truth-only cases. Each fs mod hz stays 21+ Hz from zero at every rate, so
# aliases land between harmonics instead of on them.
RATE_CASES = [
    ("noon_a1_f328", ts.NOON, 1.0, 328),
    ("crank_a02_f107", ts.CRANKED, 0.2, 107),
    ("crank_a1_f107", ts.CRANKED, 1.0, 107),
    ("crank_a1_f328", ts.CRANKED, 1.0, 328),
    ("crank_a02_f1007", ts.CRANKED, 0.2, 1007),
    ("crank_a1_f1007", ts.CRANKED, 1.0, 1007),
    ("crank_a02_f2028", ts.CRANKED, 0.2, 2028),
    ("crank_a02_f3064", ts.CRANKED, 0.2, 3064),
]


def rates_run(exe, case, fs):
    """RATES_NODES at fs over the analysis window, and truth's stats."""
    _, controls, amp, hz = case
    c = dict(ts.DEFAULT_CONTROLS, **controls)
    note = round(RATES_NOTE * hz) / hz
    args = [exe] + [repr(float(c[k])) for k in
                    ("vol_normal", "vol_bright", "tone")]
    args += [str(int(c["jumper"])), repr(float(amp)), repr(float(hz)),
             repr(fs), "all", repr(ts.REF_SETTLE), repr(note), "0",
             repr(RATES_WINDOW - note)] + RATES_NODES
    res = subprocess.run(args, capture_output=True)
    if res.returncode != 0:
        sys.exit(res.stderr.decode())
    v = np.frombuffer(res.stdout, dtype=np.float32).reshape(
        -1, len(RATES_NODES)).astype(float)[:int(RATES_WINDOW * fs)]
    return ({n: v[:, j] for j, n in enumerate(RATES_NODES)},
            res.stderr.decode().strip())


def rates_spectrum(v, fs, hz):
    """Harmonic amplitudes at their exact frequencies, and the power left
    between harmonics in RATES_BAND, per 1.25 Hz bin; Blackman-Harris."""
    n = len(v)
    k = np.arange(n)
    w = (0.35875 - 0.48829 * np.cos(2 * np.pi * k / n) +
         0.14128 * np.cos(4 * np.pi * k / n) -
         0.01168 * np.cos(6 * np.pi * k / n))
    v = (v - np.mean(v)) * w
    t = k / fs
    orders = range(1, int(RATES_BAND[1] / hz) + 1)
    harm = np.array([abs(np.sum(v * np.exp(-2j * np.pi * h * hz * t)))
                     for h in orders]) * 2 / np.sum(w)
    f = np.fft.rfftfreq(n, 1 / fs)
    pw = np.abs(np.fft.rfft(v)) ** 2 * 2 / (n * np.sum(w ** 2))
    keep = (f >= RATES_BAND[0]) & (f <= RATES_BAND[1])
    near = np.abs(f - hz * np.round(f / hz)) <= RATES_MASK
    keep &= ~(near & (np.round(f / hz) >= 1))
    return harm, f[keep], pw[keep]


def rates_measure(got, ref):
    """Inharmonic excess over the reference and harmonic level errors, dB
    re the reference's signal power below RATES_BAND[1]."""
    hg, fg, pg = got
    hr, fr, pr = ref
    signal = np.sum(hr ** 2) / 2
    # Bin frequencies differ by rate (n = window * fs), so compare on the
    # reference's bins by summing power within each 1.25 Hz cell
    cells = np.round(fg / (1 / RATES_WINDOW)).astype(int)
    pg_cell = np.bincount(cells, pg, minlength=cells.max() + 1)
    ref_cells = np.round(fr / (1 / RATES_WINDOW)).astype(int)
    pr_cell = np.bincount(ref_cells, pr, minlength=pg_cell.size)
    m = min(pg_cell.size, pr_cell.size)
    excess = np.sum(np.maximum(pg_cell[:m] - pr_cell[:m], 0.0))

    def db(x):
        return 10 * np.log10(x)

    rel_g, rel_r = 20 * np.log10(hg / hr[0] + 1e-12), 20 * np.log10(
        hr / hr[0] + 1e-12)
    big = rel_r > RATES_HARM_FLOOR
    big[0] = False
    err = np.abs(rel_g - rel_r)
    return {
        "inharm": db(np.sum(pg) / signal + 1e-30),
        "excess": db(excess / signal + 1e-30),
        "level": 20 * np.log10(hg[0] / hr[0]),
        "harm": np.max(err[big]) if big.any() else 0.0,
        "harm_at": int(np.argmax(np.where(big, err, -1))) + 1,
    }


def cmd_rates(args):
    """truth at each of RATES against truth at RATES_REF."""
    from concurrent.futures import ThreadPoolExecutor

    cases = [c for c in RATE_CASES if not args or c[0] in args]
    exe = build_host("truth")
    jobs = [(c, fs) for c in cases for fs in (RATES_REF, *RATES)]

    def one(job):
        case, fs = job
        v, stats = rates_run(exe, case, fs)
        return job, {n: rates_spectrum(v[n], fs, case[3]) for n in v}, stats

    with ThreadPoolExecutor(max_workers=os.cpu_count()) as pool:
        runs = {(c[0], fs): (spec, stats) for (c, fs), spec, stats in
                pool.map(one, jobs)}
    print(f"truth at each rate against truth at {RATES_REF / 1e3:.0f} kHz; "
          f"speaker volts, {RATES_BAND[0]:.0f} Hz-{RATES_BAND[1] / 1e3:.0f} "
          f"kHz, last {RATES_WINDOW} s of a {RATES_NOTE} s note")
    print(f"inharm: power between harmonics; excess: its part above the "
          f"reference (aliases); both dB re signal. level: H1 dB. harm: worst "
          f"H2+ error dB on harmonics above {RATES_HARM_FLOOR:.0f} dB. "
          f"Limits: excess {RATES_EXCESS_DB:.0f} (marginal "
          f"{RATES_MARGINAL_DB:.0f}), harm {RATES_HARM_DB}")
    print("excess per node; inharm, level and harm at spk_a")
    print(f"{'case':17s}{'kHz':>5s}" + "".join(f"{n:>7s}" for n in
                                         RATES_NODES) +
          f"{'inharm':>8s}{'level':>7s}{'harm':>6s}{'at':>4s}  newton: "
          f"mean/worst, continued, failures")
    for case in cases:
        ref = runs[(case[0], RATES_REF)][0]
        for fs in (RATES_REF, *RATES):
            spec, stats = runs[(case[0], fs)]
            ms = {n: rates_measure(spec[n], ref[n]) for n in RATES_NODES}
            m = ms["spk_a"]
            if fs == RATES_REF:
                verdict, ex = "ref", "".join(f"{'-':>7s}" for _ in ms)
            else:
                ok_h = m["harm"] <= RATES_HARM_DB
                verdict = ("" if m["excess"] <= RATES_EXCESS_DB and ok_h else
                           "MARGINAL" if m["excess"] <= RATES_MARGINAL_DB and
                           ok_h else "FAIL")
                ex = "".join(f"{ms[n]['excess']:7.1f}" for n in RATES_NODES)
            print(f"{case[0]:17s}{fs / 1e3:5.0f}{ex}{m['inharm']:8.1f}"
                  f"{m['level']:+7.2f}{m['harm']:6.2f}{m['harm_at']:4d}  "
                  f"{newton_summary(stats)}  {verdict}")


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    cmd, args = sys.argv[1], sys.argv[2:]
    cmds = {"stages": cmd_stages, "coupling": cmd_coupling, "ac": cmd_ac,
            "check": cmd_check, "compare": cmd_compare,
            "rates": cmd_rates}
    cmds.get(cmd, lambda _: sys.exit(__doc__))(args)


if __name__ == "__main__":
    main()
