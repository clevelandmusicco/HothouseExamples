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

// A stock Fender 5E3 Deluxe, guitar jack to speaker terminals, for the FX
// return of a clean amp: Bright, Normal or jumpered inputs, 12AY7 input
// pair with the shared cathode (or a 12AX7 or 5751 swap), the interactive
// volumes and tone, 12AX7 gain stage, cathodyne, cathode-biased 6V6 pair
// into the output transformer and a choice of speaker loads, 5Y3 (or GZ34)
// sag on every B+, from any wall voltage. A low cut in front tightens it up.
// No speaker cone or cab: that's the real speaker's job.

#include "daisy_seed.h"
#include "hothouse.h"

#ifdef MISTER_TWEEDY_DIAG
#define MISTER_TWEEDY_CYCLES() (DWT->CYCCNT)
#endif
#include "tweed_amp.h"

using clevelandmusicco::Hothouse;
using daisy::AudioHandle;
using daisy::Led;
using daisy::SaiHandle;
using mister_tweedy::Amp;
using mister_tweedy::amp::Controls;
using mister_tweedy::amp::V1Matrix;

namespace {

constexpr size_t kBlockSize = 4;
// Full scale per speaker volt where K4's audio taper reaches 1: a cranked
// amp's 99th-percentile peak (~20 V) lands at 0.7, under the limiter knee
constexpr float kOutRef = 0.035f;
// Past noon K4 climbs a further 12 dB, so clean settings can reach full scale
constexpr double kOutBoostLn = 1.3815511;  // ln(10^(12/20))
constexpr float kKnobHysteresis = 0.003f;
// KNOB 5 wall voltage: 94 to 140 V, noon the nominal 117 V
constexpr float kMainsMin = 0.8f, kMainsSpan = 0.4f;
// KNOB 6 tight, an EQ pedal's low cut in front of the amp: off fully down,
// then a 12 dB/oct Butterworth high-pass from 20 Hz to 200 Hz
constexpr float kLowCutOff = 0.02f, kLowCutMin = 20.0f;
// A V1 swap shifts B+3 and rings through the coupling caps for ~100 ms; a
// speaker swap restarts the speaker from rest and settles in ~25 ms
constexpr size_t kTubeMuteBlocks = 48000 / 10 / kBlockSize;
constexpr size_t kSpeakerMuteBlocks = 48000 * 3 / 100 / kBlockSize;

Hothouse hw;
Amp amp;

// The callback runs one V1 matrix while the main loop builds the other
V1Matrix v1_buf[2];
int v1_active = 0;
volatile bool v1_pending = false;

Led led_bypass, led_rect;
bool bypass = true;
float level = 0.0f;
size_t swap_mute = 0;

#ifdef MISTER_TWEEDY_DIAG
daisy::CpuLoadMeter cpu;
// Glitch counters since boot. A block that runs past its period, or starts
// late, is one the codec already played: that's an audible gremlin.
uint32_t block_cycles = 0;
uint32_t last_start = 0;
volatile uint32_t n_over = 0;
volatile uint32_t n_late = 0;
volatile uint32_t n_near = 0;
#endif

// Linear trapezoidal SVF (Simper/Cytomic). daisysp::Svf's float sinf/powf
// cost ~3.6 KB of flash this build doesn't have
class LowCut {
 public:
  void SetFreq(double hz, double fs) {
    // tan(x) by series: x <= 0.013 here, so it's exact to ~1e-12
    const double x = M_PI * hz / fs, x2 = x * x;
    const double g = x * (1.0 + x2 * (1.0 / 3.0 + x2 * (2.0 / 15.0)));
    a1_ = static_cast<float>(1.0 / (1.0 + g * (g + kK)));
    a2_ = static_cast<float>(g) * a1_;
    a3_ = static_cast<float>(g) * a2_;
  }
  float Process(float x) {
    const float v3 = x - ic2_;
    const float v1 = a1_ * ic1_ + a2_ * v3;
    const float v2 = ic2_ + a2_ * ic1_ + a3_ * v3;
    ic1_ = 2.0f * v1 - ic1_;
    ic2_ = 2.0f * v2 - ic2_;
    return x - static_cast<float>(kK) * v1 - v2;
  }

 private:
  static constexpr double kK = 1.41421356;  // 1 / Q
  float a1_ = 1.0f, a2_ = 0.0f, a3_ = 0.0f, ic1_ = 0.0f, ic2_ = 0.0f;
};

LowCut low_cut;
float low_cut_knob = -1.0f;
float out_knob = -1.0f, out_gain = 0.0f;

// KNOB 4: the audio taper up to noon, then an extra 0 to 12 dB on top
float OutputGain(float k4) {
  double g = kOutRef * mister_tweedy::amp::Taper(k4);
  if (k4 > 0.5f) g *= std::exp(kOutBoostLn * (2.0 * k4 - 1.0));
  return static_cast<float>(g);
}

// Peak-safe ceiling for the line output: linear to 0.8, tanh knee above
inline float OutputLimit(float x) {
  constexpr float kKnee = 0.8f;
  const float ax = fabsf(x);
  if (ax <= kKnee) return x;
  return copysignf(
      kKnee + (1.0f - kKnee) * tanhf((ax - kKnee) / (1.0f - kKnee)), x);
}

mister_tweedy::amp::Speaker ReadSpeaker() {
  switch (hw.GetToggleswitchPosition(Hothouse::TOGGLESWITCH_3)) {
    case Hothouse::TOGGLESWITCH_UP:
      return mister_tweedy::amp::kSpk2x12P12q;
    case Hothouse::TOGGLESWITCH_DOWN:
      return mister_tweedy::amp::kSpkBlue;
    default:
      return mister_tweedy::amp::kSpkP12q;
  }
}

Controls ReadControls() {
  Controls c;
  c.vol_normal = hw.knobs[Hothouse::KNOB_1].Value();
  c.vol_bright = hw.knobs[Hothouse::KNOB_2].Value();
  c.tone = hw.knobs[Hothouse::KNOB_3].Value();
  switch (hw.GetToggleswitchPosition(Hothouse::TOGGLESWITCH_1)) {
    case Hothouse::TOGGLESWITCH_UP:
      c.input = mister_tweedy::amp::kInJumpered;
      break;
    case Hothouse::TOGGLESWITCH_DOWN:
      c.input = mister_tweedy::amp::kInNormal;
      break;
    default:
      c.input = mister_tweedy::amp::kInBright;
  }
  switch (hw.GetToggleswitchPosition(Hothouse::TOGGLESWITCH_2)) {
    case Hothouse::TOGGLESWITCH_UP:
      c.tube = mister_tweedy::amp::kV1_12ax7;
      break;
    case Hothouse::TOGGLESWITCH_DOWN:
      c.tube = mister_tweedy::amp::kV1_5751;
      break;
    default:
      c.tube = mister_tweedy::amp::kV1_12ay7;
  }
  c.speaker = ReadSpeaker();
  return c;
}

bool Moved(const Controls& a, const Controls& b) {
  return fabsf(a.vol_normal - b.vol_normal) > kKnobHysteresis ||
         fabsf(a.vol_bright - b.vol_bright) > kKnobHysteresis ||
         fabsf(a.tone - b.tone) > kKnobHysteresis || a.input != b.input ||
         a.tube != b.tube;
}

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out,
                   size_t size) {
#ifdef MISTER_TWEEDY_DIAG
  const uint32_t start = DWT->CYCCNT;
  if (last_start != 0 && start - last_start > block_cycles + block_cycles / 4)
    ++n_late;
  last_start = start;
  cpu.OnBlockStart();
#endif
  hw.ProcessAllControls();
  bypass ^= hw.switches[Hothouse::FOOTSWITCH_2].RisingEdge();
  // No mute: playing, the rails slide over in ~50 ms without a spike
  if (hw.switches[Hothouse::FOOTSWITCH_1].RisingEdge()) {
    amp.SetRectifier(amp.rectifier() == mister_tweedy::amp::kRect5y3
                         ? mister_tweedy::amp::kRectGz34
                         : mister_tweedy::amp::kRect5y3);
  }
  amp.SetMains(kMainsMin +
               kMainsSpan * hw.knobs[Hothouse::KNOB_5].Value());

  if (v1_pending) {
    if (v1_buf[v1_active].tube != v1_buf[v1_active ^ 1].tube) {
      swap_mute = kTubeMuteBlocks;
      level = 0.0f;
    }
    v1_active ^= 1;
    amp.SetV1(&v1_buf[v1_active]);
    v1_pending = false;
  }

  const mister_tweedy::amp::Speaker speaker = ReadSpeaker();
  if (speaker != amp.speaker()) {
    amp.SetSpeaker(speaker);
    if (swap_mute < kSpeakerMuteBlocks) swap_mute = kSpeakerMuteBlocks;
    level = 0.0f;
  }

  const float k4 = hw.knobs[Hothouse::KNOB_4].Value();
  if (fabsf(k4 - out_knob) > kKnobHysteresis) {
    out_knob = k4;
    out_gain = OutputGain(k4);
  }
  float target = out_gain * mister_tweedy::amp::SpeakerTrim(amp.speaker());
  if (swap_mute > 0) {
    --swap_mute;
    target = 0.0f;
  }
  // The filter always runs, so switching it in at 20 Hz doesn't click
  const float k6 = hw.knobs[Hothouse::KNOB_6].Value();
  if (fabsf(k6 - low_cut_knob) > kKnobHysteresis) {
    low_cut_knob = k6;
    low_cut.SetFreq(kLowCutMin * std::pow(10.0, fmaxf(k6 - kLowCutOff, 0.0f) /
                                                    (1.0f - kLowCutOff)),
                    48000.0);
  }
  const bool cut = low_cut_knob > kLowCutOff;
  for (size_t i = 0; i < size; ++i) {
    const float hp = low_cut.Process(in[0][i]);
    const float x = cut ? hp : in[0][i];
    // The amp always runs, so bypass toggles without a cold-start thump
    const float spk = amp.Process(x);
    level += 0.002f * (target - level);
    out[0][i] = out[1][i] = bypass ? in[0][i] : OutputLimit(spk * level);
  }
#ifdef MISTER_TWEEDY_DIAG
  cpu.OnBlockEnd();
  const uint32_t took = DWT->CYCCNT - start;
  if (took > block_cycles) ++n_over;
  if (took > block_cycles - block_cycles / 5) ++n_near;
#endif
}

}  // namespace

int main() {
  hw.Init();
  hw.SetAudioBlockSize(kBlockSize);
  hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);
  led_bypass.Init(hw.seed.GetPin(Hothouse::LED_2), false);
  led_rect.Init(hw.seed.GetPin(Hothouse::LED_1), false);
#ifdef MISTER_TWEEDY_DIAG
  hw.seed.StartLog(false);
#endif

  hw.StartAdc();
  hw.DelayMs(50);
  hw.ProcessAllControls();
  Controls built = ReadControls();

  // Builds tables and warms the amp up to idle: a few seconds
  amp.Init(hw.AudioSampleRate(), built);
  amp.BuildV1(built, &v1_buf[0]);
  amp.SetV1(&v1_buf[0]);

#ifdef MISTER_TWEEDY_DIAG
  cpu.Init(hw.AudioSampleRate(), kBlockSize);
  block_cycles = static_cast<uint32_t>(
      static_cast<float>(SystemCoreClock) * kBlockSize / hw.AudioSampleRate());
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  uint32_t last_print = daisy::System::GetNow();
#endif
  hw.StartAudio(AudioCallback);

  while (true) {
    hw.DelayMs(10);

    const Controls c = ReadControls();
    if (!v1_pending && Moved(c, built)) {
      amp.BuildV1(c, &v1_buf[v1_active ^ 1]);
      built = c;
      v1_pending = true;
    }

    led_bypass.Set(bypass ? 0.0f : 1.0f);
    led_bypass.Update();
    led_rect.Set(amp.rectifier() == mister_tweedy::amp::kRectGz34 ? 1.0f
                                                                  : 0.0f);
    led_rect.Update();

#ifdef MISTER_TWEEDY_DIAG
    const uint32_t now = daisy::System::GetNow();
    if (now - last_print >= 2000) {
      last_print = now;
      // Cycles per sample by section; over/late/near count from boot
      uint32_t cyc[4];
      for (int k = 0; k < 4; ++k) {
        cyc[k] = amp.cycles[k] / 96000;
        amp.cycles[k] = 0;
      }
      hw.seed.PrintLine("CPU avg %d%% max %d%% | over %lu late %lu near %lu | "
                        "cyc/sample V1 %lu V2a %lu PI+power %lu supply %lu",
                        static_cast<int>(cpu.GetAvgCpuLoad() * 100.0f),
                        static_cast<int>(cpu.GetMaxCpuLoad() * 100.0f),
                        n_over, n_late, n_near, cyc[0], cyc[1], cyc[2],
                        cyc[3]);
      cpu.Reset();
    }
#endif

    hw.CheckResetToBootloader();
  }
  return 0;
}
