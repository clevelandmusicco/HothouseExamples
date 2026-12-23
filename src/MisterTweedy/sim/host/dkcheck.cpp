// Prints ../../dk.h's part values and DK matrices for 'dk.py check'.
// usage: dkcheck parts
//        dkcheck tubes < lines: model v0 [v1 [v2]], prints currents, Jacobian
//        dkcheck < cases, one per line:
//          vol_normal vol_bright tone jumper fs caps load supply stage
//          caps: all|miller|preamp|none, load: p12q|r8, supply: dc|rectifier,
//          stage: v1|v2a|pi|power|supply|whole|whole_held
#include <cstdio>
#include <cstring>

#include "dk.h"

namespace dk = mister_tweedy::dk;

namespace {

struct Named {
  const char* name;
  double value;
};

// Keys as sim/tweedsim.py names them
const Named kParts[] = {
    {"r_input", dk::kRInput},
    {"r_stop", dk::kRStop},
    {"r_v1_plate", dk::kRV1Plate},
    {"r_v1_cathode", dk::kRV1Cathode},
    {"c_v1_cathode", dk::kCV1Cathode},
    {"c_v1_couple", dk::kCV1Couple},
    {"r_volume", dk::kRVolume},
    {"c_bright", dk::kCBright},
    {"r_tone", dk::kRTone},
    {"c_tone", dk::kCTone},
    {"r_v2a_plate", dk::kRV2aPlate},
    {"r_v2a_cathode", dk::kRV2aCathode},
    {"c_v2a_cathode", dk::kCV2aCathode},
    {"c_v2a_couple", dk::kCV2aCouple},
    {"r_pi_grid", dk::kRPiGrid},
    {"r_pi_plate", dk::kRPiPlate},
    {"r_pi_bias", dk::kRPiBias},
    {"r_pi_tail", dk::kRPiTail},
    {"c_pi_couple", dk::kCPiCouple},
    {"r_pwr_grid", dk::kRPwrGrid},
    {"r_pwr_stop", dk::kRPwrStop},
    {"r_pwr_cathode", dk::kRPwrCathode},
    {"c_pwr_cathode", dk::kCPwrCathode},
    {"c_filter", dk::kCFilter},
    {"r_drop_screen", dk::kRDropScreen},
    {"r_drop_preamp", dk::kRDropPreamp},
    {"ot_z_primary", dk::kOtZPrimary},
    {"ot_z_secondary", dk::kOtZSecondary},
    {"pt_vrms", dk::kPtVrms},
    {"pt_r", dk::kPtR},
    {"ot_l_primary", dk::kOtLPrimary},
    {"ot_k", dk::kOtK},
    {"ot_r_half", dk::kOtRHalf},
    {"ot_r_secondary", dk::kOtRSecondary},
    {"ot_c_plate", dk::kOtCPlate},
    {"BP1_IDLE", dk::kBp1Idle},
    {"DIODE_IS", dk::kDiodeIs},
    {"DIODE_RS", dk::kDiodeRs},
    {"VT", dk::kVt},
};

void PrintTube(const char* name, const dk::TubeModel& m, bool pentode) {
  std::printf(
      "model %s mu %.17g ex %.17g kg1 %.17g kp %.17g kvb %.17g "
      "rgi %.17g ccg %.17g %s %.17g ccp %.17g",
      name, m.mu, m.ex, m.kg1, m.kp, m.kvb, m.rgi, m.ccg,
      pentode ? "cpg1" : "cgp", m.cgp, m.ccp);
  if (pentode) std::printf(" kg2 %.17g", m.kg2);
  std::printf("\n");
}

void PrintParts() {
  for (const Named& p : kParts) std::printf("part %s %.17g\n", p.name, p.value);
  PrintTube("12AX7", dk::k12ax7, false);
  PrintTube("12AY7", dk::k12ay7, false);
  PrintTube("5751", dk::k5751, false);
  PrintTube("6V6GT", dk::k6v6gt, true);
  const dk::SpeakerModel& s = dk::kP12q8;
  std::printf(
      "model P12Q8 re %.17g le1 %.17g le2 %.17g r2 %.17g res %.17g fs %.17g "
      "qes %.17g\n",
      s.re, s.le1, s.le2, s.r2, s.res, s.fs, s.qes);
  std::printf("model RECT5Y3 kc %.17g\n", dk::kRect5y3Kc);
  std::printf("model RECTGZ34 kc %.17g\n", dk::kRectGz34Kc);
}

int Tubes() {
  const dk::Tube tubes[] = {
      {dk::TubeType::kTriode, &dk::k12ax7, 0, 0, 0, 0, false, 0, "12AX7"},
      {dk::TubeType::kTriode, &dk::k12ay7, 0, 0, 0, 0, false, 0, "12AY7"},
      {dk::TubeType::kPentode, &dk::k6v6gt, 0, 0, 0, 0, false, 0, "6V6GT"},
      {dk::TubeType::kRectifier, nullptr, 0, 0, 0, 0, false, 0, "RECT5Y3"},
  };
  char line[256], model[16];
  double v[3] = {}, i[3], jac[9];
  while (std::fgets(line, sizeof(line), stdin)) {
    if (std::sscanf(line, "%15s %lf %lf %lf", model, &v[0], &v[1], &v[2]) < 2) {
      return 1;
    }
    const dk::Tube* t = nullptr;
    for (const dk::Tube& x : tubes) {
      if (!std::strcmp(x.name, model)) t = &x;
    }
    if (!t) return 1;
    dk::TubeCurrents(*t, v, i, jac);
    const int n = dk::PortCount(*t);
    for (int r = 0; r < n; ++r) std::printf("%.17g ", i[r]);
    for (int r = 0; r < n * n; ++r) std::printf(" %.17g", jac[r]);
    std::printf("\n");
  }
  return 0;
}

constexpr int kN = 48, kS = 40, kU = 8, kP = 16, kO = 8;
dk::Circuit circuit;
dk::DkSystem<kS, kU, kP, kO> sys;
dk::DkWorkspace<kN, kS, kU, kP> ws;

template <int kRows, int kCols>
void PrintMatrix(const char* name, const double (&m)[kRows][kCols], int rows,
                 int cols) {
  std::printf("mat %s %d %d", name, rows, cols);
  for (int r = 0; r < rows; ++r) {
    for (int c = 0; c < cols; ++c) std::printf(" %.17g", m[r][c]);
  }
  std::printf("\n");
}

const dk::StageDef* FindStage(const char* name) {
  for (const dk::StageDef& st : dk::kStages) {
    if (!std::strcmp(st.name, name)) return &st;
  }
  if (!std::strcmp(name, dk::kWholeAmp.name)) return &dk::kWholeAmp;
  if (!std::strcmp(name, dk::kWholeAmpHeld.name)) return &dk::kWholeAmpHeld;
  return nullptr;
}

bool RunCase(const char* line) {
  dk::Controls c;
  int jumper;
  double fs;
  char caps_s[16], load_s[16], supply_s[16], stage_s[16];
  if (std::sscanf(line, "%lf %lf %lf %d %lf %15s %15s %15s %15s", &c.vol_normal,
                  &c.vol_bright, &c.tone, &jumper, &fs, caps_s, load_s,
                  supply_s, stage_s) != 9) {
    return false;
  }
  c.jumper = jumper != 0;
  const char* cap_names[] = {"all", "miller", "preamp", "none"};
  dk::TubeCaps caps = dk::TubeCaps::kAll;
  for (int j = 0; j < 4; ++j) {
    if (!std::strcmp(caps_s, cap_names[j])) caps = dk::TubeCaps(j);
  }
  const dk::Load load =
      std::strcmp(load_s, "r8") ? dk::Load::kP12q : dk::Load::kR8;
  const dk::StageDef* st = FindStage(stage_s);
  if (!st) return false;
  const dk::Supply supply = std::strcmp(supply_s, "rectifier")
                                ? dk::Supply::kFixed
                                : dk::Supply::kRectifier;
  dk::BuildTweed(c, caps, load, supply, &circuit);
  std::printf("case %s", line);
  if (!dk::BuildDk(circuit, *st, fs, &sys, &ws)) {
    std::printf("failed\n");
    return true;
  }
  std::printf("unknowns %d\nstates", sys.unknowns);
  for (int s = 0; s < sys.states; ++s) {
    const dk::Element& e = circuit.e[sys.state_elem[s]];
    std::printf(" %s%s", e.name, e.suffix);
  }
  std::printf("\ninputs");
  for (int j = 0; j < circuit.n_elements; ++j) {
    const dk::Element& e = circuit.e[j];
    if (e.kind == dk::Kind::kV && (e.stages & st->mask)) {
      std::printf(" %s", e.name);
    }
  }
  for (int j = 0; j < st->n_drive; ++j) {
    std::printf(" Vdrv_%s", dk::kNodeNames[st->drive[j]]);
  }
  for (int j = 0; j < st->n_inject; ++j) {
    std::printf(" inj_%s", dk::kNodeNames[st->inject[j]]);
  }
  std::printf("\nports");
  for (int q = 0; q < sys.ports; ++q) {
    std::printf(" %s.%c", circuit.t[sys.port_tube[q]].name, sys.port_kind[q]);
  }
  std::printf("\n");
  const int ns = sys.states, nu = sys.inputs, np = sys.ports, no = sys.outputs;
  PrintMatrix("A", sys.a, ns, ns);
  PrintMatrix("B", sys.b, ns, nu);
  PrintMatrix("C", sys.c, ns, np);
  PrintMatrix("Dx", sys.dx, np, ns);
  PrintMatrix("Du", sys.du, np, nu);
  PrintMatrix("K", sys.k, np, np);
  PrintMatrix("Ex", sys.ex, no, ns);
  PrintMatrix("Eu", sys.eu, no, nu);
  PrintMatrix("Ei", sys.ei, no, np);
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && !std::strcmp(argv[1], "parts")) {
    PrintParts();
    return 0;
  }
  if (argc > 1 && !std::strcmp(argv[1], "tubes")) return Tubes();
  char line[256];
  while (std::fgets(line, sizeof(line), stdin)) {
    if (!RunCase(line)) {
      std::fprintf(stderr, "bad case: %s", line);
      return 1;
    }
  }
  return 0;
}
