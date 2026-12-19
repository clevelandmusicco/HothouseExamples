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

#include <cmath>
#include <cstddef>

// 2x up/down sampling with a half-band FIR (Blackman-windowed sinc) of
// 2 * kSideTaps - 1 taps. Every other tap is zero except the 0.5 center, so
// each direction costs kSideTaps MACs per base-rate sample. Above 0.4 of
// the 2x rate, 24 side taps reject 88 dB and 12 reject 76 dB. Up + down
// delays the signal by kSideTaps - 1 base-rate samples.
template <size_t kSideTaps>
class Halfband2x {
 public:
  static_assert(kSideTaps % 4 == 0, "Dot() sums four taps at a time");

  void Init() {
    constexpr int kLen = 2 * kSideTaps - 1;
    constexpr int kCenter = kLen / 2;
    float sum = 0.0f;
    for (size_t i = 0; i < kSideTaps; ++i) {
      const int n = 2 * static_cast<int>(i);
      const float t = 0.5f * static_cast<float>(n - kCenter);
      const float sinc = sinf(kPi * t) / (kPi * t);
      const float phase = 2.0f * kPi * n / (kLen - 1);
      const float window = 0.42f - 0.5f * cosf(phase) + 0.08f * cosf(2 * phase);
      coef_[i] = sinc * window;
      sum += coef_[i];
    }
    // Side taps sum to 0.5 so DC gain is exactly 1 with the 0.5 center tap
    for (size_t i = 0; i < kSideTaps; ++i) coef_[i] *= 0.5f / sum;
    Reset();
  }

  // Clears history only; cheap enough for the audio thread
  void Reset() {
    for (size_t i = 0; i < 2 * kSideTaps; ++i) {
      up_x_[i] = down_a_[i] = down_b_[i] = 0.0f;
    }
    up_pos_ = down_pos_ = 0;
  }

  // One base-rate sample in, two 2x-rate samples out (out[0] first).
  void Up(float x, float out[2]) {
    Advance(up_pos_);
    Store(up_x_, up_pos_, x);
    out[0] = 2.0f * Dot(up_x_ + up_pos_);
    out[1] = up_x_[up_pos_ + kSideTaps / 2 - 1];
  }

  // Two 2x-rate samples in (in[0] first), one base-rate sample out.
  float Down(const float in[2]) {
    Advance(down_pos_);
    Store(down_a_, down_pos_, in[0]);
    Store(down_b_, down_pos_, in[1]);
    return Dot(down_a_ + down_pos_) + 0.5f * down_b_[down_pos_ + kSideTaps / 2];
  }

 private:
  static constexpr float kPi = 3.14159265358979f;

  // Newest sample at buf[pos], history runs forward to buf[pos + kSideTaps-1].
  // Written twice so reads never wrap.
  static void Advance(size_t& pos) {
    pos = (pos == 0) ? kSideTaps - 1 : pos - 1;
  }

  static void Store(float* buf, size_t pos, float x) {
    buf[pos] = buf[pos + kSideTaps] = x;
  }

  // Four partial sums so the FMAs don't wait on each other
  float Dot(const float* hist) const {
    float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
#pragma GCC unroll 6
    for (size_t i = 0; i < kSideTaps; i += 4) {
      a0 += coef_[i] * hist[i];
      a1 += coef_[i + 1] * hist[i + 1];
      a2 += coef_[i + 2] * hist[i + 2];
      a3 += coef_[i + 3] * hist[i + 3];
    }
    return (a0 + a1) + (a2 + a3);
  }

  float coef_[kSideTaps];
  float up_x_[2 * kSideTaps];
  float down_a_[2 * kSideTaps];
  float down_b_[2 * kSideTaps];
  size_t up_pos_ = 0;
  size_t down_pos_ = 0;
};
