// TheWhy for Hothouse DIY DSP Platform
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

#pragma once

#include <atomic>
#include <cmath>
#include <cstddef>

#include "Filters/onepole.h"
#include "Utility/dsp.h"
#include "halfband.h"

// The four-transistor fuzz. Q4 is a fitted stage; from its collector to Q1's
// base is one nodal circuit with real part values. Part labels follow Kit
// Rae's traces. sim/ has the ngspice setup it is checked against.

namespace the_why {

constexpr float kSustainPot = 100e3f;
constexpr float kTonePot = 100e3f;

// Tone stack mids mod: Variant's C8/C9 are the stock scooped mids. Flat and
// boosted are fitted, with the variants' 33k R5, to the mod's caps on a 22k R5.
enum class Mids { kBoosted, kFlat, kScooped };
constexpr float kMidsC9 = 6.8e-9f;
constexpr float kFlatC8 = 10e-9f;
constexpr float kBoostedC8 = 5.6e-9f;

// Devices: stand-in 2N5133 (2N5088 die) and 1N4148, from sim/models.lib
constexpr double kThermalV = 0.025852;
constexpr double kEarlyV = 62.37;
constexpr double kCollectorBaseCap = 2.2e-12;  // Cjc at the bias point
constexpr double kDiodeIs = 4.352e-9;
constexpr double kDiodeN = 1.906;
constexpr double kDiodeRs = 0.6458;

struct Variant {
  // Q4 input stage, fitted at its unloaded collector
  float input_hp_hz;  // C1
  float q4_gain;
  float q4_lp_hz;     // C10 across R9
  float q4_headroom;  // collector swing up to cutoff
  float q4_floor;     // collector swing down to saturation
  float q4_curve;     // even-harmonic bend, scaled by 1/R^2 of the load
  float q4_load_r;    // Q3's side of the Sustain pot, as the bend sees it
  // Q4's output impedance
  float r13, r9, c10, r2, r14, r22, q4_ic;
  // Sustain pot, Q3, Q2, tone stack and Q1's input, as one circuit
  float c4, r23, c5, r19;
  float r20, r21, r18, r17, c12, c6, q3_ic;
  float c13, r12, r16, r10, r11, r15, c11, c7, q2_ic;
  float r8, c8, c9, r5, c3;
  float r7, r3, r4, q1_ic;
  float hfe;  // in circuit, all four transistors
  // Q1 output stage. Rails are collector swing into C2 and the volume pot.
  float q1_gain, q1_headroom, q1_floor, output_hp_hz;
  float output_trim;  // matches loudness across variants
};

// 1973 V2 "Ram's Head" (Kit Rae's #3), FS36999 (2N5133) transistors, 1N914s
constexpr Variant kV2_RamsHead = {
    40.1f,    8.836f,  1135.0f, 3.75f,   -4.6f,  0.3e6f,  16e3f,     // Q4
    10e3f,    470e3f,  470e-12f, 33e3f,  100e3f, 100.0f,  0.408e-3f,
    0.1e-6f,  560.0f,  0.1e-6f, 10e3f,                               // sustain
    100e3f,   100.0f,  10e3f,   470e3f,  470e-12f, 0.1e-6f, 0.408e-3f,  // Q3
    0.1e-6f,  10e3f,   100e3f,  100.0f,  10e3f,  470e3f,  470e-12f,  // Q2
    0.1e-6f,  0.386e-3f,
    33e3f,    12e-9f,  4e-9f,   33e3f,   0.1e-6f,                    // tone
    470e3f,   100e3f,  2.7e3f,  0.303e-3f, 206.0f,                   // Q1 in
    3.212f,   2.73f,   -4.95f,  15.8f,   0.65f,                      // Q1, out
};

// 1973 V2 "Violet" Ram's Head (Kit Rae's #4), FS36999 (2N5133) transistors,
// 1N914s
constexpr Variant kV2_Violet = {
    40.1f,    9.251f,  1086.0f, 3.9f,    -4.43f, 0.3e6f,  16e3f,     // Q4
    12e3f,    470e3f,  470e-12f, 33e3f,  100e3f, 100.0f,  0.353e-3f,
    0.1e-6f,  560.0f,  0.1e-6f, 8.2e3f,                              // sustain
    100e3f,   100.0f,  12e3f,   470e3f,  470e-12f, 0.1e-6f, 0.353e-3f,  // Q3
    0.1e-6f,  8.2e3f,  100e3f,  100.0f,  12e3f,  470e3f,  470e-12f,  // Q2
    0.1e-6f,  0.331e-3f,
    33e3f,    10e-9f,  4e-9f,   33e3f,   0.1e-6f,                    // tone
    470e3f,   100e3f,  2.7e3f,  0.302e-3f, 204.5f,                   // Q1 in
    3.777f,   3.2f,    -4.35f,  15.4f,   0.506f,                      // Q1, out
};

// V1 "Triangle", 1967 pot dates, FS36999 (2N5133) transistors, 1N914s
constexpr Variant kV1_Triangle = {
    40.1f,    8.927f,  1039.0f, 3.75f,   -4.6f,  0.3e6f,  16e3f,     // Q4
    10e3f,    470e3f,  500e-12f, 33e3f,  100e3f, 100.0f,  0.408e-3f,
    0.1e-6f,  820.0f,  0.1e-6f, 8.2e3f,                              // sustain
    100e3f,   100.0f,  10e3f,   470e3f,  500e-12f, 0.1e-6f, 0.408e-3f,  // Q3
    0.1e-6f,  8.2e3f,  100e3f,  100.0f,  15e3f,  470e3f,  500e-12f,  // Q2
    0.1e-6f,  0.272e-3f,
    33e3f,    10e-9f,  4e-9f,   33e3f,   0.1e-6f,                    // tone
    390e3f,   100e3f,  2.7e3f,  0.384e-3f, 204.2f,                   // Q1 in
    3.8f,     4.07f,   -3.15f,  15.4f,   0.51f,                      // Q1, out
};

// First-order ADAA hard clip. Same-segment cases are solved exactly to dodge
// float cancellation at high gain.
class AdaaClip {
 public:
  void SetRails(float lo, float hi) {
    lo_ = lo;
    hi_ = hi;
  }

  void Reset() { x1_ = 0.0f; }

  float Process(float x) {
    float y;
    if (x >= hi_ && x1_ >= hi_) {
      y = hi_;
    } else if (x <= lo_ && x1_ <= lo_) {
      y = lo_;
    } else if (x > lo_ && x < hi_ && x1_ > lo_ && x1_ < hi_) {
      y = 0.5f * (x + x1_);
    } else {
      const float dx = x - x1_;
      y = fabsf(dx) < 1e-5f ? Clip(0.5f * (x + x1_))
                            : (Antideriv(x) - Antideriv(x1_)) / dx;
    }
    x1_ = x;
    return y;
  }

 private:
  float Clip(float x) const { return x > hi_ ? hi_ : (x < lo_ ? lo_ : x); }

  float Antideriv(float x) const {
    if (x > hi_) return hi_ * x - 0.5f * hi_ * hi_;
    if (x < lo_) return lo_ * x - 0.5f * lo_ * lo_;
    return 0.5f * x * x;
  }

  float lo_ = -1.0f;
  float hi_ = 1.0f;
  float x1_ = 0.0f;
};

// One diode pair at a port, solved ahead of time: current as a function of
// the port's open-circuit voltage p, from v + k i(v) = p with
// i = 2 Is sinh(v / (N Vt)). Odd in p, so only p >= 0 is stored, as cubic
// pieces on a uniform grid; past kMaxP the current is a straight line.
class DiodeTable {
 public:
  static constexpr int kPieces = 400;
  static constexpr float kMaxP = 8.0f;  // volts, well past any real swing

  void Build(double k);

  float Current(float p) const {
    const float ap = fabsf(p);
    const float x = ap * (kPieces / kMaxP);
    float i;
    if (x < kPieces) {
      const int n = static_cast<int>(x);
      const float t = x - static_cast<float>(n);
      const float* c = poly_[n];
      i = ((c[3] * t + c[2]) * t + c[1]) * t + c[0];
    } else {
      i = end_i_ + end_slope_ * (ap - kMaxP);
    }
    return copysignf(i, p);
  }

 private:
  float poly_[kPieces][4];
  float end_i_, end_slope_;
};

inline void DiodeTable::Build(double k) {
  const double nvt = kDiodeN * kThermalV;
  const double h = static_cast<double>(kMaxP) / kPieces;
  double v = 0.0, i = 0.0, prev_i = 0.0, prev_d = 0.0;
  for (int n = 0; n <= kPieces; ++n) {
    const double p = n * h;
    double g = 0.0;
    // Newton, starting from the previous grid point's answer
    for (int it = 0; it < 50; ++it) {
      const double e = exp(v / nvt);
      i = kDiodeIs * (e - 1.0 / e);
      g = kDiodeIs / nvt * (e + 1.0 / e);
      const double step = (v + k * i - p) / (1.0 + k * g);
      v -= fmax(-4.0 * nvt, fmin(4.0 * nvt, step));
      if (fabs(step) < 1e-13) break;
    }
    const double e = exp(v / nvt);
    i = kDiodeIs * (e - 1.0 / e);
    g = kDiodeIs / nvt * (e + 1.0 / e);
    const double d = h * g / (1.0 + k * g);  // di/dp across one piece
    if (n > 0) {
      float* c = poly_[n - 1];
      c[0] = static_cast<float>(prev_i);
      c[1] = static_cast<float>(prev_d);
      c[2] = static_cast<float>(3.0 * (i - prev_i) - 2.0 * prev_d - d);
      c[3] = static_cast<float>(2.0 * (prev_i - i) + prev_d + d);
    }
    prev_i = i;
    prev_d = d;
  }
  end_i_ = static_cast<float>(prev_i);
  end_slope_ = static_cast<float>(prev_d / h);
}

// Nodal (DK method) model from Q4's open-circuit collector to Q1's base.
// Caps are trapezoidal states and transistors are linear at their bias point.
// The diode pairs come from tables: K is nearly lower triangular (Q3's pair
// drives Q2's, barely the reverse), so each pair is a 1D problem.
class Network {
 public:
  static constexpr int kCaps = 11;
  static constexpr int kPorts = 2;
  static constexpr int kInputs = kCaps + 1 + kPorts;  // states, u, currents
  static constexpr int kRows = kCaps + 1;             // next states, output

  // Everything Process() needs for one set of pot positions. Row k of
  // update maps [states, u, port currents] to state k's next value; the last
  // row is the output.
  struct Coeffs {
    float port[kPorts][kCaps + 1], k[kPorts][kPorts];
    float update[kRows][kInputs];
    DiodeTable diode[kPorts];
  };

  // Solves the circuit for sustain and tone wiper positions and builds the
  // diode tables: about 3 ms on the pedal, so never on the audio thread.
  static void Compute(const Variant& v, float c8, float c9, float sustain,
                      float tone, float rate, Coeffs& c);

  void Reset() {
    for (float& x : x_) x = 0.0f;
  }

  float Process(const Coeffs& c, float u) {
    x_[kCaps] = u;
    float p0 = 0.0f, p1 = 0.0f;
#pragma GCC unroll 12
    for (int j = 0; j <= kCaps; ++j) {
      p0 += c.port[0][j] * x_[j];
      p1 += c.port[1][j] * x_[j];
    }
    // Q2's pair loads Q3's through k[0][1] only weakly, so last sample's
    // current stands in for it
    const float i0 = c.diode[0].Current(p0 - c.k[0][1] * x_[kCaps + 2]);
    const float i1 = c.diode[1].Current(p1 - c.k[1][0] * i0);
    x_[kCaps + 1] = i0;
    x_[kCaps + 2] = i1;

    // Four rows at a time keeps four independent FMA chains in flight
    float next[kRows];
    for (int k = 0; k < kRows; k += 4) {
      float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
#pragma GCC unroll 14
      for (int j = 0; j < kInputs; ++j) {
        s0 += c.update[k][j] * x_[j];
        s1 += c.update[k + 1][j] * x_[j];
        s2 += c.update[k + 2][j] * x_[j];
        s3 += c.update[k + 3][j] * x_[j];
      }
      next[k] = s0;
      next[k + 1] = s1;
      next[k + 2] = s2;
      next[k + 3] = s3;
    }
    for (int k = 0; k < kCaps; ++k) x_[k] = next[k];
    return next[kCaps];
  }

 private:
  static_assert(kRows % 4 == 0, "Process() steps rows four at a time");

  // States, then the input u and the two port currents
  float x_[kInputs] = {};
};

inline void Network::Compute(const Variant& v, float c8, float c9,
                             float sustain, float tone, float rate,
                             Coeffs& c) {
  // Nodes. kSrc is Q4's open-circuit collector, the input u.
  enum {
    kC4, kSt, kSw, kN3, kB3, kE3, kC3, kD3, kN2, kB2, kE2, kC2, kD2,
    kTl, kTh, kTw, kB1, kQx, kNodes
  };
  constexpr int kGnd = -1, kSrc = -2;
  constexpr int kCols = 1 + kCaps + kPorts;  // u, then caps, then ports

  double g[kNodes][kNodes] = {};
  double rhs[kNodes][kCols] = {};
  auto admit = [&](int a, int b, double y) {
    if (a >= 0) g[a][a] += y;
    if (b >= 0) g[b][b] += y;
    if (a >= 0 && b >= 0) {
      g[a][b] -= y;
      g[b][a] -= y;
    }
    if (a == kSrc && b >= 0) rhs[b][0] += y;
    if (b == kSrc && a >= 0) rhs[a][0] += y;
  };
  auto res = [&](int a, int b, double r) { admit(a, b, 1.0 / r); };
  // Linear BJT: hybrid-pi, Early resistance, emitter resistor to ground
  auto bjt = [&](int b, int col, int e, double ic, double re) {
    const double gm = ic / kThermalV;
    res(b, e, v.hfe / gm);
    res(e, kGnd, re);
    res(col, e, kEarlyV / ic);
    g[col][b] += gm;
    g[col][e] -= gm;
    g[e][b] -= gm;
    g[e][e] += gm;
  };

  // Q4's output: R13 || (base source R + R9 || C10) / (1 + loop gain)
  const double hfe = v.hfe;
  const double q4_rin = hfe * kThermalV / v.q4_ic + (hfe + 1.0) * v.r22;
  const double q4_rs = 1.0 / (1.0 / v.r2 + 1.0 / v.r14 + 1.0 / q4_rin);
  const double q4_k = 1.0 + hfe / q4_rin * q4_rs;
  res(kSrc, kC4, v.r13);
  res(kSrc, kQx, v.r9 / q4_k);
  res(kQx, kC4, q4_rs / q4_k);

  res(kSt, kSw, kSustainPot * (1.0 - sustain) + 1.0);
  res(kSw, kGnd, kSustainPot * sustain + 1.0 + v.r23);
  res(kN3, kB3, v.r19);
  res(kB3, kGnd, v.r20);
  bjt(kB3, kC3, kE3, v.q3_ic, v.r21);
  res(kC3, kGnd, v.r18);
  res(kC3, kB3, v.r17);
  res(kN2, kB2, v.r12);
  res(kB2, kGnd, v.r16);
  bjt(kB2, kC2, kE2, v.q2_ic, v.r10);
  res(kC2, kGnd, v.r11);
  res(kC2, kB2, v.r15);
  res(kC2, kTl, v.r8);
  res(kTl, kTw, kTonePot * tone + 1.0);
  res(kTw, kTh, kTonePot * (1.0 - tone) + 1.0);
  res(kTh, kGnd, v.r5);
  const double q1_rin = (hfe + 1.0) * (kThermalV / v.q1_ic + v.r4);
  res(kB1, kGnd, 1.0 / (1.0 / v.r7 + 1.0 / v.r3 + 1.0 / q1_rin));

  const int cap_a[kCaps] = {kC4, kSw, kC3, kC3, kC3, kC2,
                            kC2, kTl, kC2, kTw, kSrc};
  const int cap_b[kCaps] = {kSt, kN3, kB3, kD3, kN2, kB2,
                            kD2, kGnd, kTh, kB1, kQx};
  const double cap[kCaps] = {v.c4,  v.c5, v.c12 + kCollectorBaseCap,
                             v.c6,  v.c13, v.c11 + kCollectorBaseCap,
                             v.c7,  c8,   c9,
                             v.c3,  v.c10 * q4_k};
  const int port_a[kPorts] = {kD3, kD2}, port_b[kPorts] = {kB3, kB2};
  for (int k = 0; k < kCaps; ++k) {
    const double gc = 2.0 * cap[k] * rate;
    admit(cap_a[k], cap_b[k], gc);
    if (cap_a[k] >= 0) rhs[cap_a[k]][1 + k] += 1.0;
    if (cap_b[k] >= 0) rhs[cap_b[k]][1 + k] -= 1.0;
  }
  for (int k = 0; k < kPorts; ++k) {
    rhs[port_a[k]][1 + kCaps + k] -= 1.0;
    rhs[port_b[k]][1 + kCaps + k] += 1.0;
  }

  // Gaussian elimination with partial pivoting; rhs becomes node voltages
  // per unit of each column's source.
  for (int col = 0; col < kNodes; ++col) {
    int piv = col;
    for (int r = col + 1; r < kNodes; ++r) {
      if (fabs(g[r][col]) > fabs(g[piv][col])) piv = r;
    }
    if (piv != col) {
      for (int j = 0; j < kNodes; ++j) {
        const double t = g[col][j];
        g[col][j] = g[piv][j];
        g[piv][j] = t;
      }
      for (int j = 0; j < kCols; ++j) {
        const double t = rhs[col][j];
        rhs[col][j] = rhs[piv][j];
        rhs[piv][j] = t;
      }
    }
    for (int r = col + 1; r < kNodes; ++r) {
      const double f = g[r][col] / g[col][col];
      if (f == 0.0) continue;
      for (int j = col; j < kNodes; ++j) g[r][j] -= f * g[col][j];
      for (int j = 0; j < kCols; ++j) rhs[r][j] -= f * rhs[col][j];
    }
  }
  for (int r = kNodes - 1; r >= 0; --r) {
    for (int j = 0; j < kCols; ++j) {
      double s = rhs[r][j];
      for (int k = r + 1; k < kNodes; ++k) s -= g[r][k] * rhs[k][j];
      rhs[r][j] = s / g[r][r];
    }
  }

  // Voltage between two nodes per unit of column j's source
  auto across = [&](int a, int b, int j) {
    auto node = [&](int n) {
      if (n >= 0) return rhs[n][j];
      return n == kSrc && j == 0 ? 1.0 : 0.0;
    };
    return node(a) - node(b);
  };
  // Column of update for each source column of rhs
  auto input = [](int j) {
    return j == 0 ? kCaps : (j <= kCaps ? j - 1 : j);
  };
  for (int j = 0; j < kCols; ++j) {
    // Next state is 2 gc vc - state; folded here in double, where the
    // big-cap cancellation costs nothing
    for (int k = 0; k < kCaps; ++k) {
      const double gc2 = 4.0 * cap[k] * rate;
      double m = gc2 * across(cap_a[k], cap_b[k], j);
      if (j == 1 + k) m -= 1.0;
      c.update[k][input(j)] = static_cast<float>(m);
    }
    c.update[kCaps][input(j)] = static_cast<float>(across(kB1, kGnd, j));
  }
  for (int k = 0; k < kPorts; ++k) {
    for (int j = 0; j <= kCaps; ++j) {
      c.port[k][input(j)] =
          static_cast<float>(across(port_a[k], port_b[k], j));
    }
    // Port voltage falls by K per amp of diode current; Rs adds in series
    for (int j = 0; j < kPorts; ++j) {
      c.k[k][j] = static_cast<float>(
          -across(port_a[k], port_b[k], 1 + kCaps + j) +
          (k == j ? kDiodeRs : 0.0));
    }
    c.diode[k].Build(-across(port_a[k], port_b[k], 1 + kCaps + k) + kDiodeRs);
  }
}

// Whole pedal, input in volts to output in volts. Volume, tone and sustain
// are wiper positions, 0 to 1 along the track; any taper is the caller's.
// Every circuit solve runs in Update() on the main loop; the audio thread
// only swaps finished coefficient sets in.
class Circuit {
 public:
  // Solves on the spot, so call it before audio starts
  void Init(float sample_rate, const Variant& variant, Mids mids) {
    sample_rate_ = sample_rate;
    smooth_coeff_ = 1.0f - expf(-1.0f / (0.005f * sample_rate));
    wanted_v_ = &variant;
    wanted_mids_ = mids;
    Solve(coeffs_[active_], variant, mids, tone_, sustain_);
    set_v_[active_] = &variant;
    set_mids_[active_] = mids;
    solved_tone_ = tone_;
    solved_sustain_ = sustain_;
    solved_generation_ = generation_;
    mids_ = mids;
    oversampler_.Init();
    network_oversampler_.Init();
    Reset(variant);
  }

  // Asks for another circuit or tone stack. Update() solves it, then
  // SwitchReady() turns true and Switch() puts it in.
  void Request(const Variant& v, Mids mids) {
    if (&v == wanted_v_ && mids == wanted_mids_) return;
    wanted_v_ = &v;
    wanted_mids_ = mids;
    std::atomic_signal_fence(std::memory_order_release);
    ++generation_;
  }

  // True while the circuit playing isn't the one last requested
  bool SwitchPending() const {
    return v_ != wanted_v_ || mids_ != wanted_mids_;
  }

  bool SwitchReady() const {
    return pending_ && pending_generation_ == generation_;
  }

  // A new variant clears all state, so call it while the output is faded out
  void Switch() {
    if (!SwitchReady()) return;
    std::atomic_signal_fence(std::memory_order_acquire);
    const int next = active_ ^ 1;
    const Variant* v = set_v_[next];
    mids_ = set_mids_[next];
    active_ = next;
    pending_ = false;
    if (v != v_) Reset(*v);
  }

  // Call once per block from the audio callback. Swaps in knob solves; a
  // solve for a switch waits for Switch().
  void SetControls(float volume, float tone, float sustain) {
    volume_ = volume;
    tone_ = tone;
    sustain_ = sustain;
    if (pending_) {
      std::atomic_signal_fence(std::memory_order_acquire);
      const int next = active_ ^ 1;
      if (pending_generation_ != generation_) {
        pending_ = false;  // solved for an older request
      } else if (set_v_[next] == v_ && set_mids_[next] == mids_) {
        active_ = next;
        pending_ = false;
      }
    }
    UpdateCurve();
  }

  // Call from the main loop. Solves the requested circuit at the latest knob
  // positions into the spare coefficient set, for the audio thread to swap.
  void Update() {
    if (pending_) return;
    const unsigned generation = generation_;
    std::atomic_signal_fence(std::memory_order_acquire);
    const Variant* v = wanted_v_;
    const Mids mids = wanted_mids_;
    const float tone = tone_, sustain = sustain_;
    if (generation == solved_generation_ &&
        fabsf(tone - solved_tone_) < 0.002f &&
        fabsf(sustain - solved_sustain_) < 0.002f) {
      return;
    }
    const int spare = active_ ^ 1;
    Solve(coeffs_[spare], *v, mids, tone, sustain);
    set_v_[spare] = v;
    set_mids_[spare] = mids;
    solved_tone_ = tone;
    solved_sustain_ = sustain;
    solved_generation_ = generation;
    pending_generation_ = generation;
    std::atomic_signal_fence(std::memory_order_release);
    pending_ = true;
  }

  float Process(float x) {
    const Variant& v = *v_;
    const Network::Coeffs& coeffs = coeffs_[active_];
    daisysp::fonepole(q4_curve_s_, q4_curve_, smooth_coeff_);
    daisysp::fonepole(volume_s_, volume_, smooth_coeff_);

    float os[2];
    oversampler_.Up(x, os);
    for (float& s : os) {
      // Q4 inverts, and so does Q1; Q3 and Q2 cancel inside the network.
      // Signs are kept so the lopsided clips face the right way.
      s = q4_clip_.Process(-v.q4_gain * q4_lp_.Process(input_hp_.Process(s)));
      s += q4_curve_s_ * s * s;
      float os4[2];
      network_oversampler_.Up(s, os4);
      for (float& q : os4) q = network_.Process(coeffs, q);
      s = network_oversampler_.Down(os4);
    }
    const float collector =
        q1_clip_.Process(-v.q1_gain * oversampler_.Down(os));
    return v.output_trim * output_hp_.Process(collector) * volume_s_;
  }

 private:
  static void InitFilter(daisysp::OnePole& f, float hz, float rate, bool hp) {
    f.Init();
    f.SetFilterMode(hp ? daisysp::OnePole::FILTER_MODE_HIGH_PASS
                       : daisysp::OnePole::FILTER_MODE_LOW_PASS);
    f.SetFrequency(hz / rate);
  }

  void Solve(Network::Coeffs& c, const Variant& v, Mids mids, float tone,
             float sustain) const {
    float c8 = v.c8, c9 = v.c9;
    if (mids != Mids::kScooped) {
      c8 = mids == Mids::kFlat ? kFlatC8 : kBoostedC8;
      c9 = kMidsC9;
    }
    // The network sits behind both 2x stages
    Network::Compute(v, c8, c9, sustain, tone, 4.0f * sample_rate_, c);
  }

  void Reset(const Variant& v) {
    v_ = &v;
    const float os_rate = 2.0f * sample_rate_;
    InitFilter(input_hp_, v.input_hp_hz, os_rate, true);
    InitFilter(q4_lp_, v.q4_lp_hz, os_rate, false);
    InitFilter(output_hp_, v.output_hp_hz, sample_rate_, true);
    q4_clip_.Reset();
    q4_clip_.SetRails(v.q4_floor, v.q4_headroom);
    q1_clip_.Reset();
    q1_clip_.SetRails(v.q1_floor, v.q1_headroom);
    network_.Reset();
    oversampler_.Reset();
    network_oversampler_.Reset();
    UpdateCurve();
    q4_curve_s_ = q4_curve_;
    volume_s_ = volume_;
  }

  // Load on Q4's collector, for its even-harmonic bend only
  void UpdateCurve() {
    const Variant& v = *v_;
    const float sustain = sustain_;
    const float r_top = kSustainPot * (1.0f - sustain);
    const float r_bot = kSustainPot * sustain + v.r23;
    const float r_load = r_top + r_bot * v.q4_load_r / (r_bot + v.q4_load_r);
    const float r_par = v.r13 * r_load / (v.r13 + r_load);
    q4_curve_ = -v.q4_curve / (r_par * r_par);
  }

  const Variant* v_ = &kV2_Violet;
  Mids mids_ = Mids::kScooped;
  float sample_rate_ = 48000.0f;
  float smooth_coeff_ = 1.0f;

  volatile float volume_ = 0.5f, tone_ = 0.5f, sustain_ = 0.5f;
  float q4_curve_ = 0.0f;
  float volume_s_ = 0.0f, q4_curve_s_ = 0.0f;

  // Two coefficient sets: the audio thread reads coeffs_[active_], Update()
  // writes the other and raises pending_ for the audio thread to swap.
  // generation_ counts requests, so a solve for an old one is dropped.
  Network::Coeffs coeffs_[2];
  const Variant* set_v_[2] = {&kV2_Violet, &kV2_Violet};
  Mids set_mids_[2] = {Mids::kScooped, Mids::kScooped};
  const Variant* volatile wanted_v_ = &kV2_Violet;
  volatile Mids wanted_mids_ = Mids::kScooped;
  volatile int active_ = 0;
  volatile bool pending_ = false;
  volatile unsigned generation_ = 0, pending_generation_ = 0;
  unsigned solved_generation_ = 0;
  float solved_tone_ = -1.0f, solved_sustain_ = -1.0f;

  daisysp::OnePole input_hp_, q4_lp_, output_hp_;
  AdaaClip q4_clip_, q1_clip_;
  Network network_;
  Halfband2x<24> oversampler_;
  // Only has to keep 76-96 kHz out of the network, so it can be shorter
  Halfband2x<12> network_oversampler_;
};

}  // namespace the_why
