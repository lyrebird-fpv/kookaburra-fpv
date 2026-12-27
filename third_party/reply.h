// SPDX-License-Identifier: GPL-2.0-only
// From AVATAR-OPENRX, see AVATAR-OPENRX-COMMIT and AVATAR-OPENRX-NOTICES.md. Changed for Kookaburra: its two lists of numbers are in tables.h.
// The VTX's first answer (BPSK, sent while it only hears searching or bind beacons): one capture at 20 MS/s in, goggles ID and VTX ID out.
// Format, tests and limits: research notes, s5_reply/REPORT.md; the Python twin is reply.py there. No ID and no carrier offset of a known VTX is built in.
// Accepted: one-antenna pilot layout, two-antenna layout with a silent second port (V2 1S), two-antenna layout with both ports on (Alamouti).
// An ID is returned only if all 1152 parity checks of its codeword, the header sum and the message sum are right.
#pragma once
#include "tables.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>
#include "fft2048.h"
namespace avrx {
struct Reply { uint32_t vtx, goggles; float quality; };   // quality: share of received coded bits that agree with the corrected word (1 = perfect, 0.5 = chance)
struct ReplyInfo { bool sync = false; int state = 0, block = 0, rows = 0, layout = 0, blocks_read = 0, copies = 0; bool two = false, prior = false; float cp = 0, bpsk = 0; double cfo_hz = 0; };   // for logs; state: 2 = has heard a searching beacon, 3 = linked

class ReplyDecoder {
  using cf = std::complex<float>; using cd = std::complex<double>;
  static constexpr int N = 2048, CP = 256, L = 2304, NC = 1728, ND = 1536, NP = 192, G = 16, TAPS = 96, Z = 96;
  static constexpr double FS = 22.4e6;
public:
  int max_shift = 18;      // whole carriers searched: +-18 = +-197 kHz, plus +-5.5 kHz from the prefix
  int need = 6;            // rows of 12 a block must have
  ReplyInfo info;

  ReplyDecoder() {
    for (int i = 0; i < NC; i++) K[i] = i < 864 ? i - 864 : i - 863;
    auto lfsr = [](std::vector<uint8_t> a, std::initializer_list<int> lags, size_t n) { while (a.size() < n) { int v = 0; for (int j : lags) v ^= a[a.size() - j]; a.push_back(uint8_t(v)); } return a; };
    const auto P = lfsr({0,1,0,1,1,0,1,1,1,1,0}, {2, 3, 10, 11}, 2047), A = lfsr({1,1,1,0,1,1,0,1,1,1,0}, {9, 11}, 2047); wh = lfsr(std::vector<uint8_t>(15, 1), {14, 15}, 32767);
    for (int l = 0; l < 2; l++) for (int r = 0; r < 50; r++) {
      const int p = r / 2, c = (l ? 8 + 3 * p : 8 + 6 * r) % 9; int n = 0, d = 0;
      const int ph = (l && (r & 1) ? 1903 + (1364 * (p - 1) + 3 * 1364) / 3 - 1364 - (p % 3 == 1) : 1903 + 682 * r / 3) + (r >= 32 ? 231 : 0);
      for (int i = 0; i < NC; i++) if ((K[i] % 9 + 9) % 9 == c) { pos[l][r][n] = i; sg[l][r][n] = P[(ph + n) % 2047] ? 1.f : -1.f; n++; } else { dat[l][r][d] = i; scr[l][r][d++] = A[(1758 + r % 32 - K[i] + 2047) % 2047] ? -1.f : 1.f; }
    }
    auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 40; k++) { t *= x * x / (4. * k * k); s += t; } return s; };
    for (int p = 0; p < 28; p++) { double s = 0, t[TAPS]; for (int k = 0; k < TAPS; k++) { const double x = k - (TAPS / 2 - 1) - p / 28., w = x / (TAPS / 2.); t[k] = (std::abs(x) < 1e-9 ? 1 : std::sin(M_PI * x) / (M_PI * x)) * (std::abs(w) < 1 ? i0(6 * std::sqrt(1 - w * w)) / i0(6.) : 0); s += t[k]; } for (int k = 0; k < TAPS; k++) h28[p][k] = float(t[k] / s); }
    const auto &B = CODE;
    for (int i = 0; i < 12; i++) { deg[i] = 0; for (int j = 0; j < 24; j++) if (B[i][j] >= 0) { col[i][deg[i]] = j; rot[i][deg[i]++] = B[i][j]; } }
    const auto &O = ORDER;
    for (int i = 0; i < L; i++) { order[i] = O[i % 768] + i / 768 * 768; }
  }
  ReplyDecoder(const ReplyDecoder &) = delete;

  // x1: second receive antenna, may be null. video_off_hz: video centre minus tuning.
  std::optional<Reply> decode(const cf *x0, const cf *x1, size_t n, double video_off_hz) {
    info = {}; na = x1 ? 2 : 1; resample(0, x0, n, video_off_hz); if (x1) resample(1, x1, n, video_off_hz);
    if (!sync()) return {};
    info.sync = true; const auto H = hypotheses();
    for (const Hyp &h : H) {
      if (!symbols(h)) continue;
      info.cfo_hz = cfo + h.b * FS / N; info.layout = h.l; info.blocks_read = 0; std::optional<Reply> out;
      for (int g = 0; g < 4; g++) { int c = 0; for (int k = 0; k < 12; k++) c += have[12 * g + k]; if (c < need) continue; const auto r = block(g); if (r && !out) { out = r; info.block = g; info.rows = c; } }
      if (info.blocks_read) return out;
    }
    return {};
  }

private:
  struct Hyp { double s, p; int l, b, r0; };
  int K[NC], pos[2][50][NP], dat[2][50][ND]; float sg[2][50][NP], scr[2][50][ND], h28[28][TAPS]; std::vector<uint8_t> wh;
  int deg[12], col[12][8], rot[12][8], order[L], na = 1;
  std::vector<cf> x[2]; std::vector<std::array<std::array<cf, N>, 2>> Y; std::vector<int> sym; double cfo = 0; Fft2048 fft;
  float soft[48][ND]; bool have[48]; int copies = 2;

  void resample(int a, const cf *in, size_t n0, double off) {
    const int n = int(n0 / 25 * 25), m = n / 25 * 28; cd mean = 0; for (size_t i = 0; i < n0; i++) mean += cd(in[i]); mean /= std::max<double>(double(n0), 1);
    std::vector<cf> v(size_t(n) + 2 * TAPS); const double w = off / 20e6; double e = 0;
    for (int i = 0; i < n; i++) { double t = w * i; t -= std::floor(t); v[TAPS / 2 - 1 + i] = cf((cd(in[i]) - mean) * std::polar(1., -2 * M_PI * t)); }
    x[a].resize(m);
    for (int o = 0; o < m; o++) { const int num = o * 25, i = num / 28; const float *c = h28[num % 28]; const cf *q = &v[i]; float re = 0, im = 0; for (int k = 0; k < TAPS; k++) { re += c[k] * q[k].real(); im += c[k] * q[k].imag(); } x[a][o] = {re, im}; e += re * re + im * im; }
    const float gn = float(1 / std::sqrt(std::max(e / std::max(m, 1), 1e-12))); for (auto &u : x[a]) u *= gn;
  }
  bool sync() {
    const int m = int(x[0].size()), slots = (m - N - CP + 1) / L * L; if (slots < 3 * L) return false;
    std::vector<cd> cs(m - N + 1); std::vector<double> es(m - N + 1);
    for (int i = 0; i < m - N; i++) { cf c = 0; float e = 0; for (int a = 0; a < na; a++) { const cf p = x[a][i], q = x[a][i + N]; c += p * std::conj(q); e += .5f * (std::norm(p) + std::norm(q)); } cs[i + 1] = cs[i] + cd(c); es[i + 1] = es[i] + e; }
    double best = -1; int t0 = 0; cd bc; for (int i = 0; i < L; i++) { cd c = 0; double e = 0; for (int j = i; j < slots; j += L) { c += cs[j + CP] - cs[j]; e += es[j + CP] - es[j]; } const double s = std::abs(c) / std::max(e, 1e-30); if (s > best) { best = s; t0 = i; bc = c; } }
    info.cp = float(best); if (best < .2) return false;
    cfo = -std::arg(bc) * FS / (2 * M_PI * N); for (int a = 0; a < na; a++) for (int i = 0; i < m; i++) x[a][i] *= cf(std::polar(1., -2 * M_PI * cfo * i / FS));
    Y.clear(); sym.clear(); cf o[N];
    for (int j = -1; j <= m / L; j++) {
      const int a = t0 + j * L, s = std::max(std::min(a + CP - G, m - N), 0); if (s < a + G || s + N > a + L) continue;
      sym.push_back(j); Y.emplace_back();
      for (int q = 0; q < na; q++) { fft.run(&x[q][s], o); for (int f = 0; f < N; f++) Y.back()[q][f] = o[f] * cf(std::polar(1., -2 * M_PI * double((long(f) * (s - a - CP)) % N) / N)); }
    }
    for (int j = int(sym.size()) - 1; j >= 0; j--) sym[j] -= sym[0];
    return Y.size() >= 5;
  }
  static int bin(int k) { return k & (N - 1); }
  std::vector<Hyp> hypotheses() {
    const int ns = int(Y.size()); std::vector<Hyp> H; std::vector<std::array<float, 50>> M(ns); double top = 0;
    for (int b = -max_shift; b <= max_shift; b++) {
      double pw = 0; for (auto &y : Y) for (int q = 0; q < na; q++) for (int i = 0; i < 40; i++) pw += std::norm(y[q][bin(K[i] + b)]) + std::norm(y[q][bin(K[NC - 1 - i] + b)]);
      for (int l = 0; l < 2; l++) {
        for (int j = 0; j < ns; j++) for (int r = 0; r < 50; r++) { float nu = 0, de = 0; for (int q = 0; q < na; q++) { cf ac = 0, p[2] = {0, 0}; for (int k = 0; k < NP; k++) { const cf v = Y[j][q][bin(K[pos[l][r][k]] + b)] * sg[l][r][k]; ac += v * std::conj(p[k & 1]); p[k & 1] = v; de += std::norm(v); } nu += std::abs(ac); } M[j][r] = nu / std::max(de, 1e-30f); }
        for (int r0 = -sym[ns - 1] + 4; r0 < 46; r0++) { double s = 0; int c = 0; for (int j = 0; j < ns; j++) { const int r = r0 + sym[j]; if (r >= 0 && r < 50) { s += M[j][r] - .15; c++; } } if (c >= 5) { H.push_back({s, pw, l, b, r0}); top = std::max(top, s); } }
      }
    }
    std::vector<Hyp> o; for (auto &h : H) if (h.s > std::max(.8 * top, 1.)) o.push_back(h);
    std::stable_sort(o.begin(), o.end(), [](const Hyp &a, const Hyp &b) { return a.s * a.p > b.s * b.p; }); if (o.size() > 12) o.resize(12);
    return o;
  }
  // channel on all carriers from the pilots idx[0..n), by a local quadratic fit over 7 pilots; returns the noise power
  float channel(const cf *z, int l, int r, const int *idx, int n, cf *H) const {
    static const float W[4][7] = {{32, 15, 3, -4, -6, -3, 5}, {5, 4, 3, 2, 1, 0, -1}, {1, 3, 4, 4, 3, 1, -2}, {-2, 3, 6, 7, 6, 3, -2}}, D[4] = {42, 14, 14, 21}; cf v[NP], f[NP]; double nv = 0;
    for (int k = 0; k < n; k++) v[k] = z[pos[l][r][idx[k]]] * sg[l][r][idx[k]];
    for (int k = 0; k < n; k++) { cf t = 0; if (k < 3) for (int c = 0; c < 7; c++) t += v[c] * W[k][c]; else if (k >= n - 3) for (int c = 0; c < 7; c++) t += v[n - 1 - c] * W[n - 1 - k][c]; else for (int c = 0; c < 7; c++) t += v[k - 3 + c] * W[3][c]; f[k] = t / D[k < 3 ? k : k >= n - 3 ? n - 1 - k : 3]; nv += std::norm(v[k] - f[k]); }
    int c = 0; for (int i = 0; i < NC; i++) { const int k0 = K[pos[l][r][idx[0]]], kn = K[pos[l][r][idx[n - 1]]]; if (K[i] <= k0) { H[i] = f[0]; continue; } if (K[i] >= kn) { H[i] = f[n - 1]; continue; } while (K[pos[l][r][idx[c + 1]]] < K[i]) c++; const int a = K[pos[l][r][idx[c]]], b = K[pos[l][r][idx[c + 1]]]; const float u = float(K[i] - a) / float(b - a); H[i] = f[c] * (1 - u) + f[c + 1] * u; }
    return float(nv / n * 7 / 4 + 1e-9);
  }
  bool symbols(const Hyp &h) {
    struct Row { bool on = false; cf z[2][NC]; int comb[2][NP], nc[2] = {0, 0}; double pw[2] = {0, 0}; }; std::vector<Row> R(50); int two = 0, cnt = 0; const int l = h.l; std::vector<float> med;
    for (size_t j = 0; j < Y.size(); j++) {
      const int r = h.r0 + sym[j]; if (r < 2 || r >= 50) continue; Row &w = R[r]; w.on = true; cnt++;
      for (int k = 0; k < NP; k++) { const int c = K[pos[l][r][k]] & 1; w.comb[c][w.nc[c]++] = k; }
      for (int q = 0; q < na; q++) {
        for (int i = 0; i < NC; i++) w.z[q][i] = Y[j][q][bin(K[i] + h.b)];
        cd num = 0; for (int c = 0; c < 2; c++) for (int k = 1; k < w.nc[c]; k++) { const int a = w.comb[c][k], b = w.comb[c][k - 1]; num += cd(w.z[q][pos[l][r][a]] * std::conj(w.z[q][pos[l][r][b]]) * (sg[l][r][a] * sg[l][r][b])); }
        const double sl = std::arg(num) / 18; for (int i = 0; i < NC; i++) w.z[q][i] *= cf(std::polar(1., -sl * K[i]));
        for (int c = 0; c < 2; c++) { med.clear(); for (int k = 0; k < w.nc[c]; k++) med.push_back(std::norm(w.z[q][pos[l][r][w.comb[c][k]]])); std::sort(med.begin(), med.end()); const size_t n = med.size(); w.pw[c] += n & 1 ? med[n / 2] : .5 * (med[n / 2] + med[n / 2 - 1]); }
      }
      if (l && 4 * std::min(w.pw[0], w.pw[1]) > std::max(w.pw[0], w.pw[1])) two++;
    }
    std::fill(have, have + 48, false); if (!cnt) return false;
    const bool both = l && two * 2 > cnt; info.two = both; std::vector<float> bp; cf Hc[2][2][NC];
    if (!both) {
      int all[NP]; for (int i = 0; i < NP; i++) all[i] = i;
      for (int r = 2; r < 50; r++) { Row &w = R[r]; if (!w.on) continue;
        const int port = w.pw[1] > w.pw[0], k = (r - 2) / 2; float nv[2]; for (int q = 0; q < na; q++) nv[q] = channel(w.z[q], l, r, l ? w.comb[port] : all, l ? w.nc[port] : NP, Hc[q][0]);
        int o = r - 2; float sn = 1; if (l) { if (r & 1) sn = (k % 3 == 1 ? 1.f : -1.f) * (port ? -1.f : 1.f); o = 2 * k + (((5 >> (k % 3)) & 1) ^ port); }
        cd s2 = 0; double s1 = 0; for (int d = 0; d < ND; d++) { const int i = dat[l][r][d]; cf nu = 0; float de = 0; for (int q = 0; q < na; q++) { nu += std::conj(Hc[q][0][i]) * w.z[q][i] / nv[q]; de += std::norm(Hc[q][0][i]) / nv[q]; } soft[o][d] = nu.real() * scr[l][r][d] * sn; s2 += cd(nu * nu / de); s1 += std::norm(nu) / de; }
        have[o] = true; bp.push_back(float(std::abs(s2) / s1)); }
    } else for (int r = 2; r < 50; r += 2) { Row &u = R[r], &v = R[r + 1]; if (!u.on || !v.on) continue;
      const int k = (r - 2) / 2; const float a = k % 3 == 1 ? 1.f : -1.f; float nu[2], nv[2]; cf Gc[2][2][NC];
      for (int q = 0; q < na; q++) { nu[q] = nv[q] = 0; for (int i = 0; i < 2; i++) { nu[q] += channel(u.z[q], l, r, u.comb[i], u.nc[i], Hc[q][i]) / 2; nv[q] += channel(v.z[q], l, r + 1, v.comb[i], v.nc[i], Gc[q][i]) / 2; } }
      cd s2[2] = {0, 0}; double s1[2] = {0, 0}; const int o0 = 2 * k + ((5 >> (k % 3)) & 1), o1 = o0 ^ 1;
      for (int d = 0; d < ND; d++) { const int i = dat[l][r][d]; float g0 = 0, g1 = 0; cf g01 = 0, y0 = 0, y1 = 0;
        for (int q = 0; q < na; q++) { const cf A = Hc[q][0][i], B = Hc[q][1][i], C = std::conj(Gc[q][0][i]) * a, D = std::conj(Gc[q][1][i]) * -a, uu = u.z[q][i] * scr[l][r][d], vv = std::conj(v.z[q][i]) * scr[l][r + 1][d];
          g0 += std::norm(A) / nu[q] + std::norm(C) / nv[q]; g1 += std::norm(B) / nu[q] + std::norm(D) / nv[q]; g01 += std::conj(A) * B / nu[q] + std::conj(C) * D / nv[q]; y0 += std::conj(A) * uu / nu[q] + std::conj(C) * vv / nv[q]; y1 += std::conj(B) * uu / nu[q] + std::conj(D) * vv / nv[q]; }
        const cf t0 = y0 - g01 / g1 * y1, t1 = y1 - std::conj(g01) / g0 * y0; soft[o0][d] = t0.real(); soft[o1][d] = t1.real(); s2[0] += cd(t0 * t0); s1[0] += std::norm(t0); s2[1] += cd(t1 * t1); s1[1] += std::norm(t1); }
      have[o0] = have[o1] = true; for (int i = 0; i < 2; i++) bp.push_back(float(std::abs(s2[i]) / s1[i])); }
    if (bp.empty()) return false;
    std::sort(bp.begin(), bp.end()); const size_t n = bp.size(); const float m = n & 1 ? bp[n / 2] : .5f * (bp[n / 2] + bp[n / 2 - 1]); info.bpsk = std::max(info.bpsk, m); return m >= .25f;    // 1 = BPSK, 0 = QPSK and up
  }
  // Coded bit u of a block. Two copies (the answer to searching beacons): N = 2593 u mod 9216, copies 768 carriers apart. One copy (after the changeover): N = 5185 u mod 18432. Positive = bit 1.
  float coded(int g, int u) const {
    if (copies == 2) { const int n = int(2593L * u % 9216), r = 12 * g + n / 768, c = 767 - n % 768; return have[r] ? soft[r][c] + soft[r][c + 768] : 0.f; }
    const int n = int(5185L * u % 18432), r = 12 * g + n / 1536; return have[r] ? soft[r][1535 - n % 1536] : 0.f;
  }
  // Layered normalised min-sum, WiMAX rate 1/2, n = 2304; the checks of block row 5 are inverted.
  bool ldpc(std::vector<float> &t) const {
    float msg[12][8][Z] = {};
    for (int it = 0;; it++) {
      bool bad = false; for (int i = 0; i < 12 && !bad; i++) for (int c = 0; c < Z && !bad; c++) { int p = i == 5; for (int e = 0; e < deg[i]; e++) p ^= t[col[i][e] * Z + (c + rot[i][e]) % Z] < 0; bad = p; }
      if (!bad) return true;
      if (it == 40) return false;
      for (int i = 0; i < 12; i++) for (int c = 0; c < Z; c++) {
        float q[8], m1 = 1e30f, m2 = 1e30f, S = i == 5 ? -1.f : 1.f; int j = 0;
        for (int e = 0; e < deg[i]; e++) { q[e] = t[col[i][e] * Z + (c + rot[i][e]) % Z] - msg[i][e][c]; const float a = std::abs(q[e]); if (q[e] < 0) S = -S; if (a < m1) { m2 = m1; m1 = a; j = e; } else m2 = std::min(m2, a); }
        for (int e = 0; e < deg[i]; e++) { const float v = .8f * S * (q[e] < 0 ? -1.f : 1.f) * (e == j ? m2 : m1); msg[i][e][c] = v; t[col[i][e] * Z + (c + rot[i][e]) % Z] = q[e] + v; }
      }
    }
  }
  bool word(int g, int w, bool prior, uint8_t *y, std::vector<float> &t) const {
    t.assign(L, 0.f); double m = 0; int n = 0; for (int i = 0; i < L; i++) { const float v = -coded(g, w * L + i); t[order[i]] = v; if (v != 0) { m += std::abs(v); n++; } } if (!n) return false;
    const float k = float(4 * n / m); for (auto &v : t) v = std::clamp(v * k, -12.f, 12.f);
    const int o = 5097 + 1152 * w; if (prior) for (int i = 480; i < 1152; i++) t[i] += wh[(o + i) % 32767] ? -6.f : 6.f;   // guess: only zeros after byte 60. A wrong guess cannot pass parity and both sums
    if (!ldpc(t)) return false;
    std::memset(y, 0, 144); for (int i = 0; i < 1152; i++) y[i >> 3] |= uint8_t(((t[i] < 0) ^ wh[(o + i) % 32767]) << (7 - (i & 7)));
    return true;
  }
  std::optional<Reply> block(int g) {
    double num = 0, den = 0; for (int r = 12 * g; r < 12 * g + 12; r++) if (have[r]) for (int c = 0; c < 768; c++) { const double p = double(soft[r][c]) * soft[r][c + 768]; num += p; den += std::abs(p); }
    copies = num > .15 * den ? 2 : 1;
    uint8_t y[288] = {}; std::vector<float> t, t1; bool prior = false; if (!word(g, 0, false, y, t)) { prior = true; if (!word(g, 0, true, y, t)) return {}; }
    if (y[7] != 0x5a) return {};
    info.blocks_read++; const uint32_t user = (uint32_t(y[3]) << 24 | y[4] << 16 | y[5] << 8 | y[6]) / 32; size_t end = std::min<size_t>(8 + size_t(user), 144); if (8 + user > 144 && word(g, 1, false, y + 144, t1)) end = std::min<size_t>(8 + size_t(user), 288);
    for (size_t i = 8; i + 8 <= end; i++) {                    // FF 5A 0F, length, sum of these five, message, sum of the message
      if (y[i] != 0xff || y[i + 1] != 0x5a || y[i + 2] != 0x0f || ((y[i] + y[i + 1] + y[i + 2] + y[i + 3] + y[i + 4]) & 255) != y[i + 5]) continue;
      const size_t n = y[i + 3] | y[i + 4] << 8; const uint8_t *p = &y[i + 6]; if (i + 8 + n > end) continue;
      unsigned s = 0; for (size_t k = 0; k < n; k++) s += p[k]; if ((s & 0xffff) != unsigned(p[n] | p[n + 1] << 8)) continue;
      if (n == 29 && p[0] == 1) {                              // type 0, "dev info"
        int ok = 0, all = 0; for (int k = 0; k < L; k++) { const float v = coded(g, k); if (v != 0) { all++; ok += (v > 0) == (t[order[k]] < 0); } }
        auto be = [&](int k) { return uint32_t(p[k]) << 24 | uint32_t(p[k + 1]) << 16 | uint32_t(p[k + 2]) << 8 | p[k + 3]; }; info.state = p[2]; info.prior = prior; info.copies = copies; return Reply{be(7), be(3), float(ok) / float(all)}; }
      i += 7 + n;
    }
    return {};
  }
};

// Keeps one decoder per thread (tables and buffers, about 1 MB).
inline std::optional<Reply> decode_reply(const std::complex<float> *x0, const std::complex<float> *x1, size_t n, double video_off_hz, ReplyInfo *info = nullptr) {
  static thread_local std::unique_ptr<ReplyDecoder> d; if (!d) d = std::make_unique<ReplyDecoder>(); auto r = d->decode(x0, x1, n, video_off_hz); if (info) *info = d->info; return r;
}
inline std::optional<Reply> decode_reply(const std::complex<float> *x, size_t n, double video_off_hz) { return decode_reply(x, nullptr, n, video_off_hz); }
} // namespace avrx
