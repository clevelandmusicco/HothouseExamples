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

// TheWhy: a four-transistor fuzz modeled on Electro-Harmonix Big Muff Pi
// circuits as traced by Kit Rae, picked with SWITCH 1. Input stage, two
// diode-clipping stages, passive tone stack, output stage. The circuit model
// and the per-circuit part values live in circuit.h.

#include "circuit.h"
#include "daisysp.h"
#include "hothouse.h"

using clevelandmusicco::Hothouse;
using daisy::AudioHandle;
using daisy::Led;
using daisy::SaiHandle;

Hothouse hw;

Led led_bypass;
bool bypass = true;

// Small blocks keep the callback's CPU bursts above the audio band; at 48
// the 1 kHz burst leaks into the analog path as a whine
constexpr size_t kBlockSize = 4;
constexpr float kFadeStep = 1.0f / 240.0f;  // 5 ms each way at 48 kHz

the_why::Circuit circuit;
float fade = 1.0f;

// Soft ceiling under codec full scale. Every circuit can put out more than
// 1 V with Volume up and a hot input; only those corners reach the knee.
inline float OutputLimit(float x) {
  constexpr float kKnee = 0.8f;
  const float ax = fabsf(x);
  if (ax <= kKnee) return x;
  return copysignf(
      kKnee + (1.0f - kKnee) * tanhf((ax - kKnee) / (1.0f - kKnee)), x);
}

// Audio (log) taper: 10% of the track at half rotation. Exponential rather
// than the two-slope curve real A pots approximate.
inline float LogTaper(float rotation) {
  constexpr float kLn81 = 4.39444915f;  // 81^0.5 = 9, so half rotation is 1/10
  return (expf(kLn81 * rotation) - 1.0f) / 80.0f;
}

const the_why::Variant& SelectedVariant() {
  switch (hw.GetToggleswitchPosition(Hothouse::TOGGLESWITCH_1)) {
    case Hothouse::TOGGLESWITCH_UP:
      return the_why::kV1_Triangle;
    case Hothouse::TOGGLESWITCH_DOWN:
      return the_why::kV2_Violet;
    default:
      return the_why::kV2_RamsHead;
  }
}

the_why::Mids SelectedMids() {
  switch (hw.GetToggleswitchPosition(Hothouse::TOGGLESWITCH_2)) {
    case Hothouse::TOGGLESWITCH_UP:
      return the_why::Mids::kBoosted;
    case Hothouse::TOGGLESWITCH_DOWN:
      return the_why::Mids::kScooped;
    default:
      return the_why::Mids::kFlat;
  }
}

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out,
                   size_t size) {
  hw.ProcessAllControls();

  bypass ^= hw.switches[Hothouse::FOOTSWITCH_2].RisingEdge();

  // Solved in the main loop; switched in once the output is silent
  circuit.Request(SelectedVariant(), SelectedMids());

  if (bypass) {
    // Nothing to hear, so switch without the fade
    if (circuit.SwitchPending()) {
      circuit.Switch();
      fade = 0.0f;
    }
    for (size_t i = 0; i < size; ++i) {
      out[0][i] = out[1][i] = in[0][i];
    }
    return;
  }

  // Original knob order, left to right: Volume, Tone, Sustain
  circuit.SetControls(LogTaper(hw.knobs[Hothouse::KNOB_1].Value()),
                      hw.knobs[Hothouse::KNOB_2].Value(),
                      LogTaper(hw.knobs[Hothouse::KNOB_3].Value()));

  // Fade out, switch, fade back in
  bool switching = circuit.SwitchPending();
  for (size_t i = 0; i < size; ++i) {
    if (switching) {
      fade = fmaxf(fade - kFadeStep, 0.0f);
      if (fade == 0.0f && circuit.SwitchReady()) {
        circuit.Switch();
        switching = false;
      }
    } else if (fade < 1.0f) {
      fade = fminf(fade + kFadeStep, 1.0f);
    }
    out[0][i] = out[1][i] = OutputLimit(fade * circuit.Process(in[0][i]));
  }
}

int main() {
  hw.Init();
  hw.SetAudioBlockSize(kBlockSize);
  hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);
  circuit.Init(hw.AudioSampleRate(), the_why::kV2_Violet,
               the_why::Mids::kScooped);

  led_bypass.Init(hw.seed.GetPin(Hothouse::LED_2), false);

  hw.StartAdc();
  hw.StartAudio(AudioCallback);

  while (true) {
    // Every circuit solve runs here, off the audio thread
    circuit.Update();
    hw.DelayMs(1);

    led_bypass.Set(bypass ? 0.0f : 1.0f);
    led_bypass.Update();

    hw.CheckResetToBootloader();
  }
  return 0;
}
