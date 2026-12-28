// SPDX-License-Identifier: GPL-2.0-only
// 27 MS/s -> 22.4 MS/s (112/135), polyphase windowed sinc. The video is 18.9 MHz wide, so the filter may roll off from 9.5 to 12.9 MHz: 32 taps do.
#pragma once
#include <cmath>
#include <complex>
#include <vector>
#include "fast.h"
struct Resamp {
  static constexpr int UP = 112, DN = 135, T = 32; float h[UP][T], h2[UP][2 * T];   // h2: every tap twice, for interleaved I and Q
  typedef float v4 __attribute__((vector_size(16), aligned(4)));
  Resamp() {
    auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= x * x / (4. * k * k); s += t; } return s; };
    for (int p = 0; p < UP; p++) { double s = 0; for (int k = 0; k < T; k++) { const double x = k - (T / 2 - 1) - double(p) / UP, w = x / (T / 2.), fc = 22.4 / 27, a = M_PI * x * fc;
        h[p][k] = float((std::abs(a) < 1e-9 ? 1 : std::sin(a) / a) * (std::abs(w) < 1 ? i0(5 * std::sqrt(1 - w * w)) / i0(5) : 0)); s += h[p][k]; } for (int k = 0; k < T; k++) { h[p][k] /= float(s); h2[p][2 * k] = h2[p][2 * k + 1] = h[p][k]; } }
  }
  // Output samples [o0, o0 + m) of the whole input; outside it the input is 0.
  void run(const std::vector<avrx::ci16> &ix, int64_t o0, int m, std::complex<float> *out) const {
    static thread_local std::vector<float> w; const int64_t n = int64_t(ix.size()), i0 = std::max<int64_t>(0, std::min(n, o0 * DN / UP - T)), i1 = std::max(i0, std::min(n, (o0 + m) * DN / UP + T + 2)); w.assign(size_t(i1 - i0) * 2 + 16, 0.f);
    for (int64_t i = i0; i < i1; i++) { w[size_t(i - i0) * 2] = ix[size_t(i)].re; w[size_t(i - i0) * 2 + 1] = ix[size_t(i)].im; } const float *f = w.data() - 2 * i0;
    for (int j = 0; j < m; j++) { const int64_t u = (o0 + j) * DN, i = (u >= 0 ? u : u - UP + 1) / UP, a = i - (T / 2 - 1); const float *c = h[u - i * UP]; float r = 0, q = 0;
      if (a >= 0 && a + T <= n) { const v4 *p = reinterpret_cast<const v4 *>(f + 2 * a), *w = reinterpret_cast<const v4 *>(h2[u - i * UP]); v4 s0 = p[0] * w[0], s1 = p[1] * w[1]; for (int k = 2; k < T / 2; k += 2) { s0 += p[k] * w[k]; s1 += p[k + 1] * w[k + 1]; } s0 += s1; r = s0[0] + s0[2]; q = s0[1] + s0[3]; }
      else for (int k = 0; k < T; k++) if (a + k >= 0 && a + k < n) { r += c[k] * f[2 * (a + k)]; q += c[k] * f[2 * (a + k) + 1]; }
      out[j] = {r, q}; }
  }
};
