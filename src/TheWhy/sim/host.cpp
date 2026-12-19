// Runs the_why::Circuit on a PC for comparison against ngspice.
// usage: host <variant> <volume> <tone> <sustain> [field=value ...]
//   mids=boosted|flat|scooped sets the MIDS switch (default scooped)
//   stdin: float32 volts at 48 kHz, stdout: float32 volts
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "../circuit.h"

using the_why::Variant;

// Same order as the fields of Variant
const char* kFields[] = {
    "input_hp_hz",
    "q4_gain",
    "q4_lp_hz",
    "q4_headroom",
    "q4_floor",
    "q4_curve",
    "q4_load_r",
    "r13",
    "r9",
    "c10",
    "r2",
    "r14",
    "r22",
    "q4_ic",
    "c4",
    "r23",
    "c5",
    "r19",
    "r20",
    "r21",
    "r18",
    "r17",
    "c12",
    "c6",
    "q3_ic",
    "c13",
    "r12",
    "r16",
    "r10",
    "r11",
    "r15",
    "c11",
    "c7",
    "q2_ic",
    "r8",
    "c8",
    "c9",
    "r5",
    "c3",
    "r7",
    "r3",
    "r4",
    "q1_ic",
    "hfe",
    "q1_gain",
    "q1_headroom",
    "q1_floor",
    "output_hp_hz",
    "output_trim"};
constexpr size_t kNumFields = sizeof(kFields) / sizeof(kFields[0]);
static_assert(sizeof(Variant) == kNumFields * sizeof(float),
              "kFields is out of step with Variant");

int main(int argc, char** argv) {
  if (argc < 5) {
    fprintf(stderr, "usage: host <variant> <vol> <tone> <sus> [k=v ...]\n");
    return 1;
  }
  Variant v;
  const std::string name = argv[1];
  if (name == "v2_rams_head") {
    v = the_why::kV2_RamsHead;
  } else if (name == "v2_violet") {
    v = the_why::kV2_Violet;
  } else if (name == "v1_triangle") {
    v = the_why::kV1_Triangle;
  } else {
    fprintf(stderr, "unknown variant %s\n", argv[1]);
    return 1;
  }
  float* f = reinterpret_cast<float*>(&v);
  the_why::Mids mids = the_why::Mids::kScooped;
  for (int i = 5; i < argc; ++i) {
    const char* eq = strchr(argv[i], '=');
    if (eq && strncmp(argv[i], "mids=", 5) == 0) {
      const std::string m = eq + 1;
      if (m == "boosted") {
        mids = the_why::Mids::kBoosted;
      } else if (m == "flat") {
        mids = the_why::Mids::kFlat;
      } else if (m != "scooped") {
        fprintf(stderr, "bad mids %s\n", eq + 1);
        return 1;
      }
      continue;
    }
    size_t k = 0;
    while (k < kNumFields &&
           (!eq || strncmp(kFields[k], argv[i], eq - argv[i]) != 0 ||
            kFields[k][eq - argv[i]] != '\0')) {
      ++k;
    }
    if (k == kNumFields) {
      fprintf(stderr, "bad override %s\n", argv[i]);
      return 1;
    }
    f[k] = static_cast<float>(atof(eq + 1));
  }

  const float vol = atof(argv[2]), tone = atof(argv[3]), sus = atof(argv[4]);
  the_why::Circuit c;
  c.SetControls(vol, tone, sus);  // so Init solves at these positions
  c.Init(48000.0f, v, mids);
  float x;
  while (fread(&x, sizeof(x), 1, stdin) == 1) {
    const float y = c.Process(x);
    fwrite(&y, sizeof(y), 1, stdout);
  }
  return 0;
}
