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

// The 5E3 as a chain of per-stage solves, cheap enough for block-4 audio.
// Parts and tube equations come from dk.h. Each tube stage is solved alone
// against the Thevenin view of its neighbours; MODEL.md lists what that
// leaves out. Builds on the host too (no libDaisy).

#pragma once

#include <cmath>
#include <cstdint>

#include "dk.h"

// The firmware can define this as a cycle counter to time each section
#ifndef MISTER_TWEEDY_CYCLES
#define MISTER_TWEEDY_CYCLES() 0u
#endif


namespace mister_tweedy {

namespace amp {

// --- Exact tube equations, for building tables ---

inline double TriodeIp(const dk::TubeModel& m, double vgk, double vpk) {
  const double root = std::sqrt(m.kvb + vpk * vpk);
  double sp, sig, ip, dip;
  dk::internal::Softplus(std::fmin(m.kp * (1.0 / m.mu + vgk / root), 80.0),
                         &sp, &sig);
  dk::internal::PlateLaw(m, vpk / m.kp * sp, &ip, &dip);
  return ip;
}

inline double GridI(double rgi, double vgk) {
  double d;
  return std::fmax(dk::GridCurrent(rgi, vgk, &d), 0.0);
}

// Root of a function that rises through zero on [lo, hi] (Illinois method)
template <class F>
double Root(F f, double lo, double hi) {
  double flo = f(lo), fhi = f(hi);
  if (flo >= 0.0) return lo;
  if (fhi <= 0.0) return hi;
  int side = 0;
  double x = lo;
  for (int n = 0; n < 60; ++n) {
    x = (lo * fhi - hi * flo) / (fhi - flo);
    const double fx = f(x);
    if (std::fabs(fx) < 1e-12 || hi - lo < 1e-9) break;
    if (fx < 0.0) {
      lo = x;
      flo = fx;
      if (side == -1) fhi *= 0.5;
      side = -1;
    } else {
      hi = x;
      fhi = fx;
      if (side == 1) flo *= 0.5;
      side = 1;
    }
  }
  return x;
}

// --- Tables ---

// Uniform grid, linear between points. Below the range it holds the first
// value with zero slope; above, it extends the last segment.
template <int N>
struct Table1D {
  float lo, inv_h;
  float y[N];

  template <class F>
  void Build(double lo_, double hi, F f) {
    lo = static_cast<float>(lo_);
    inv_h = static_cast<float>((N - 1) / (hi - lo_));
    for (int n = 0; n < N; ++n) y[n] = f(lo_ + (hi - lo_) * n / (N - 1));
  }

  float Eval(float x, float* slope) const {
    const float t = (x - lo) * inv_h;
    if (t <= 0.0f) {
      *slope = 0.0f;
      return y[0];
    }
    int i = static_cast<int>(t);
    if (i > N - 2) i = N - 2;
    const float d = y[i + 1] - y[i];
    *slope = d * inv_h;
    return y[i] + (t - i) * d;
  }
};

// K outputs over a uniform 2D grid, bilinear, clamped at the edges
template <int NX, int NY, int K>
struct Table2D {
  float x0, inv_hx, y0, inv_hy;
  float d[NY][NX][K];

  template <class F>
  void Build(double xlo, double xhi, double ylo, double yhi, F f) {
    x0 = static_cast<float>(xlo);
    y0 = static_cast<float>(ylo);
    inv_hx = static_cast<float>((NX - 1) / (xhi - xlo));
    inv_hy = static_cast<float>((NY - 1) / (yhi - ylo));
    for (int j = 0; j < NY; ++j) {
      const double y = ylo + (yhi - ylo) * j / (NY - 1);
      for (int i = 0; i < NX; ++i) {
        f(xlo + (xhi - xlo) * i / (NX - 1), y, d[j][i]);
      }
    }
  }

  void Eval(float x, float y, float* out) const {
    const float tx = fminf(fmaxf((x - x0) * inv_hx, 0.0f), NX - 1.001f);
    const float ty = fminf(fmaxf((y - y0) * inv_hy, 0.0f), NY - 1.001f);
    const int ix = static_cast<int>(tx), iy = static_cast<int>(ty);
    const float fx = tx - ix, fy = ty - iy;
    const float* a = d[iy][ix];
    const float* b = d[iy + 1][ix];
    for (int k = 0; k < K; ++k) {
      const float r0 = a[k] + fx * (a[K + k] - a[k]);
      const float r1 = b[k] + fx * (b[K + k] - b[k]);
      out[k] = r0 + fy * (r1 - r0);
    }
  }
};

// --- Linear networks: nodal analysis, trapezoidal companions ---

// Conductance matrix in double, inverted once per build. Node -1 is ground.
template <int N>
struct Stamper {
  double g[N][N] = {};

  void G(int a, int b, double gab) {
    if (a >= 0) g[a][a] += gab;
    if (b >= 0) g[b][b] += gab;
    if (a >= 0 && b >= 0) {
      g[a][b] -= gab;
      g[b][a] -= gab;
    }
  }
  void R(int a, int b, double r) { G(a, b, 1.0 / r); }

  // Gauss-Jordan with partial pivoting
  bool Invert(double (&out)[N][N]) const {
    double a[N][N], inv[N][N];
    for (int r = 0; r < N; ++r) {
      for (int c = 0; c < N; ++c) {
        a[r][c] = g[r][c];
        inv[r][c] = r == c ? 1.0 : 0.0;
      }
    }
    for (int c = 0; c < N; ++c) {
      int piv = c;
      for (int r = c + 1; r < N; ++r) {
        if (std::fabs(a[r][c]) > std::fabs(a[piv][c])) piv = r;
      }
      if (a[piv][c] == 0.0) return false;
      for (int k = 0; k < N; ++k) {
        std::swap(a[c][k], a[piv][k]);
        std::swap(inv[c][k], inv[piv][k]);
      }
      const double s = 1.0 / a[c][c];
      for (int k = 0; k < N; ++k) {
        a[c][k] *= s;
        inv[c][k] *= s;
      }
      for (int r = 0; r < N; ++r) {
        if (r == c || a[r][c] == 0.0) continue;
        const double f = a[r][c];
        for (int k = 0; k < N; ++k) {
          a[r][k] -= f * a[c][k];
          inv[r][k] -= f * inv[c][k];
        }
      }
    }
    for (int r = 0; r < N; ++r) {
      for (int c = 0; c < N; ++c) out[r][c] = inv[r][c];
    }
    return true;
  }
};

// Current a->b is g v + h. Caps: g = 2C fs; inductors: g = 1 / (2L fs)
struct Reactive {
  int8_t a, b;
  bool inductor;
  double g;
};

// A Net compiled for its inputs (currents into nodes) and the node voltages
// read back: h' = a h + b u, y = c h + d u. Built in double, run in float,
// since the M7 runs doubles several times slower
template <int NR, int NU, int NO>
struct NetSs {
  float a[NR][NR], b[NR][NU], c[NO][NR], d[NO][NU];
};

template <int N, int NR>
struct Net {
  Reactive r[NR];
  float h[NR] = {};
  int n_r = 0;

  void C(int a, int b, double c, double fs) { Add(a, b, false, 2.0 * c * fs); }
  void L(int a, int b, double l, double fs) {
    Add(a, b, true, 1.0 / (2.0 * l * fs));
  }
  void Stamp(Stamper<N>* s) const {
    for (int k = 0; k < n_r; ++k) s->G(r[k].a, r[k].b, r[k].g);
  }

  void Reset() {
    for (int k = 0; k < NR; ++k) h[k] = 0.0f;
  }

  // Folds the inverse mm, the companions and the terminals into NetSs
  template <int NU, int NO>
  void Compile(const double (*mm)[N], const int (&in)[NU],
               const int (&out)[NO], NetSs<NR, NU, NO>* ss) const {
    double cv[N][NR], dv[N][NU];
    for (int i = 0; i < N; ++i) {
      for (int k = 0; k < NR; ++k) {
        cv[i][k] = (r[k].b >= 0 ? mm[i][r[k].b] : 0.0) -
                   (r[k].a >= 0 ? mm[i][r[k].a] : 0.0);
      }
      for (int j = 0; j < NU; ++j) dv[i][j] = mm[i][in[j]];
    }
    for (int k = 0; k < NR; ++k) {
      const double sg = r[k].inductor ? 2.0 * r[k].g : -2.0 * r[k].g;
      const double s1 = r[k].inductor ? 1.0 : -1.0;
      for (int l = 0; l < NR; ++l) {
        const double va = r[k].a >= 0 ? cv[r[k].a][l] : 0.0;
        const double vb = r[k].b >= 0 ? cv[r[k].b][l] : 0.0;
        ss->a[k][l] = static_cast<float>(sg * (va - vb) + (k == l ? s1 : 0.0));
      }
      for (int j = 0; j < NU; ++j) {
        const double va = r[k].a >= 0 ? dv[r[k].a][j] : 0.0;
        const double vb = r[k].b >= 0 ? dv[r[k].b][j] : 0.0;
        ss->b[k][j] = static_cast<float>(sg * (va - vb));
      }
    }
    for (int o = 0; o < NO; ++o) {
      for (int k = 0; k < NR; ++k) {
        ss->c[o][k] = static_cast<float>(cv[out[o]][k]);
      }
      for (int j = 0; j < NU; ++j) {
        ss->d[o][j] = static_cast<float>(dv[out[o]][j]);
      }
    }
  }

  // Output o for inputs u, before Step
  template <int NU, int NO>
  float Out(const NetSs<NR, NU, NO>& ss, int o, const float* u) const {
    float y = 0.0f;
    for (int k = 0; k < NR; ++k) y += ss.c[o][k] * h[k];
    for (int j = 0; j < NU; ++j) y += ss.d[o][j] * u[j];
    return y;
  }

  template <int NU, int NO>
  void Step(const NetSs<NR, NU, NO>& ss, const float* u) {
    float hn[NR];
    for (int k = 0; k < NR; ++k) {
      float t = 0.0f;
      for (int l = 0; l < NR; ++l) t += ss.a[k][l] * h[l];
      for (int j = 0; j < NU; ++j) t += ss.b[k][j] * u[j];
      hn[k] = t;
    }
    for (int k = 0; k < NR; ++k) h[k] = hn[k];
  }

 private:
  void Add(int a, int b, bool ind, double g) {
    r[n_r++] = {static_cast<int8_t>(a), static_cast<int8_t>(b), ind, g};
  }
};

// Grid conduction against a Thevenin source: solves
// vgk + rth ig(vgk) = voc - vk. The left side is convex and rising, so
// Newton from the cutoff side walks down without overshoot.
inline float GridSolve(const Table1D<1024>& ig_tab, float voc, float vk,
                       float rth, float* ig) {
  const float target = voc - vk;
  float u = target, s;
  float i = ig_tab.Eval(u, &s);
  if (i * rth < 1e-4f) {
    *ig = 0.0f;
    return voc;
  }
  for (int n = 0; n < 8; ++n) {
    const float f = u + rth * i - target;
    if (fabsf(f) < 1e-4f) break;
    u -= f / (1.0f + rth * s);
    i = ig_tab.Eval(u, &s);
  }
  *ig = i;
  return u + vk;
}

// --- Circuit constants for the per-stage model ---

constexpr double kN = 31.6227766;  // OT turns ratio, sqrt(8000 / 8)
constexpr float kHalfN = static_cast<float>(kN / 2.0);
// OT winding resistance referred to the secondary: 2 x 200R / N^2 + 0.3R
constexpr double kROtSeries =
    2.0 * dk::kOtRHalf / (kN * kN) + dk::kOtRSecondary;
// Miller capacitance of V2a seen at the mix node: cgp (1 + gain) + ccg
constexpr double kCMiller = 2.4e-12 * 61.0 + 2.3e-12;
// Instantaneous output resistance of the cathodyne's two outputs
constexpr double kRPiPlateOut = 43e3;
constexpr double kRPiCathodeOut = 1.1e3;
// Rectifier peak: PT 360 Vrms per side
constexpr double kVPeak = 360.0 * 1.41421356;
// GZ34's averaged law, i = ((vx - B+1) / kd)^2, fitted to ngspice's PT,
// two RECTGZ34 halves and 16 uF from 50 to 190 mA: within 1 V
constexpr double kGz34Vx = 526.5, kGz34Kd = 292.5;
// Emission ceilings at the nominal heater voltage: a 6V6's current scale
// (its ch, amps) and each rectifier's averaged current, in step with their
// ratings (5Y3 125 mA, GZ34 250 mA)
constexpr float kIc6v6 = 0.3f, kIc5y3 = 0.22f, kIcGz34 = 0.44f;
// Cathodes and filaments track the heater over a few seconds
constexpr float kHeaterTau = 3.0f;

// Emission against nominal at heater voltage m x nominal: cathode T goes
// as m^0.37 from 1050 K (radiation-cooled), Richardson's law with 1.03 eV
inline float Emission(float m) {
  const double t = std::pow(static_cast<double>(m), 0.37);
  return static_cast<float>(t * t *
                            std::exp(12000.0 / 1050.0 * (1.0 - 1.0 / t)));
}

// Scale that softly caps a current x >= 0 at ic: unity well below it
inline float EmissionScale(float x, float ic) {
  const float u = x / ic, u2 = u * u, u4 = u2 * u2, u8 = u4 * u4;
  // Under a quarter of the ceiling the scale is 1 to within 2e-6
  if (u8 < 1.5e-5f) return 1.0f;
  return 1.0f / sqrtf(sqrtf(sqrtf(1.0f + u8)));
}

// V1 network nodes
enum V1Node { kP1a, kP1b, kWn, kWb, kMixN, kTTop, kTCut, kV1Nodes };
// Speaker network nodes: OT secondary, speaker terminal, voice coil
enum SpkNode { kSec, kSpkTerm, kSpk1, kSpk3, kSpk2, kSpkNodes };

// Speaker loads on the 8 ohm tap
// The C12K is parked: uncomment both lines to bring it back
enum Speaker {
  kSpk2x12P12q,
  kSpkP12q,
  kSpkBlue,
  // kSpkC12k,
  kSpeakers
};

// Another speaker from its Re, Fs, Qes, Qms and Le at 1 kHz, borrowing the
// P12Q's lossy voice-coil shape scaled to that Le
inline dk::SpeakerModel FromTs(double re, double fs, double qes, double qms,
                               double le_1k) {
  const dk::SpeakerModel& q = dk::kP12q8;
  const double k = le_1k / 0.67e-3;
  return {re, q.le1 * k, q.le2 * k, q.r2 * k, re * qms / qes, fs, qes};
}

// Line-out gain per load so each plays at the P12Q's level, measured on the
// host at noon and full drive (they agree to 0.15 dB). Post-amp: the clipping
// still follows the real load.
inline float SpeakerTrim(Speaker s) {
  switch (s) {
    case kSpk2x12P12q:
      return 1.698f;  // +4.6 dB
    case kSpkBlue:
      return 0.891f;  // -1.0 dB
    default:
      return 1.0f;
  }
}

inline dk::SpeakerModel SpeakerParams(Speaker s) {
  const dk::SpeakerModel& q = dk::kP12q8;
  switch (s) {
    case kSpk2x12P12q:  // two in parallel: every impedance halves
      return {q.re / 2, q.le1 / 2, q.le2 / 2, q.r2 / 2, q.res / 2, q.fs, q.qes};
    case kSpkBlue:  // Celestion Re, Fs; Qes, Qms, Le from third-party data
      return FromTs(6.4, 75.0, 1.17, 15.89, 0.845e-3);
    // Jensen C12K-8 spec sheet. Its RES (210) disagrees with its own Bl and
    // Mms; Re x Qms / Qes (128) agrees.
    // case kSpkC12k:
    //   return FromTs(6.75, 115.0, 0.86, 16.4, 0.84e-3);
    default:
      return q;
  }
}

// The rectifier: stock 5Y3, or the GZ34 (5AR4) swap
enum Rectifier { kRect5y3, kRectGz34 };

// The tube in the V1 socket: stock 12AY7, or the usual 12AX7 or 5751 swap
enum V1Tube { kV1_12ay7, kV1_12ax7, kV1_5751, kV1Tubes };

// Where the guitar goes: Bright Hi with the jumper cable, or one Hi jack
enum Input { kInJumpered, kInBright, kInNormal };

struct Controls {
  float vol_normal = 0.5f, vol_bright = 0.5f, tone = 0.5f;
  Input input = kInJumpered;
  V1Tube tube = kV1_12ay7;
  Speaker speaker = kSpkP12q;
};

// Everything that changes with the front-panel controls
struct V1Matrix {
  NetSs<5, 3, 1> ss;  // in: P1a, P1b, mix; out: mix
  float gain_a, gain_b;  // input to each V1 grid
  V1Tube tube;
};

inline double Taper(double rotation) { return dk::Taper(rotation); }

}  // namespace amp

// --- The amp ---

class Amp {
 public:
  // Builds tables (a few hundred ms on the Seed) and runs the amp to idle.
  void Init(float fs, const amp::Controls& c) {
    using namespace amp;
    fs_ = fs;
    dt_ = 1.0f / fs;
    heat_k_ = 1.0f - std::exp(-1.0f / (fs * kHeaterTau));

    // Grid current through RGI and the diode
    ig_ax7_.Build(0.0, 40.0, [](double v) { return GridI(dk::k12ax7.rgi, v); });
    ig_6v6_.Build(0.0, 40.0, [](double v) { return GridI(dk::k6v6gt.rgi, v); });

    // Common-cathode stages: plate current on the DC load line, over grid
    // and (B+ minus cathode)
    auto stage = [](const dk::TubeModel& m, double rp) {
      return [&m, rp](double vgk, double beff, float* out) {
        out[0] = static_cast<float>(Root(
            [&](double ip) { return ip - TriodeIp(m, vgk, beff - rp * ip); },
            0.0, beff / rp));
      };
    };
    const dk::TubeModel* v1_models[kV1Tubes] = {&dk::k12ay7, &dk::k12ax7,
                                                &dk::k5751};
    for (int t = 0; t < kV1Tubes; ++t) {
      v1_tab_[t].Build(-12.0, 3.0, 100.0, 340.0,
                       stage(*v1_models[t], dk::kRV1Plate));
      v1_idle_[t] = V1IdlePoint(*v1_models[t]);
    }
    v2_tab_.Build(-10.0, 3.0, 100.0, 340.0, stage(dk::k12ax7, dk::kRV2aPlate));

    // Plate resistance at idle sets each stage's Thevenin output
    rout2_ = OutR(dk::k12ax7, -1.15, 158.0, dk::kRV2aPlate);
    gout2_ = 1.0f / rout2_;

    // V1 network reactances (knob-independent part)
    v1net_.n_r = 0;
    v1net_.C(kP1a, kWn, dk::kCV1Couple, fs);
    v1net_.C(kP1b, kWb, dk::kCV1Couple, fs);
    v1net_.C(kWb, kTTop, dk::kCBright, fs);
    v1net_.C(kTCut, -1, dk::kCTone, fs);
    v1net_.C(kMixN, -1, kCMiller, fs);
    BuildV1(c, &v1_own_);
    SetV1(&v1_own_);

    // PI grid: V2a plate (Thevenin) -> 0.02 uF -> grid; 1M leak to pi_j
    double rth_pi;
    {
      pinet_.n_r = 0;
      pinet_.C(0, 1, dk::kCV2aCouple, fs);
      Stamper<2> s;
      pinet_.Stamp(&s);
      s.R(0, -1, rout2_);
      s.R(1, -1, dk::kRPiGrid);
      double m[2][2];
      s.Invert(m);
      pinet_.Compile(m, {0, 1}, {1}, &pi_ss_);
      rth_pi = m[1][1];
    }

    // Cathodyne: (ip, ig) over the grid's open-circuit voltage and B+3
    pi_tab_.Build(-250.0, 350.0, 100.0, 340.0,
                  [rth_pi](double voc, double b3, float* out) {
                    const double rk = dk::kRPiBias + dk::kRPiTail;
                    double ip = 0.0, ig = 0.0;
                    auto h = [&](double vgk) {
                      ig = GridI(dk::k12ax7.rgi, vgk);
                      const double vk = voc - ig * rth_pi - vgk;
                      ip = vk / rk - ig;
                      const double vpk = b3 - ip * dk::kRPiPlate - vk;
                      return TriodeIp(dk::k12ax7, vgk, vpk) - ip;
                    };
                    h(Root(h, std::fmin(voc, -5.0) - 1.0, 10.0));
                    out[0] = static_cast<float>(std::fmax(ip, 0.0));
                    out[1] = static_cast<float>(ig);
                  });

    // 6V6 grids: PI output -> 0.1 uF -> 220k leak; grid stopper in rth
    for (int k = 0; k < 2; ++k) {
      Net<2, 1>& n = gnet_[k];
      n.n_r = 0;
      n.C(0, 1, dk::kCPiCouple, fs);
      Stamper<2> s;
      n.Stamp(&s);
      s.R(0, -1, k == 0 ? kRPiPlateOut : kRPiCathodeOut);
      s.R(1, -1, dk::kRPwrGrid);
      double m[2][2];
      s.Invert(m);
      n.Compile(m, {0, 1}, {1}, &g_ss_[k]);
      g_rth_[k] = static_cast<float>(m[1][1] + dk::kRPwrStop);
      g_gsrc_[k] = static_cast<float>(
          1.0 / (k == 0 ? kRPiPlateOut : kRPiCathodeOut));
    }

    // 6V6: Koren pentode as (2 vsk^ex / kg1) h(vgk / vsk) atan(vpk / kvb),
    // screen as vsk^ex s(vgk / vsk)
    const dk::TubeModel& p = dk::k6v6gt;
    h6_.Build(-0.6, 0.2, [&p](double x) {
      double sp, sig;
      dk::internal::Softplus(std::fmin(p.kp * (1.0 / p.mu + x), 80.0), &sp,
                             &sig);
      return std::pow(sp / p.kp, p.ex);
    });
    s6_.Build(-0.6, 0.2, [&p](double x) {
      const double b = 1.0 / p.mu + x;
      return b > 0.0 ? std::pow(b, p.ex) / p.kg2 : 0.0;
    });
    atan_.Build(0.0, 50.0, [](double u) { return std::atan(u); });
    vsk_ex_.Build(0.0, 500.0, [&p](double v) { return std::pow(v, p.ex); });

    // OT magnetising inductance and each speaker's electrical side, seen
    // from the secondary
    for (int k = 0; k < kSpeakers; ++k) {
      const dk::SpeakerModel sp = SpeakerParams(static_cast<Speaker>(k));
      const double w = 2.0 * M_PI * sp.fs;
      Net<kSpkNodes, 5>& n = spknets_[k];
      n.n_r = 0;
      n.L(kSec, -1, dk::kOtLPrimary / (kN * kN), fs);
      n.L(kSpk1, kSpk3, sp.le1, fs);
      n.L(kSpk3, kSpk2, sp.le2, fs);
      n.C(kSpk2, -1, sp.qes / (w * sp.re), fs);
      n.L(kSpk2, -1, sp.re / (w * sp.qes), fs);
      Stamper<kSpkNodes> s;
      n.Stamp(&s);
      s.R(kSec, kSpkTerm, kROtSeries);
      s.R(kSpkTerm, kSpk1, sp.re);
      s.R(kSpk3, kSpk2, sp.r2);
      s.R(kSpk2, -1, sp.res);
      double m[kSpkNodes][kSpkNodes];
      s.Invert(m);
      n.Compile(m, {kSec}, {kSec, kSpkTerm}, &spk_ss_[k]);
    }
    SetSpeaker(c.speaker);

    // Idle guesses (sim/tweedsim.py bias), then settle twice: once to find
    // the idle current that calibrates the rectifier, once to re-centre
    b1_ = 371.0f;
    b2_ = 320.0f;
    b3_ = 234.0f;
    vk1_ = v1_idle_[c.tube].vk;
    vk2_ = 1.15f;
    vk6_ = 20.0f;
    ip6_[0] = ip6_[1] = 0.04f;
    vj_ = 40.0f;
    vp20_ = 159.0f;
    vppi0_ = 194.0f;
    vkpi0_ = 41.0f;
    rect_ = kRect5y3;
    ic_rect_ = kIc5y3;
    mains_ = heat_m_ = emis_ = emis_target_ = 1.0f;
    vx_ = static_cast<float>(kVPeak);
    kd_ = static_cast<float>((kVPeak - dk::kBp1Idle) / std::sqrt(0.095));
    Settle(1.5f);
    kd_ = static_cast<float>((kVPeak - dk::kBp1Idle) /
                             std::sqrt(std::fmax(i_load1_, 1e-3)));
    Settle(1.0f);
    CaptureIdle();
    Settle(1.0f);
    kd5y3_ = kd_;
  }

  // Safe to call outside the audio thread; touches nothing Process() reads
  void BuildV1(const amp::Controls& c, amp::V1Matrix* out) const {
    using namespace amp;
    Stamper<kV1Nodes> s;
    v1net_.Stamp(&s);
    const float rout1 = v1_idle_[c.tube].rout;
    s.R(kP1a, -1, rout1);
    s.R(kP1b, -1, rout1);
    auto pot = [&s](int wiper, int top, double frac) {
      s.R(wiper, -1, std::fmax(dk::kRVolume * frac, 1.0));
      s.R(wiper, top, std::fmax(dk::kRVolume * (1.0 - frac), 1.0));
    };
    pot(kWn, kMixN, Taper(c.vol_normal));
    pot(kWb, kMixN, Taper(c.vol_bright));
    const double cut = Taper(c.tone);
    s.R(kTTop, kMixN, std::fmax(dk::kRTone * (1.0 - cut), 1.0));
    s.R(kMixN, kTCut, std::fmax(dk::kRTone * cut, 1.0));
    double m[kV1Nodes][kV1Nodes];
    s.Invert(m);
    v1net_.Compile(m, {kP1a, kP1b, kMixN}, {kMixN}, &out->ss);
    // Jumpered: guitar into Bright Hi, Bright Lo -> Normal Hi; the 68k
    // stoppers and the Normal jack's 1M divide a little. An empty Hi jack
    // grounds its channel's grid
    if (c.input == kInJumpered) {
      const double r_in = 2.0 * dk::kRStop + dk::kRInput;
      out->gain_b = static_cast<float>(1.0 - dk::kRStop / r_in);
      out->gain_a = static_cast<float>(dk::kRInput / r_in);
    } else {
      out->gain_b = c.input == kInBright ? 1.0f : 0.0f;
      out->gain_a = c.input == kInNormal ? 1.0f : 0.0f;
    }
    out->tube = c.tube;
  }

  // A tube swap lands the shared cathode on the new tube's idle, so the
  // bias doesn't thump its way over through the 25 uF cap
  void SetV1(const amp::V1Matrix* m) {
    if (v1m_ != nullptr && v1m_->tube != m->tube) vk1_ = v1_idle_[m->tube].vk;
    v1m_ = m;
  }

  amp::Speaker speaker() const { return speaker_; }
  amp::Rectifier rectifier() const { return rect_; }

  // The rails then slide to the new tube's voltages on their own RC times
  void SetRectifier(amp::Rectifier r) {
    rect_ = r;
    kd_ = r == amp::kRectGz34 ? static_cast<float>(amp::kGz34Kd) : kd5y3_;
    ic_rect_ = r == amp::kRectGz34 ? amp::kIcGz34 : amp::kIc5y3;
    SetMains(mains_);
  }

  // Wall voltage over the nominal 117 V scales the PT secondary and the
  // heaters; the windings' resistance doesn't move, so kd_ stays
  void SetMains(float scale) {
    if (fabsf(scale - heat_m_) > 0.002f) {
      heat_m_ = scale;
      emis_target_ = amp::Emission(scale);
    }
    mains_ = scale;
    vx_ = scale * static_cast<float>(
                      rect_ == amp::kRectGz34 ? amp::kGz34Vx : amp::kVPeak);
  }

  // Swapping starts the new speaker from rest; mute through it
  void SetSpeaker(amp::Speaker s) {
    if (s == speaker_) return;
    speaker_ = s;
    spknet_ = &spknets_[s];
    spkss_ = &spk_ss_[s];
    spknet_->Reset();
  }

  // Input in volts at the guitar jack, output in volts across the speaker
  float Process(float in) {
    using namespace amp;
    const uint32_t t0 = MISTER_TWEEDY_CYCLES();
    // V1: both triodes on the shared cathode
    float o[2];
    const amp::Table2D<512, 16, 1>& v1 = v1_tab_[v1m_->tube];
    const V1Idle& idle = v1_idle_[v1m_->tube];
    v1.Eval(in * v1m_->gain_a - vk1_, b3_ - vk1_, o);
    const float ipa = o[0];
    v1.Eval(in * v1m_->gain_b - vk1_, b3_ - vk1_, o);
    const float ipb = o[0];
    const float g1 = idle.gout;
    float u1[3] = {(b3_ - ipa * kRp1 - idle.vp) * g1,
                   (b3_ - ipb * kRp1 - idle.vp) * g1, 0.0f};
    const float vmix = v1net_.Out(v1m_->ss, 0, u1);
    float ig2;
    const float vg2 =
        GridSolve(ig_ax7_, static_cast<float>(vmix), vk2_,
                  static_cast<float>(v1m_->ss.d[0][2]), &ig2);
    u1[2] = -ig2;
    v1net_.Step(v1m_->ss, u1);
    vk1_ += dt_ * kInvCk1 * (ipa + ipb - vk1_ * kInvRk1);

    const uint32_t t1 = MISTER_TWEEDY_CYCLES();

    // V2a
    v2_tab_.Eval(vg2 - vk2_, b3_ - vk2_, o);
    const float ip2 = o[0];
    vk2_ += dt_ * kInvCk2 * (ip2 + ig2 - vk2_ * kInvRk2);

    last_vp2_ = b3_ - ip2 * kRp2;
    i_pi_ = i_plates_ = i_screens_ = 0.0f;
    const uint32_t t2 = MISTER_TWEEDY_CYCLES();
    const float out = Power(last_vp2_ - vp20_);
    const uint32_t t3 = MISTER_TWEEDY_CYCLES();

    Supply(ipa + ipb + ip2 + i_pi_, i_screens_, i_plates_);
    cycles[0] += t1 - t0;
    cycles[1] += t2 - t1;
    cycles[2] += t3 - t2;
    cycles[3] += MISTER_TWEEDY_CYCLES() - t3;
    return out;
  }

  float b1() const { return b1_; }
  float b2() const { return b2_; }
  float b3() const { return b3_; }
  float vk1() const { return vk1_; }
  float vk2() const { return vk2_; }
  float vk6() const { return vk6_; }
  float vp20() const { return vp20_; }
  float vppi0() const { return vppi0_; }
  float vkpi0() const { return vkpi0_; }
  float ip6() const { return ip6_[0]; }

  // Cycles spent in V1 + its network, V2a, PI + power, supply (when timed)
  uint32_t cycles[4] = {};

 private:
  static constexpr float kRp1 = dk::kRV1Plate, kRp2 = dk::kRV2aPlate;
  static constexpr float kInvCk1 = 1.0 / dk::kCV1Cathode;
  static constexpr float kInvRk1 = 1.0 / dk::kRV1Cathode;
  static constexpr float kInvCk2 = 1.0 / dk::kCV2aCathode;
  static constexpr float kInvRk2 = 1.0 / dk::kRV2aCathode;
  static constexpr float kInvCk6 = 1.0 / dk::kCPwrCathode;
  static constexpr float kInvRk6 = 1.0 / dk::kRPwrCathode;
  static constexpr float kInvKvb = 1.0 / dk::k6v6gt.kvb;
  static constexpr float kInvCf = 1.0 / dk::kCFilter;

  // V1 idle with both triodes on the shared 820R, at idle B+3
  struct V1Idle {
    float vk, vp, rout, gout;
  };
  static V1Idle V1IdlePoint(const dk::TubeModel& m) {
    constexpr double kB3Idle = 235.0, rp = dk::kRV1Plate;
    auto ip_at = [&m, rp](double vk) {
      return amp::Root(
          [&](double ip) {
            return ip - amp::TriodeIp(m, -vk, kB3Idle - vk - rp * ip);
          },
          0.0, kB3Idle / rp);
    };
    const double vk = amp::Root(
        [&](double v) { return v - 2.0 * dk::kRV1Cathode * ip_at(v); }, 0.0,
        10.0);
    const double ip = ip_at(vk);
    const double vp = kB3Idle - rp * ip;
    const float rout = OutR(m, -vk, vp - vk, rp);
    return {static_cast<float>(vk), static_cast<float>(vp), rout,
            1.0f / rout};
  }

  // Thevenin output resistance of a loaded triode: Rp || rp
  static float OutR(const dk::TubeModel& m, double vgk, double vpk,
                    double rp) {
    const double gp = (amp::TriodeIp(m, vgk, vpk + 0.5) -
                       amp::TriodeIp(m, vgk, vpk - 0.5));
    return static_cast<float>(1.0 / (1.0 / rp + gp));
  }

  // Cathodyne, 6V6 grids, push-pull into the OT
  float Power(float v2a_ac) {
    using namespace amp;
    // Cathodyne
    float upi[2] = {v2a_ac * gout2_,
                    vj_ * static_cast<float>(1.0 / dk::kRPiGrid)};
    const float voc = pinet_.Out(pi_ss_, 0, upi);
    float o[2];
    pi_tab_.Eval(static_cast<float>(voc), b3_, o);
    const float ip = o[0], igp = o[1];
    upi[1] -= igp;
    pinet_.Step(pi_ss_, upi);
    const float ik = ip + igp;
    vj_ = ik * static_cast<float>(dk::kRPiTail);
    i_pi_ += ip;
    last_vppi_ = b3_ - ip * static_cast<float>(dk::kRPiPlate);
    last_vkpi_ = ik * static_cast<float>(dk::kRPiBias + dk::kRPiTail);
    const float src[2] = {last_vppi_ - vppi0_, last_vkpi_ - vkpi0_};

    // 6V6 grids, conduction through the coupling caps
    float vg[2], ig[2];
    for (int k = 0; k < 2; ++k) {
      float u[2] = {src[k] * g_gsrc_[k], 0.0f};
      const float voc6 = gnet_[k].Out(g_ss_[k], 0, u);
      vg[k] = GridSolve(ig_6v6_, static_cast<float>(voc6), vk6_,
                        g_rth_[k], &ig[k]);
      u[1] = -ig[k];
      gnet_[k].Step(g_ss_[k], u);
    }

    // Push-pull pair: plates at B+1 -/+ e, e = half-primary voltage
    const float vsk = fmaxf(b2_ - vk6_, 1.0f);
    const float inv_vsk = 1.0f / vsk;
    float sl;
    const float pw = vsk_ex_.Eval(vsk, &sl);
    const float c = 2.0f * pw * static_cast<float>(1.0 / dk::k6v6gt.kg1);
    const float x1 = (vg[0] - vk6_) * inv_vsk, x2 = (vg[1] - vk6_) * inv_vsk;
    float ch1 = c * h6_.Eval(x1, &sl), ch2 = c * h6_.Eval(x2, &sl);
    const float ic = emis_ * amp::kIc6v6;
    const float k1 = amp::EmissionScale(ch1, ic);
    const float k2 = amp::EmissionScale(ch2, ic);
    ch1 *= k1;
    ch2 *= k2;
    const float is = pw * (k1 * s6_.Eval(x1, &sl) + k2 * s6_.Eval(x2, &sl));

    float us[1] = {0.0f};
    const float e0 =
        kHalfN * static_cast<float>(spknet_->Out(*spkss_, 0, us));
    const float zh = kHalfN * kHalfN * static_cast<float>(spkss_->d[0][0]);
    // The plates couple only through e, and e - e0 - zh (i1(e) - i2(e)) rises
    // with slope >= 1, so a bracketed Newton in e always lands (flyback too)
    float lo = e0 - zh * ch2 * 1.5708f, hi = e0 + zh * ch1 * 1.5708f;
    float e = fminf(fmaxf(e_, lo), hi);
    float i1 = 0.0f, i2 = 0.0f;
    for (int it = 0; it < 12; ++it) {
      float d1, d2;
      i1 = ch1 * atan_.Eval((b1_ - e - vk6_) * kInvKvb, &d1);
      i2 = ch2 * atan_.Eval((b1_ + e - vk6_) * kInvKvb, &d2);
      const float g = e - e0 - zh * (i1 - i2);
      if (fabsf(g) < 1e-3f) break;
      if (g > 0.0f) {
        hi = e;
      } else {
        lo = e;
      }
      const float slope = 1.0f + zh * kInvKvb * (ch1 * d1 + ch2 * d2);
      e -= g / slope;
      if (!(e > lo && e < hi)) e = 0.5f * (lo + hi);
    }
    e_ = e;
    ip6_[0] = i1;
    ip6_[1] = i2;
    us[0] = kHalfN * (i1 - i2);
    const float vterm = static_cast<float>(spknet_->Out(*spkss_, 1, us));
    spknet_->Step(*spkss_, us);

    vk6_ += dt_ * kInvCk6 * (i1 + i2 + is + ig[0] + ig[1] - vk6_ * kInvRk6);
    i_plates_ += i1 + i2;
    i_screens_ += is;
    return vterm;
  }

  // Ripple-free supply: the rectifier as a source whose drop goes with the
  // square root of load current (fits the ngspice sag better than Child's
  // law, since the PT and the conduction angle add their own share)
  void Supply(float i3, float i2, float i1) {
    const float i12 = (b1_ - b2_) * static_cast<float>(1.0 / dk::kRDropScreen);
    const float i23 = (b2_ - b3_) * static_cast<float>(1.0 / dk::kRDropPreamp);
    const float head = fmaxf(vx_ - b1_, 0.0f) / kd_;
    emis_ += heat_k_ * (emis_target_ - emis_);
    const float i_law = head * head;
    const float i_rect = i_law * amp::EmissionScale(i_law, emis_ * ic_rect_);
    i_load1_ = i1 + i12;
    b1_ += dt_ * kInvCf * (i_rect - i_load1_);
    b2_ += dt_ * kInvCf * (i12 - i23 - i2);
    b3_ += dt_ * kInvCf * (i23 - i3);
  }

  void Settle(float seconds) {
    const int n = static_cast<int>(seconds * fs_);
    for (int k = 0; k < n; ++k) Process(0.0f);
  }

  // Idle plate and cathode voltages, subtracted before the coupling caps so
  // the float networks carry only signal
  void CaptureIdle() {
    vp20_ = last_vp2_;
    vppi0_ = last_vppi_;
    vkpi0_ = last_vkpi_;
  }

  float fs_ = 48000.0f, dt_ = 0.0f;

  amp::Table1D<1024> ig_ax7_, ig_6v6_, h6_, s6_;
  amp::Table1D<2048> atan_;
  amp::Table1D<512> vsk_ex_;
  amp::Table2D<512, 16, 1> v1_tab_[amp::kV1Tubes], v2_tab_;
  amp::Table2D<512, 16, 2> pi_tab_;

  amp::Net<amp::kV1Nodes, 5> v1net_;
  amp::V1Matrix v1_own_;
  const amp::V1Matrix* v1m_ = nullptr;
  V1Idle v1_idle_[amp::kV1Tubes];
  float rout2_ = 38e3f, gout2_ = 1.0f / 38e3f;

  amp::Net<2, 1> pinet_;
  amp::NetSs<1, 2, 1> pi_ss_;  // in: V2a side, grid; out: grid
  amp::Net<2, 1> gnet_[2];
  amp::NetSs<1, 2, 1> g_ss_[2];  // in: PI side, grid; out: grid
  float g_rth_[2], g_gsrc_[2];
  amp::Net<amp::kSpkNodes, 5> spknets_[amp::kSpeakers];
  amp::NetSs<5, 1, 2> spk_ss_[amp::kSpeakers];  // in: sec; out: sec, term
  amp::Net<amp::kSpkNodes, 5>* spknet_ = nullptr;
  const amp::NetSs<5, 1, 2>* spkss_ = nullptr;
  amp::Speaker speaker_ = amp::kSpeakers;


  float vk1_ = 0, vk2_ = 0, vk6_ = 0, vj_ = 0;
  float ip6_[2] = {}, e_ = 0.0f;
  float b1_ = 0, b2_ = 0, b3_ = 0, kd_ = 1, i_load1_ = 0;
  float vx_ = static_cast<float>(amp::kVPeak), kd5y3_ = 1;
  float mains_ = 1, heat_m_ = 1, emis_ = 1, emis_target_ = 1, heat_k_ = 0;
  float ic_rect_ = amp::kIc5y3;
  amp::Rectifier rect_ = amp::kRect5y3;
  float last_vp2_ = 0, last_vppi_ = 0, last_vkpi_ = 0;
  float vp20_ = 0, vppi0_ = 0, vkpi0_ = 0;
  float i_pi_ = 0, i_plates_ = 0, i_screens_ = 0;
};

}  // namespace mister_tweedy
