// The whole 5E3 as one DK system with the real rectifier: every port solved
// together by full Newton, exact tube equations, double. The yardstick the
// firmware's shortcuts get measured against ('dk.py compare').
//
// usage: truth vol_normal vol_bright tone jumper amp hz fs caps
//              settle note release pre node...
//   The note is amp sin(2 pi hz (t - settle)) for settle < t < settle + note,
//   from t = 0 with every cap empty and the transformer at zero, like the
//   ngspice reference. Writes float32 node voltages, one frame per sample,
//   from settle - pre to settle + note + release. Stats go to stderr.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "dk.h"

namespace dk = mister_tweedy::dk;

namespace {

constexpr int kN = 56, kS = 48, kU = 8, kP = 16, kO = 24;
constexpr int kMaxIter = 50;
constexpr double kMaxStep = 50.0;  // volts per Newton step on any port

dk::Circuit circuit;
dk::DkSystem<kS, kU, kP, kO> sys;
dk::DkWorkspace<kN, kS, kU, kP> ws;

// Solves j dv = r in place (r becomes dv) for n <= kP, partial pivoting
bool SolveSmall(double (&j)[kP][kP], double* r, int n) {
  for (int c = 0; c < n; ++c) {
    int piv = c;
    for (int q = c + 1; q < n; ++q) {
      if (std::fabs(j[q][c]) > std::fabs(j[piv][c])) piv = q;
    }
    if (j[piv][c] == 0.0) return false;
    if (piv != c) {
      for (int q = 0; q < n; ++q) std::swap(j[c][q], j[piv][q]);
      std::swap(r[c], r[piv]);
    }
    for (int q = c + 1; q < n; ++q) {
      const double f = j[q][c] / j[c][c];
      if (f == 0.0) continue;
      for (int k = c; k < n; ++k) j[q][k] -= f * j[c][k];
      r[q] -= f * r[c];
    }
  }
  for (int c = n - 1; c >= 0; --c) {
    double s = r[c];
    for (int k = c + 1; k < n; ++k) s -= j[c][k] * r[k];
    r[c] = s / j[c][c];
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 14) {
    std::fprintf(stderr,
                 "usage: truth vol_normal vol_bright tone jumper amp "
                 "hz fs caps settle note release pre node...\n");
    return 1;
  }
  dk::Controls c;
  c.vol_normal = std::atof(argv[1]);
  c.vol_bright = std::atof(argv[2]);
  c.tone = std::atof(argv[3]);
  c.jumper = std::atoi(argv[4]) != 0;
  const double amp = std::atof(argv[5]), hz = std::atof(argv[6]);
  const double fs = std::atof(argv[7]);
  const char* cap_names[] = {"all", "miller", "preamp", "none"};
  dk::TubeCaps caps = dk::TubeCaps::kAll;
  for (int q = 0; q < 4; ++q) {
    if (!std::strcmp(argv[8], cap_names[q])) caps = dk::TubeCaps(q);
  }
  const double settle = std::atof(argv[9]), note = std::atof(argv[10]);
  const double release = std::atof(argv[11]), pre = std::atof(argv[12]);

  dk::Output outs[kO];
  int n_out = 0;
  for (int a = 13; a < argc; ++a) {
    int node = -1;
    for (int q = 1; q < dk::kNodeCount; ++q) {
      if (!std::strcmp(argv[a], dk::kNodeNames[q])) node = q;
    }
    if (node < 0 || n_out == kO) {
      std::fprintf(stderr, "can't output node %s\n", argv[a]);
      return 1;
    }
    outs[n_out++] = {false, uint8_t(node)};
  }
  const dk::StageDef whole = {"truth", dk::kStageAll, {},   0, {},
                              0,       outs,          n_out};
  dk::BuildTweed(c, caps, dk::Load::kP12q, dk::Supply::kRectifier, &circuit);
  if (!dk::BuildDk(circuit, whole, fs, &sys, &ws)) {
    std::fprintf(stderr, "DK build failed\n");
    return 1;
  }

  // Which input each source drives
  int u_gtr = -1, u_pt1 = -1, u_pt2 = -1, nu = 0;
  for (int e = 0; e < circuit.n_elements; ++e) {
    const dk::Element& el = circuit.e[e];
    if (el.kind != dk::Kind::kV) continue;
    if (!std::strcmp(el.name, "Vgtr")) u_gtr = nu;
    if (!std::strcmp(el.name, "Vpt1")) u_pt1 = nu;
    if (!std::strcmp(el.name, "Vpt2")) u_pt2 = nu;
    ++nu;
  }
  const int ns = sys.states, np = sys.ports;
  const double vpk = dk::kPtVrms * std::sqrt(2.0);

  double x[kS] = {}, xn[kS], u[kU] = {}, v[kP] = {}, i[kP], p[kP] = {};
  double jac[kP][kP], di[kP][kP];
  // Port groups: first port and count per tube
  int first[dk::kMaxTubes], count[dk::kMaxTubes], n_tubes = 0;
  for (int q = 0; q < np; ++q) {
    if (q == 0 || sys.port_tube[q] != sys.port_tube[q - 1]) {
      first[n_tubes] = q;
      count[n_tubes++] = dk::PortCount(circuit.t[sys.port_tube[q]]);
    }
  }
  auto currents = [&](const double* vv) {
    for (int q = 0; q < np; ++q) {
      for (int k = 0; k < np; ++k) di[q][k] = 0.0;
    }
    for (int t = 0; t < n_tubes; ++t) {
      double jt[9];
      const int f = first[t], n = count[t];
      dk::TubeCurrents(circuit.t[sys.port_tube[f]], vv + f, i + f, jt);
      for (int a = 0; a < n; ++a) {
        for (int b = 0; b < n; ++b) di[f + a][f + b] = jt[a * n + b];
      }
    }
  };

  // Fills i and di at vv; returns |vv - pp - K i|^2 into res
  auto residual = [&](const double* pp, const double* vv, double* res) {
    currents(vv);
    double sum = 0.0;
    for (int q = 0; q < np; ++q) {
      double s = vv[q] - pp[q];
      for (int k = 0; k < np; ++k) s -= sys.k[q][k] * i[k];
      res[q] = s;
      sum += s * s;
    }
    return sum;
  };

  // Newton with a backtracking line search, from vv's value. Returns the
  // iterations taken, or -1; i is left at the final vv.
  auto newton = [&](const double* pp, double* vv) {
    double res[kP], vt[kP], dv[kP];
    double norm = residual(pp, vv, res);
    for (int it = 0; it < kMaxIter; ++it) {
      double step = 0.0;
      for (int q = 0; q < np; ++q) {
        dv[q] = -res[q];
        for (int k = 0; k < np; ++k) {
          double kd = 0.0;
          for (int m = 0; m < np; ++m) kd += sys.k[q][m] * di[m][k];
          jac[q][k] = (q == k ? 1.0 : 0.0) - kd;
        }
      }
      if (!SolveSmall(jac, dv, np)) return -1;
      bool small = true;
      for (int q = 0; q < np; ++q) {
        step = std::fmax(step, std::fabs(dv[q]));
        if (std::fabs(dv[q]) > 1e-9 * (1.0 + std::fabs(vv[q]))) small = false;
      }
      if (small) {
        for (int q = 0; q < np; ++q) vv[q] += dv[q];
        residual(pp, vv, res);
        return it + 1;
      }
      double alpha = step > kMaxStep ? kMaxStep / step : 1.0;
      double trial = 0.0;
      for (int halvings = 0; halvings <= 20; ++halvings) {
        for (int q = 0; q < np; ++q) vt[q] = vv[q] + alpha * dv[q];
        trial = residual(pp, vt, res);
        if (trial <= (1.0 - 2e-4 * alpha) * norm) break;
        alpha *= 0.5;
      }
      for (int q = 0; q < np; ++q) vv[q] = vt[q];
      norm = trial;
    }
    return -1;
  };

  const long n_start = std::lround((settle - pre) * fs);
  const long n_stop = std::lround((settle + note + release) * fs);
  std::vector<float> frame(n_out);
  long iters = 0, worst_iters = 0, failures = 0, continued = 0;
  int worst_substeps = 1;
  double p_prev[kP] = {}, v_prev[kP], pp[kP];
  for (long n = 0; n <= n_stop; ++n) {
    const double t = n / fs;
    // The reference's source writes 2 pi as 6.2831853
    u[u_gtr] = t > settle && t < settle + note
                   ? amp * std::sin(6.2831853 * hz * (t - settle))
                   : 0.0;
    u[u_pt1] = vpk * std::sin(2.0 * M_PI * 60.0 * t);
    u[u_pt2] = -u[u_pt1];
    for (int q = 0; q < np; ++q) {
      double s = 0.0;
      for (int k = 0; k < ns; ++k) s += sys.dx[q][k] * x[k];
      for (int k = 0; k < nu; ++k) s += sys.du[q][k] * u[k];
      p[q] = s;
    }
    // When Newton can't get there from the last sample's ports (the OT
    // flyback moves a plate hundreds of volts), walk p there in substeps
    std::memcpy(v_prev, v, sizeof(double) * np);
    int it = newton(p, v);
    for (int sub = 2; it < 0 && sub <= 1024; sub *= 2) {
      std::memcpy(v, v_prev, sizeof(double) * np);
      it = 0;
      for (int s = 1; s <= sub && it >= 0; ++s) {
        for (int q = 0; q < np; ++q) {
          pp[q] = p_prev[q] + (p[q] - p_prev[q]) * s / sub;
        }
        const int r = newton(pp, v);
        it = r < 0 ? -1 : it + r;
      }
      if (it >= 0) {
        ++continued;
        if (sub > worst_substeps) worst_substeps = sub;
      }
    }
    std::memcpy(p_prev, p, sizeof(double) * np);
    if (it < 0) {
      ++failures;
      it = kMaxIter;
    }
    iters += it;
    if (it > worst_iters) worst_iters = it;
    if (n >= n_start) {
      for (int o = 0; o < n_out; ++o) {
        double s = 0.0;
        for (int k = 0; k < ns; ++k) s += sys.ex[o][k] * x[k];
        for (int k = 0; k < nu; ++k) s += sys.eu[o][k] * u[k];
        for (int k = 0; k < np; ++k) s += sys.ei[o][k] * i[k];
        frame[o] = float(s);
      }
      std::fwrite(frame.data(), sizeof(float), n_out, stdout);
    }
    for (int q = 0; q < ns; ++q) {
      double s = 0.0;
      for (int k = 0; k < ns; ++k) s += sys.a[q][k] * x[k];
      for (int k = 0; k < nu; ++k) s += sys.b[q][k] * u[k];
      for (int k = 0; k < np; ++k) s += sys.c[q][k] * i[k];
      xn[q] = s;
    }
    std::memcpy(x, xn, sizeof(double) * ns);
  }
  std::fprintf(stderr,
               "samples %ld iterations mean %.2f worst %ld "
               "continued %ld (substeps up to %d) failures %ld\n",
               n_stop + 1, double(iters) / (n_stop + 1), worst_iters, continued,
               worst_substeps, failures);
  return 0;
}
