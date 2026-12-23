// MisterTweedy for Hothouse DIY DSP Platform
// Copyright (C) 2026 Ricky Sheaves <code@clevelandmusicco.com>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

// The 5E3 netlist and the DK-method state-space builder, in double. Same
// circuit and matrices as sim/dk.py, which checks this file against itself
// ('dk.py check'). Matrix definitions are in sim/README.md.

#pragma once

#include <cmath>
#include <cstdint>
#include <utility>

namespace mister_tweedy {
namespace dk {

// --- Fender 5E3 schematic values (sim/tweedsim.py PARTS) ---

constexpr double kRInput = 1e6;
constexpr double kRStop = 68e3;
constexpr double kRV1Plate = 100e3;
constexpr double kRV1Cathode = 820.0;
constexpr double kCV1Cathode = 25e-6;
constexpr double kCV1Couple = 0.1e-6;
constexpr double kRVolume = 1e6;
constexpr double kCBright = 500e-12;
constexpr double kRTone = 1e6;
constexpr double kCTone = 0.005e-6;
constexpr double kRV2aPlate = 100e3;
constexpr double kRV2aCathode = 1500.0;
constexpr double kCV2aCathode = 25e-6;
constexpr double kCV2aCouple = 0.02e-6;
constexpr double kRPiGrid = 1e6;
constexpr double kRPiPlate = 56e3;
constexpr double kRPiBias = 1500.0;
constexpr double kRPiTail = 56e3;
constexpr double kCPiCouple = 0.1e-6;
constexpr double kRPwrGrid = 220e3;
constexpr double kRPwrStop = 1500.0;
constexpr double kRPwrCathode = 250.0;
constexpr double kCPwrCathode = 25e-6;
constexpr double kCFilter = 16e-6;
constexpr double kRDropScreen = 5000.0;
constexpr double kRDropPreamp = 22e3;
constexpr double kOtZPrimary = 8000.0;
constexpr double kOtZSecondary = 8.0;

// --- Not on the schematic (sim/tweedsim.py ASSUMED); pots are audio taper ---

constexpr double kPtVrms = 360.0;
constexpr double kPtR = 100.0;
constexpr double kOtLPrimary = 10.0;
constexpr double kOtK = 0.995;
constexpr double kOtRHalf = 200.0;
constexpr double kOtRSecondary = 0.3;
constexpr double kOtCPlate = 111.5e-12;
constexpr double kBp1Idle = 370.9;  // settled B+1, for the fixed-supply build

// --- Tube and speaker models (sim/models.lib) ---

// Koren's parameters; kg2 is 0 for triodes. cgp is the grid-plate cap.
struct TubeModel {
  double mu, ex, kg1, kg2, kp, kvb, rgi, ccg, cgp, ccp;
};
constexpr TubeModel k12ax7 = {100.0, 1.4,    1060.0,  0.0,     600.0,
                              300.0, 2000.0, 2.3e-12, 2.4e-12, 0.9e-12};
constexpr TubeModel k12ay7 = {41.78,  1.183,  1283.7,  0.0,     328.8,
                              2847.7, 2000.0, 2.3e-12, 2.4e-12, 0.9e-12};
// 5751: diyaudio.com refit of a Siemens datasheet; hits the datasheet's
// 250 V / -3 V point (1.0 mA, gm 1200, rp 58k)
constexpr TubeModel k5751 = {85.54, 1.06,   850.1,   0.0,     414.2,
                             4605.0, 2000.0, 2.3e-12, 2.4e-12, 0.9e-12};
constexpr TubeModel k6v6gt = {9.8,   1.35,   2082.0, 7097.0,   40.84,
                              45.74, 1000.0, 14e-12, 0.85e-12, 12e-12};

// Thiele-Small electrical side: Re, lossy voice coil as LR-2 (le1 then
// le2 || r2), then the motional RLC
struct SpeakerModel {
  double re, le1, le2, r2, res, fs, qes;
};
constexpr SpeakerModel kP12q8 = {5.6,  0.203e-3, 0.442e-3, 11.22,
                                 25.5, 90.5,     2.46};

// 5Y3GT, one plate: Child law, i = kc v^1.5
constexpr double kRect5y3Kc = 2.69e-4;
// GZ34 / 5AR4, one plate: RCA's 17 V tube drop at 225 mA
constexpr double kRectGz34Kc = 3.21e-3;

// The grid diode in series with RGI
constexpr double kDiodeIs = 1e-9;
constexpr double kDiodeRs = 1.0;
constexpr double kVt = 0.025852;  // thermal voltage at ngspice's 27 C

// --- Netlist ---

enum Node : uint8_t {
  kGnd,
  kGtr,
  kG1a,
  kG1b,
  kNhi,
  kV1aP,
  kV1bP,
  kV1K,
  kWn,
  kWb,
  kMix,
  kTTop,
  kTCut,
  kV2aP,
  kV2aK,
  kPiG,
  kPiP,
  kPiK,
  kPiJ,
  kPg1,
  kPg2,
  kG6a,
  kG6b,
  kPwrP1,
  kPwrP2,
  kPwrK,
  kOt1,
  kOt2,
  kSpk,
  kSpkA,
  kSpkN1,
  kSpkN2,
  kSpkN3,
  kPt1,
  kPt2,
  kPa1,
  kPa2,
  kBp1,
  kBp2,
  kBp3,
  kNodeCount
};

constexpr const char* kNodeNames[kNodeCount] = {
    "0",      "gtr",   "g1a",  "g1b",   "nhi",   "v1a_p", "v1b_p",   "v1_k",
    "wn",     "wb",    "mix",  "t_top", "t_cut", "v2a_p", "v2a_k",   "pi_g",
    "pi_p",   "pi_k",  "pi_j", "pg1",   "pg2",   "g6a",   "g6b",     "pwr_p1",
    "pwr_p2", "pwr_k", "ot1",  "ot2",   "spk",   "spk_a", "Xspk.n1", "Xspk.n2", "Xspk.n3",
    "pt1",    "pt2",   "pa1",  "pa2",   "bp1",   "bp2",   "bp3"};

// Stage membership, as the decoupled firmware cuts the amp. B+1's source
// (Vbp1 or the rectifier) has its own bit so the whole amp can keep it while
// dropping the filter chain.
enum StageBit : uint8_t {
  kStageV1 = 1,
  kStageV2a = 2,
  kStagePi = 4,
  kStagePower = 8,
  kStageSupply = 16,
  kStageBp1Source = 32,
  kStageAll = 63
};

enum class Kind : uint8_t { kR, kC, kL, kK, kV };

// For kK, a and b are the element indices of the two coupled inductors and
// value is the coupling coefficient.
struct Element {
  Kind kind;
  uint8_t a, b;
  double value;
  uint8_t stages;
  const char* name;
  const char* suffix;
};

// Ports: a triode has grid (g-k) and plate (p-k), a pentode adds the screen
// (s-k), and a rectifier plate is one port, anode p to cathode k.
enum class TubeType : uint8_t { kTriode, kPentode, kRectifier };

struct Tube {
  TubeType type;
  const TubeModel* model;  // null for a rectifier
  uint8_t p, g, k, s;
  bool gain;  // voltage gain grid to plate, so its Miller cap matters
  uint8_t stages;
  const char* name;
};

inline int PortCount(const Tube& t) {
  return t.type == TubeType::kTriode ? 2 : t.type == TubeType::kPentode ? 3 : 1;
}

enum class TubeCaps : uint8_t { kAll, kMiller, kPreamp, kNone };
enum class Load : uint8_t { kP12q, kR8 };
// B+1 held at its idle voltage, or the power transformer and 5Y3
enum class Supply : uint8_t { kFixed, kRectifier };

struct Controls {
  double vol_normal = 0.5, vol_bright = 0.5, tone = 0.5;
  bool jumper = true;
};

// Fraction of an audio-taper track from the ground (or treble-cut) end
inline double Taper(double rotation) {
  return (std::exp(std::log(81.0) * rotation) - 1.0) / 80.0;
}

constexpr int kMaxElements = 96;
constexpr int kMaxTubes = 8;

struct Circuit {
  Element e[kMaxElements];
  int n_elements = 0;
  Tube t[kMaxTubes];
  int n_tubes = 0;

  int Add(Kind kind, uint8_t a, uint8_t b, double value, uint8_t stages,
          const char* name, const char* suffix = "") {
    if (n_elements == kMaxElements) return -1;
    e[n_elements] = {kind, a, b, value, stages, name, suffix};
    return n_elements++;
  }
  // Pot halves, never quite zero so the circuit stays solvable
  void AddPot(uint8_t wiper, uint8_t lo, uint8_t hi, double fraction,
              uint8_t stages, const char* lo_name, const char* hi_name) {
    Add(Kind::kR, wiper, lo, std::fmax(kRVolume * fraction, 1.0), stages,
        lo_name);
    Add(Kind::kR, wiper, hi, std::fmax(kRVolume * (1.0 - fraction), 1.0),
        stages, hi_name);
  }
  void AddTube(const TubeModel& m, uint8_t p, uint8_t g, uint8_t k, uint8_t s,
               bool gain, uint8_t stages, const char* name, TubeCaps caps) {
    if (n_tubes == kMaxTubes) return;
    const TubeType type = s == kGnd ? TubeType::kTriode : TubeType::kPentode;
    t[n_tubes++] = {type, &m, p, g, k, s, gain, stages, name};
    if (caps == TubeCaps::kAll || caps == TubeCaps::kMiller ||
        (caps == TubeCaps::kPreamp && gain)) {
      Add(Kind::kC, g, p, m.cgp, stages, name, ".cgp");
    }
    if (caps == TubeCaps::kAll) {
      Add(Kind::kC, g, k, m.ccg, stages, name, ".cgk");
      Add(Kind::kC, p, k, m.ccp, stages, name, ".cpk");
    }
  }
  void AddRectifier(uint8_t anode, uint8_t cathode, uint8_t stages,
                    const char* name) {
    if (n_tubes == kMaxTubes) return;
    t[n_tubes++] = {TubeType::kRectifier,
                    nullptr,
                    anode,
                    kGnd,
                    cathode,
                    kGnd,
                    false,
                    stages,
                    name};
  }
};

// The 5E3 with the guitar as source Vgtr, in the order sim/tweedsim.py
// writes it, so states and inputs line up with dk.py. The rectifier's
// transformer halves are sources Vpt1 and Vpt2, +-kPtVrms sqrt(2) sin(wt).
inline void BuildTweed(const Controls& c, TubeCaps caps, Load load,
                       Supply supply, Circuit* ckt) {
  constexpr uint8_t kV1 = kStageV1, kV2a = kStageV2a, kPi = kStagePi,
                    kPow = kStagePower, kSup = kStageSupply;
  Circuit& n = *ckt;
  n.n_elements = n.n_tubes = 0;
  n.Add(Kind::kV, kGtr, kGnd, 0.0, kV1, "Vgtr");

  // Input jacks, guitar in Bright Hi. The jumper is a cable from Bright Lo
  // to Normal Hi; an empty Hi jack shorts its tip to ground.
  n.Add(Kind::kR, kGtr, kGnd, kRInput, kV1, "Rin_b");
  n.Add(Kind::kR, kGtr, kG1b, kRStop, kV1, "Rst_bh");
  if (c.jumper) {
    n.Add(Kind::kR, kNhi, kG1b, kRStop, kV1, "Rst_bl");
    n.Add(Kind::kR, kNhi, kGnd, kRInput, kV1, "Rin_n");
  } else {
    n.Add(Kind::kR, kGtr, kG1b, kRStop, kV1, "Rst_bl");
    n.Add(Kind::kV, kNhi, kGnd, 0.0, kV1, "Vnhi");
  }
  n.Add(Kind::kR, kNhi, kG1a, kRStop, kV1, "Rst_nh");
  n.Add(Kind::kR, kNhi, kG1a, kRStop, kV1, "Rst_nl");

  // V1: 12AY7 pair, shared cathode
  n.AddTube(k12ay7, kV1aP, kG1a, kV1K, kGnd, true, kV1, "X1a", caps);
  n.AddTube(k12ay7, kV1bP, kG1b, kV1K, kGnd, true, kV1, "X1b", caps);
  n.Add(Kind::kR, kBp3, kV1aP, kRV1Plate, kV1, "Rp1a");
  n.Add(Kind::kR, kBp3, kV1bP, kRV1Plate, kV1, "Rp1b");
  n.Add(Kind::kR, kV1K, kGnd, kRV1Cathode, kV1, "Rk1");
  n.Add(Kind::kC, kV1K, kGnd, kCV1Cathode, kV1, "Ck1");
  n.Add(Kind::kC, kV1aP, kWn, kCV1Couple, kV1, "Cc1a");
  n.Add(Kind::kC, kV1bP, kWb, kCV1Couple, kV1, "Cc1b");

  // Volumes take the signal on the wiper, one end to V2a's grid; then tone
  n.AddPot(kWn, kGnd, kMix, Taper(c.vol_normal), kV1, "Rvn_g", "Rvn_m");
  n.AddPot(kWb, kGnd, kMix, Taper(c.vol_bright), kV1, "Rvb_g", "Rvb_m");
  n.Add(Kind::kC, kWb, kTTop, kCBright, kV1, "Cbr");
  const double cut = Taper(c.tone);
  n.Add(Kind::kR, kTTop, kMix, std::fmax(kRTone * (1.0 - cut), 1.0), kV1,
        "Rt_top");
  n.Add(Kind::kR, kMix, kTCut, std::fmax(kRTone * cut, 1.0), kV1, "Rt_cut");
  n.Add(Kind::kC, kTCut, kGnd, kCTone, kV1, "Ct");

  // V2a gain stage
  n.AddTube(k12ax7, kV2aP, kMix, kV2aK, kGnd, true, kV2a, "X2a", caps);
  n.Add(Kind::kR, kBp3, kV2aP, kRV2aPlate, kV2a, "Rp2a");
  n.Add(Kind::kR, kV2aK, kGnd, kRV2aCathode, kV2a, "Rk2a");
  n.Add(Kind::kC, kV2aK, kGnd, kCV2aCathode, kV2a, "Ck2a");
  n.Add(Kind::kC, kV2aP, kPiG, kCV2aCouple, kV2a, "Cc2a");

  // Cathodyne. Its grid leak returns to pi_j, so V2a holds a copy driven by
  // pi_j a sample late to keep pi_g from floating there.
  n.AddTube(k12ax7, kPiP, kPiG, kPiK, kGnd, false, kPi, "X2b", caps);
  n.Add(Kind::kR, kBp3, kPiP, kRPiPlate, kPi, "Rpi_p");
  n.Add(Kind::kR, kPiK, kPiJ, kRPiBias, kPi, "Rpi_b");
  n.Add(Kind::kR, kPiJ, kGnd, kRPiTail, kPi, "Rpi_t");
  n.Add(Kind::kR, kPiG, kPiJ, kRPiGrid, kPi | kV2a, "Rpi_g");
  n.Add(Kind::kC, kPiP, kPg1, kCPiCouple, kPi, "Ccp1");
  n.Add(Kind::kC, kPiK, kPg2, kCPiCouple, kPi, "Ccp2");

  // 6V6 pair, shared cathode, no feedback
  n.Add(Kind::kR, kPg1, kGnd, kRPwrGrid, kPi, "Rgl1");
  n.Add(Kind::kR, kPg2, kGnd, kRPwrGrid, kPi, "Rgl2");
  n.Add(Kind::kR, kPg1, kG6a, kRPwrStop, kPow, "Rgs1");
  n.Add(Kind::kR, kPg2, kG6b, kRPwrStop, kPow, "Rgs2");
  n.AddTube(k6v6gt, kPwrP1, kG6a, kPwrK, kBp2, false, kPow, "X3", caps);
  n.AddTube(k6v6gt, kPwrP2, kG6b, kPwrK, kBp2, false, kPow, "X4", caps);
  n.Add(Kind::kR, kPwrK, kGnd, kRPwrCathode, kPow, "Rk6");
  n.Add(Kind::kC, kPwrK, kGnd, kCPwrCathode, kPow, "Ck6");

  // Output transformer: inductance goes with turns squared
  const double turns = std::sqrt(kOtZPrimary / kOtZSecondary);
  n.Add(Kind::kR, kPwrP1, kOt1, kOtRHalf, kPow, "Rot1");
  const int lot1 = n.Add(Kind::kL, kOt1, kBp1, kOtLPrimary / 4.0, kPow, "Lot1");
  n.Add(Kind::kR, kPwrP2, kOt2, kOtRHalf, kPow, "Rot2");
  const int lot2 = n.Add(Kind::kL, kBp1, kOt2, kOtLPrimary / 4.0, kPow, "Lot2");
  const int lots =
      n.Add(Kind::kL, kSpk, kGnd, kOtLPrimary / (turns * turns), kPow, "Lots");
  n.Add(Kind::kK, lot1, lot2, kOtK, kPow, "Kot12");
  n.Add(Kind::kK, lot1, lots, kOtK, kPow, "Kot1s");
  n.Add(Kind::kK, lot2, lots, kOtK, kPow, "Kot2s");
  n.Add(Kind::kR, kSpk, kSpkA, kOtRSecondary, kPow, "Rots");
  n.Add(Kind::kC, kPwrP1, kGnd, kOtCPlate, kPow, "Cot1");
  n.Add(Kind::kC, kPwrP2, kGnd, kOtCPlate, kPow, "Cot2");
  if (load == Load::kP12q) {
    const SpeakerModel& s = kP12q8;
    const double w = 2.0 * M_PI * s.fs;
    n.Add(Kind::kR, kSpkA, kSpkN1, s.re, kPow, "Xspk", ".re");
    n.Add(Kind::kL, kSpkN1, kSpkN3, s.le1, kPow, "Xspk", ".le1");
    n.Add(Kind::kL, kSpkN3, kSpkN2, s.le2, kPow, "Xspk", ".le2");
    n.Add(Kind::kR, kSpkN3, kSpkN2, s.r2, kPow, "Xspk", ".r2");
    n.Add(Kind::kR, kSpkN2, kGnd, s.res, kPow, "Xspk", ".res");
    n.Add(Kind::kC, kSpkN2, kGnd, s.qes / (w * s.re), kPow, "Xspk", ".cmes");
    n.Add(Kind::kL, kSpkN2, kGnd, s.re / (w * s.qes), kPow, "Xspk", ".lces");
  } else {
    n.Add(Kind::kR, kSpkA, kGnd, 8.0, kPow, "Rspk");
  }

  // Supply: centre-tapped PT and 5Y3, or B+1 held
  constexpr uint8_t kSrc = kStageBp1Source;
  if (supply == Supply::kFixed) {
    n.Add(Kind::kV, kBp1, kGnd, 0.0, kSrc, "Vbp1");
  } else {
    n.Add(Kind::kV, kPt1, kGnd, 0.0, kSrc, "Vpt1");
    n.Add(Kind::kV, kPt2, kGnd, 0.0, kSrc, "Vpt2");
    n.Add(Kind::kR, kPt1, kPa1, kPtR, kSrc, "Rpt1");
    n.Add(Kind::kR, kPt2, kPa2, kPtR, kSrc, "Rpt2");
    n.AddRectifier(kPa1, kBp1, kSrc, "Xr1");
    n.AddRectifier(kPa2, kBp1, kSrc, "Xr2");
    n.Add(Kind::kC, kBp1, kGnd, kCFilter, kSrc, "Cf1");
  }
  n.Add(Kind::kR, kBp1, kBp2, kRDropScreen, kSup, "Rd1");
  n.Add(Kind::kC, kBp2, kGnd, kCFilter, kSup, "Cf2");
  n.Add(Kind::kR, kBp2, kBp3, kRDropPreamp, kSup, "Rd2");
  n.Add(Kind::kC, kBp3, kGnd, kCFilter, kSup, "Cf3");
}

// --- Port currents (sim/models.lib equations, exact) ---

namespace internal {

// ln(1 + e^x) and its slope, the logistic function
inline void Softplus(double x, double* f, double* df) {
  const double e = std::exp(-std::fabs(x));
  *f = std::fmax(x, 0.0) + std::log1p(e);
  *df = x >= 0.0 ? 1.0 / (1.0 + e) : e / (1.0 + e);
}

// Koren's plate current from e1: 2 e1^ex / kg1, and its slope
inline void PlateLaw(const TubeModel& m, double e1, double* i, double* di) {
  if (e1 <= 0.0) {
    *i = *di = 0.0;
    return;
  }
  const double p = std::pow(e1, m.ex - 1.0);
  *i = 2.0 * p * e1 / m.kg1;
  *di = 2.0 * m.ex * p / m.kg1;
}

}  // namespace internal

// RGI plus the diode, solved for the current. Newton on s = ln(1 + i/Is),
// which is convex and increasing, started to the right of the root.
inline double GridCurrent(double rgi, double v, double* di) {
  if (v <= 0.0) {
    if (v < -40.0 * kVt) {
      *di = 0.0;
      return kDiodeIs * std::expm1(-40.0);
    }
    *di = kDiodeIs * std::exp(v / kVt) / kVt;
    return kDiodeIs * std::expm1(v / kVt);
  }
  const double r = rgi + kDiodeRs;
  double s = std::fmin(v / kVt, std::log1p(v / (kDiodeIs * r)));
  for (int it = 0; it < 100; ++it) {
    const double es = std::exp(s);
    const double step =
        (kDiodeIs * (es - 1.0) * r + kVt * s - v) / (kDiodeIs * es * r + kVt);
    s -= step;
    if (std::fabs(step) < 1e-14 * (1.0 + std::fabs(s))) break;
  }
  const double i = kDiodeIs * std::expm1(s);
  *di = 1.0 / (r + kVt / (kDiodeIs + i));
  return i;
}

// Port currents i and Jacobian jac (row-major, d i_r / d v_c) at port
// voltages v, ports in the order TubeType gives.
inline void TubeCurrents(const Tube& t, const double* v, double* i,
                         double* jac) {
  if (t.type == TubeType::kRectifier) {
    const double vp = std::fmax(v[0], 0.0), root = std::sqrt(vp);
    i[0] = kRect5y3Kc * vp * root;
    jac[0] = 1.5 * kRect5y3Kc * root;
    return;
  }
  const TubeModel& m = *t.model;
  const double vgk = v[0], vpk = v[1];
  double dig;
  i[0] = GridCurrent(m.rgi, vgk, &dig);
  if (t.type == TubeType::kTriode) {
    const double root = std::sqrt(m.kvb + vpk * vpk);
    double arg = m.kp * (1.0 / m.mu + vgk / root);
    const bool clamped = arg > 80.0;
    if (clamped) arg = 80.0;
    double sp, sig;
    internal::Softplus(arg, &sp, &sig);
    if (clamped) sig = 0.0;
    const double e1 = vpk / m.kp * sp;
    const double de1_dg = vpk * sig / root;
    const double de1_dp =
        sp / m.kp - vpk * sig * vgk * vpk / (root * root * root);
    double ip, dip;
    internal::PlateLaw(m, e1, &ip, &dip);
    i[1] = ip;
    jac[0] = dig;
    jac[1] = 0.0;
    jac[2] = dip * de1_dg;
    jac[3] = dip * de1_dp;
    return;
  }
  const double vsk = v[2];
  const double vs1 = std::fmax(vsk, 1.0);
  double arg = m.kp * (1.0 / m.mu + vgk / vs1);
  const bool clamped = arg > 80.0;
  if (clamped) arg = 80.0;
  double sp, sig;
  internal::Softplus(arg, &sp, &sig);
  if (clamped) sig = 0.0;
  const double e1 = vsk / m.kp * sp;
  const double de1_dg = vsk * sig / vs1;
  const double de1_ds =
      sp / m.kp - (vsk > 1.0 ? vsk * sig * vgk / (vsk * vsk) : 0.0);
  double law, dlaw;
  internal::PlateLaw(m, e1, &law, &dlaw);
  const double x = std::fmax(vpk, 0.0) / m.kvb;
  const double at = std::atan(x);
  const double dat = vpk > 0.0 ? 1.0 / (m.kvb * (1.0 + x * x)) : 0.0;
  i[1] = law * at;
  const double base = vsk / m.mu + vgk;
  double is = 0.0, dis = 0.0;
  if (base > 0.0) {
    const double p = std::pow(base, m.ex - 1.0);
    is = p * base / m.kg2;
    dis = m.ex * p / m.kg2;
  }
  i[2] = is;
  jac[0] = dig;
  jac[1] = jac[2] = 0.0;
  jac[3] = dlaw * de1_dg * at;
  jac[4] = law * dat;
  jac[5] = dlaw * de1_ds * at;
  jac[6] = dis;
  jac[7] = 0.0;
  jac[8] = dis / m.mu;
}

// --- Stages ---

// An output is a node voltage, or the current a drive source delivers into
// the circuit (current = true, node = the driven node).
struct Output {
  bool current;
  uint8_t node;
};

// Elements are kept when stages & mask. Driven nodes become ideal voltage
// sources; injections are currents into nodes. Inputs are the circuit's own
// sources, then the drives, then the injections.
struct StageDef {
  const char* name;
  uint8_t mask;
  uint8_t drive[4];
  int n_drive;
  uint8_t inject[2];
  int n_inject;
  const Output* out;
  int n_out;
};

constexpr Output kV1Out[] = {{false, kMix}, {true, kBp3}};
constexpr Output kV2aOut[] = {{false, kPiG}, {true, kMix}, {true, kBp3}};
constexpr Output kPiOut[] = {
    {false, kPg1}, {false, kPg2}, {true, kPiG}, {true, kBp3}};
constexpr Output kPowerOut[] = {
    {false, kSpkA}, {true, kPg1}, {true, kPg2}, {true, kBp1}, {true, kBp2}};
constexpr Output kSupplyOut[] = {{false, kBp2}, {false, kBp3}};
constexpr Output kSpeakerOut[] = {{false, kSpkA}};

constexpr StageDef kStages[] = {
    {"v1", kStageV1, {kBp3}, 1, {kMix}, 1, kV1Out, 2},
    {"v2a", kStageV2a, {kMix, kBp3, kPiJ}, 3, {kPiG}, 1, kV2aOut, 3},
    {"pi", kStagePi, {kPiG, kBp3}, 2, {kPg1, kPg2}, 2, kPiOut, 4},
    {"power", kStagePower, {kPg1, kPg2, kBp1, kBp2}, 4, {}, 0, kPowerOut, 5},
    {"supply",
     kStageSupply | kStageBp1Source,
     {},
     0,
     {kBp2, kBp3},
     2,
     kSupplyOut,
     2},
};
constexpr int kStageCount = sizeof(kStages) / sizeof(kStages[0]);

// The whole amp, and the whole amp with B+2 and B+3 held ideal
constexpr StageDef kWholeAmp = {"whole", kStageAll, {},          0,
                                {},      0,         kSpeakerOut, 1};
constexpr StageDef kWholeAmpHeld = {"whole_held", kStageAll & ~kStageSupply,
                                    {kBp2, kBp3}, 2,
                                    {},           0,
                                    kSpeakerOut,  1};

// --- DK system ---

// v = Dx x + Du u + K i;  x' = A x + B u + C i;  y = Ex x + Eu u + Ei i.
// v, i: tube port voltages and currents, per tube as TubeType lists them.
// x: caps then inductors, in circuit order.
template <int kS, int kU, int kP, int kO>
struct DkSystem {
  int states, inputs, ports, outputs, unknowns;
  double a[kS][kS], b[kS][kU], c[kS][kP];
  double dx[kP][kS], du[kP][kU], k[kP][kP];
  double ex[kO][kS], eu[kO][kU], ei[kO][kP];
  int state_elem[kS];  // circuit element of each state
  int port_tube[kP];   // tube of each port
  char port_kind[kP];  // 'g', 'p', 's', or 'd' for a rectifier
};

// Scratch for BuildDk; the MNA matrix and its solves. kN bounds nodes plus
// voltage sources.
template <int kN, int kS, int kU, int kP>
struct DkWorkspace {
  double m[kN][kN];
  double x[kN][kS + kU + kP];
};

namespace internal {

// Solves m x = rhs in place (rhs becomes x), partial pivoting. m is
// destroyed. Returns false if m is singular.
template <int kN, int kCols>
bool Solve(double (&m)[kN][kN], double (&rhs)[kN][kCols], int n, int cols) {
  for (int col = 0; col < n; ++col) {
    int piv = col;
    for (int r = col + 1; r < n; ++r) {
      if (std::fabs(m[r][col]) > std::fabs(m[piv][col])) piv = r;
    }
    if (m[piv][col] == 0.0) return false;
    if (piv != col) {
      for (int j = 0; j < n; ++j) std::swap(m[col][j], m[piv][j]);
      for (int j = 0; j < cols; ++j) std::swap(rhs[col][j], rhs[piv][j]);
    }
    const double inv = 1.0 / m[col][col];
    for (int r = col + 1; r < n; ++r) {
      const double f = m[r][col] * inv;
      if (f == 0.0) continue;
      for (int j = col; j < n; ++j) m[r][j] -= f * m[col][j];
      for (int j = 0; j < cols; ++j) rhs[r][j] -= f * rhs[col][j];
    }
  }
  for (int r = n - 1; r >= 0; --r) {
    for (int j = 0; j < cols; ++j) {
      double s = rhs[r][j];
      for (int q = r + 1; q < n; ++q) s -= m[r][q] * rhs[q][j];
      rhs[r][j] = s / m[r][r];
    }
  }
  return true;
}

}  // namespace internal

// Builds the stage's DK system at sample rate fs with trapezoidal companions.
// Returns false if a size bound is too small or the MNA matrix is singular.
template <int kN, int kS, int kU, int kP, int kO>
bool BuildDk(const Circuit& ckt, const StageDef& st, double fs,
             DkSystem<kS, kU, kP, kO>* sys, DkWorkspace<kN, kS, kU, kP>* ws) {
  constexpr int kMaxL = 8;
  auto in_stage = [&](const Element& e) { return (e.stages & st.mask) != 0; };

  // Node numbering: every node the stage touches, ground excluded
  int idx[kNodeCount];
  bool used[kNodeCount] = {};
  for (int j = 0; j < ckt.n_elements; ++j) {
    const Element& e = ckt.e[j];
    if (in_stage(e) && e.kind != Kind::kK) used[e.a] = used[e.b] = true;
  }
  int tubes[kMaxTubes], n_tubes = 0;
  for (int j = 0; j < ckt.n_tubes; ++j) {
    const Tube& t = ckt.t[j];
    if (!(t.stages & st.mask)) continue;
    tubes[n_tubes++] = j;
    used[t.p] = used[t.g] = used[t.k] = true;
    if (t.s != kGnd) used[t.s] = true;
  }
  for (int j = 0; j < st.n_drive; ++j) used[st.drive[j]] = true;
  int nn = 0;
  for (int j = 1; j < kNodeCount; ++j) idx[j] = used[j] ? nn++ : -1;
  idx[kGnd] = -1;

  // Voltage sources: the circuit's own, then the drives
  int vsrc_elem[kU], nv = 0;
  for (int j = 0; j < ckt.n_elements; ++j) {
    if (in_stage(ckt.e[j]) && ckt.e[j].kind == Kind::kV) {
      if (nv == kU) return false;
      vsrc_elem[nv++] = j;
    }
  }
  const int n_own_v = nv;
  nv += st.n_drive;
  const int n = nn + nv;
  const int nu = nv + st.n_inject;

  // States: caps, then inductors
  int caps = 0, inds = 0, lidx[kMaxElements];
  int ns = 0;
  for (int pass = 0; pass < 2; ++pass) {
    const Kind want = pass == 0 ? Kind::kC : Kind::kL;
    for (int j = 0; j < ckt.n_elements; ++j) {
      if (!in_stage(ckt.e[j]) || ckt.e[j].kind != want) continue;
      if (ns == kS) return false;
      if (pass == 1) lidx[j] = inds++;
      sys->state_elem[ns++] = j;
    }
    if (pass == 0) caps = ns;
  }
  if (inds > kMaxL) return false;

  // Ports
  int np = 0;
  uint8_t ppos[kP], pneg[kP];
  for (int q = 0; q < n_tubes; ++q) {
    const Tube& t = ckt.t[tubes[q]];
    const int count = PortCount(t);
    if (np + count > kP) return false;
    const bool rect = t.type == TubeType::kRectifier;
    const uint8_t pos[3] = {rect ? t.p : t.g, t.p, t.s};
    const char kinds[3] = {rect ? 'd' : 'g', 'p', 's'};
    for (int r = 0; r < count; ++r) {
      ppos[np] = pos[r];
      pneg[np] = t.k;
      sys->port_tube[np] = tubes[q];
      sys->port_kind[np] = kinds[r];
      ++np;
    }
  }
  if (n > kN || nu > kU || st.n_out > kO) return false;

  // Gamma: 2 C fs per cap, (T/2) L^-1 over the coupled inductors
  double gl[kMaxL][kMaxL] = {}, linv[kMaxL][kMaxL] = {};
  for (int q = 0; q < inds; ++q) {
    gl[q][q] = ckt.e[sys->state_elem[caps + q]].value;
    linv[q][q] = 1.0;
  }
  for (int j = 0; j < ckt.n_elements; ++j) {
    const Element& e = ckt.e[j];
    if (!in_stage(e) || e.kind != Kind::kK) continue;
    const int p = lidx[e.a], q = lidx[e.b];
    gl[p][q] = gl[q][p] = e.value * std::sqrt(gl[p][p] * gl[q][q]);
  }
  if (inds && !internal::Solve(gl, linv, inds, inds)) return false;
  auto gamma = [&](int r, int c) {
    if (r < caps || c < caps) {
      return r == c ? 2.0 * fs * ckt.e[sys->state_elem[r]].value : 0.0;
    }
    return linv[r - caps][c - caps] / (2.0 * fs);
  };

  // MNA matrix
  auto& m = ws->m;
  for (int r = 0; r < n; ++r) {
    for (int c = 0; c < n; ++c) m[r][c] = 0.0;
  }
  auto stamp = [&](uint8_t a, uint8_t b, uint8_t c, uint8_t d, double g) {
    const int ia = idx[a], ib = idx[b], ic = idx[c], id = idx[d];
    if (ia >= 0 && ic >= 0) m[ia][ic] += g;
    if (ia >= 0 && id >= 0) m[ia][id] -= g;
    if (ib >= 0 && ic >= 0) m[ib][ic] -= g;
    if (ib >= 0 && id >= 0) m[ib][id] += g;
  };
  for (int j = 0; j < ckt.n_elements; ++j) {
    const Element& e = ckt.e[j];
    if (in_stage(e) && e.kind == Kind::kR)
      stamp(e.a, e.b, e.a, e.b, 1.0 / e.value);
  }
  for (int r = 0; r < ns; ++r) {
    const Element& er = ckt.e[sys->state_elem[r]];
    for (int c = 0; c < ns; ++c) {
      const double g = gamma(r, c);
      if (g == 0.0) continue;
      const Element& ec = ckt.e[sys->state_elem[c]];
      stamp(er.a, er.b, ec.a, ec.b, g);
    }
  }
  auto vnodes = [&](int v, uint8_t* a, uint8_t* b) {
    if (v < n_own_v) {
      *a = ckt.e[vsrc_elem[v]].a;
      *b = ckt.e[vsrc_elem[v]].b;
    } else {
      *a = st.drive[v - n_own_v];
      *b = kGnd;
    }
  };
  for (int v = 0; v < nv; ++v) {
    uint8_t a, b;
    vnodes(v, &a, &b);
    if (idx[a] >= 0) m[idx[a]][nn + v] += 1.0, m[nn + v][idx[a]] += 1.0;
    if (idx[b] >= 0) m[idx[b]][nn + v] -= 1.0, m[nn + v][idx[b]] -= 1.0;
  }

  // Right-hand sides [Rx Ru Ri]: history currents (+x into a cap's first
  // node, -x for an inductor), sources, then minus the port currents
  auto& x = ws->x;
  const int cols = ns + nu + np;
  for (int r = 0; r < n; ++r) {
    for (int c = 0; c < cols; ++c) x[r][c] = 0.0;
  }
  for (int s = 0; s < ns; ++s) {
    const Element& e = ckt.e[sys->state_elem[s]];
    const double sign = s < caps ? 1.0 : -1.0;
    if (idx[e.a] >= 0) x[idx[e.a]][s] += sign;
    if (idx[e.b] >= 0) x[idx[e.b]][s] -= sign;
  }
  for (int v = 0; v < nv; ++v) x[nn + v][ns + v] = 1.0;
  for (int j = 0; j < st.n_inject; ++j) x[idx[st.inject[j]]][ns + nv + j] = 1.0;
  for (int q = 0; q < np; ++q) {
    if (idx[ppos[q]] >= 0) x[idx[ppos[q]]][ns + nu + q] -= 1.0;
    if (idx[pneg[q]] >= 0) x[idx[pneg[q]]][ns + nu + q] += 1.0;
  }
  if (!internal::Solve(m, x, n, cols)) return false;

  // Projections of M^-1 [Rx Ru Ri] onto ports, branches and outputs
  auto across = [&](uint8_t a, uint8_t b, int c) {
    return (idx[a] >= 0 ? x[idx[a]][c] : 0.0) -
           (idx[b] >= 0 ? x[idx[b]][c] : 0.0);
  };
  auto output = [&](int o, int c) {
    const Output& out = st.out[o];
    if (!out.current) return across(out.node, kGnd, c);
    for (int v = n_own_v; v < nv; ++v) {
      if (st.drive[v - n_own_v] == out.node) return -x[nn + v][c];
    }
    return 0.0;
  };
  for (int q = 0; q < np; ++q) {
    for (int c = 0; c < ns; ++c) sys->dx[q][c] = across(ppos[q], pneg[q], c);
    for (int c = 0; c < nu; ++c)
      sys->du[q][c] = across(ppos[q], pneg[q], ns + c);
    for (int c = 0; c < np; ++c)
      sys->k[q][c] = across(ppos[q], pneg[q], ns + nu + c);
  }
  for (int o = 0; o < st.n_out; ++o) {
    for (int c = 0; c < ns; ++c) sys->ex[o][c] = output(o, c);
    for (int c = 0; c < nu; ++c) sys->eu[o][c] = output(o, ns + c);
    for (int c = 0; c < np; ++c) sys->ei[o][c] = output(o, ns + nu + c);
  }
  // A = Z + 2 Gamma Nb^T M^-1 Rx, with Z = -1 per cap, +1 per inductor
  for (int r = 0; r < ns; ++r) {
    for (int c = 0; c < ns + nu + np; ++c) {
      double s = 0.0;
      for (int q = 0; q < ns; ++q) {
        const double g = gamma(r, q);
        if (g == 0.0) continue;
        const Element& e = ckt.e[sys->state_elem[q]];
        s += g * across(e.a, e.b, c);
      }
      s *= 2.0;
      if (c < ns) {
        sys->a[r][c] = s + (r == c ? (r < caps ? -1.0 : 1.0) : 0.0);
      } else if (c < ns + nu) {
        sys->b[r][c - ns] = s;
      } else {
        sys->c[r][c - ns - nu] = s;
      }
    }
  }
  sys->states = ns;
  sys->inputs = nu;
  sys->ports = np;
  sys->outputs = st.n_out;
  sys->unknowns = n;
  return true;
}

}  // namespace dk
}  // namespace mister_tweedy
