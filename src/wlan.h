// SPDX-License-Identifier: GPL-2.0-only
// Reads ordinary 20 MHz Wi-Fi packets (802.11a and 802.11n mixed format, one stream, BCC) out of a recording, to see which scrambler seed their sender used. Written from the standard.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <map>
#include <numeric>
#include <vector>
#include "iqp.h"
namespace wlan {
using cf = std::complex<float>; using Bits = std::vector<uint8_t>;
struct Packet { double ms = 0, khz = 0, db = 0; bool ht = false; int rate = 0, len = 0, seed = -1; bool fcs = false, wide = false, sgi = false, own = false; double dur = 0, held = -1, at = 0;  std::vector<uint8_t> head; };

struct Resamp20 {   // 27 -> 20 MS/s
  static constexpr int UP = 20, DN = 27, T = 64; float h[UP][T];
  Resamp20() { auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= x * x / (4. * k * k); s += t; } return s; };
    for (int p = 0; p < UP; p++) { double s = 0; for (int k = 0; k < T; k++) { const double x = k - (T / 2 - 1) - double(p) / UP, w = x / (T / 2.), a = M_PI * x * UP / DN; h[p][k] = float((std::abs(a) < 1e-9 ? 1 : std::sin(a) / a) * (std::abs(w) < 1 ? i0(5 * std::sqrt(1 - w * w)) / i0(5) : 0)); s += h[p][k]; } for (float &v : h[p]) v /= float(s); } }
  void run(const std::vector<avrx::ci16> &x, int64_t o0, size_t m, std::vector<cf> &out) const { out.resize(m); const int64_t n = int64_t(x.size());
    for (size_t j = 0; j < m; j++) { const int64_t u = (o0 + int64_t(j)) * DN, i = u / UP - (T / 2 - 1); const float *c = h[u % UP]; float r = 0, q = 0; if (i >= 0 && i + T <= n) for (int k = 0; k < T; k++) { r += c[k] * x[size_t(i + k)].re; q += c[k] * x[size_t(i + k)].im; } out[j] = {r, q}; } }
};
inline void fft64(cf *a) { static const auto W = [] { std::array<cf, 64> w; for (int i = 0; i < 64; i++) w[size_t(i)] = std::polar(1.f, float(-2 * M_PI * i / 64)); return w; }();
  for (int i = 1, j = 0; i < 64; i++) { int b = 32; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(a[i], a[j]); }
  for (int l = 2; l <= 64; l <<= 1) for (int i = 0; i < 64; i += l) for (int k = 0; k < l / 2; k++) { const cf u = a[i + k], v = a[i + k + l / 2] * W[size_t(k * 64 / l)]; a[i + k] = u + v; a[i + k + l / 2] = u - v; } }

inline const int8_t *ltf() { static const int8_t L[57] = {1, 1, 1, 1, -1, -1, 1, 1, -1, 1, -1, 1, 1, 1, 1, 1, 1, -1, -1, 1, 1, -1, 1, -1, 1, 1, 1, 1, 0, 1, -1, -1, 1, 1, -1, 1, -1, 1, -1, -1, -1, -1, -1, 1, 1, -1, -1, 1, -1, 1, -1, 1, 1, 1, 1, -1, -1}; return L + 28; }   // -28..28; without the outer two on each side it is the old one
inline Bits prbs(int seed, size_t n) { Bits o(n); int s = seed; for (auto &b : o) { const int k = (s >> 6 ^ s >> 3) & 1; b = uint8_t(k); s = (s << 1 | k) & 127; } return o; }
inline float polarity(int i) { static const Bits p = prbs(127, 127); return p[size_t(i % 127)] ? -1.f : 1.f; }

// Soft decisions (positive = 0) of the rate 1/2 code with holes as 0; nothing assumed about the end unless tail.
inline Bits viterbi(const std::vector<float> &s, bool tail) {
  static const auto B = [] { std::array<std::array<float, 2>, 128> b; for (int i = 0; i < 128; i++) b[size_t(i)] = {__builtin_parity(unsigned(i) & 0133) ? -1.f : 1.f, __builtin_parity(unsigned(i) & 0171) ? -1.f : 1.f}; return b; }();   // bit 6: the newest
  const size_t n = s.size() / 2; std::vector<uint64_t> from(n); std::array<float, 64> m, k; m.fill(-1e30f); m[0] = 0;
  for (size_t t = 0; t < n; t++) { uint64_t f = 0; const float a = s[2 * t], b = s[2 * t + 1];
    for (int v = 0; v < 64; v++) { const int in = v >> 5, p = (v << 1) & 63; const auto &x = B[size_t(in << 6 | p)], &y = B[size_t(in << 6 | p | 1)]; const float c = m[size_t(p)] + a * x[0] + b * x[1], d = m[size_t(p | 1)] + a * y[0] + b * y[1]; if (d > c) f |= 1ull << v; k[size_t(v)] = std::max(c, d); }
    from[t] = f; m = k; }
  int v = tail ? 0 : int(std::max_element(m.begin(), m.end()) - m.begin()); Bits o(n); for (size_t t = n; t--;) { o[t] = uint8_t(v >> 5); v = ((v << 1) & 63) | int(from[t] >> v & 1); } return o;
}
inline std::vector<float> fill(const std::vector<float> &c, int num, int den) {   // puts the punctured bits back
  static const char *P[4] = {"11", "1110", "111001", "1110011001"}; const char *p = P[den == 2 ? 0 : den == 3 ? 1 : den == 4 ? 2 : 3]; const size_t l = size_t(num) * 2; std::vector<float> o; o.reserve(c.size() * size_t(num) * 2 / size_t(den));
  for (size_t i = 0; i < c.size();) for (size_t k = 0; k < l && i <= c.size(); k++) { if (p[k] == '1') { if (i == c.size()) return o; o.push_back(c[i++]); } else o.push_back(0); } return o;
}
inline void soft(cf y, float g, int bits, float *o) {   // equalised point, weight, bits per carrier
  static const float K[7] = {0, 1, std::sqrt(2.f), 0, std::sqrt(10.f), 0, std::sqrt(42.f)}; auto one = [&](float v, float *q, int n) { v *= K[bits]; if (n == 1) q[0] = -v * g; else if (n == 2) { q[0] = -v * g; q[1] = (std::abs(v) - 2) * g; } else { q[0] = -v * g; q[1] = (std::abs(v) - 4) * g; q[2] = (std::abs(std::abs(v) - 4) - 2) * g; } };
  if (bits == 1) one(y.real(), o, 1); else { one(y.real(), o, bits / 2); one(y.imag(), o + bits / 2, bits / 2); }
}
inline uint32_t crc32(const uint8_t *p, size_t n) { uint32_t c = ~0u; for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0); } return ~c; }

class Reader {
  const std::vector<cf> &x; double cfo = 0; cf H[64];
  void sym(size_t at, cf *o) const { for (int i = 0; i < 64; i++) o[i] = x[at + size_t(i)] * cf(std::polar(1., -2 * M_PI * cfo * double(at + size_t(i)))); fft64(o); }
  // One symbol to soft bits, deinterleaved. pil: the four pilots as sent. turn: BPSK on the imaginary axis (HT-SIG).
  void data(size_t at, bool ht, int bits, const float *pil, std::vector<float> &out, bool turn = false) const {
    cf y[64]; sym(at, y); static const int P[4] = {-21, -7, 7, 21}; cf c = 0; for (int i = 0; i < 4; i++) c += y[P[i] & 63] * std::conj(H[P[i] & 63]) * pil[i]; c = std::abs(c) > 0 ? std::conj(c) / std::abs(c) : 1; cf sl = 0;
    for (int i = 0; i < 2; i++) { const cf a = y[P[i] & 63] * std::conj(H[P[i] & 63]) * pil[i] * c, b = y[P[i + 2] & 63] * std::conj(H[P[i + 2] & 63]) * pil[i + 2] * c; sl += b * std::conj(a); } const float tilt = std::abs(sl) > 0 ? std::arg(sl) / 28 : 0;
    const int e = ht ? 28 : 26, N = (ht ? 52 : 48) * bits, col = ht ? 13 : 16, s = std::max(1, bits / 2); std::vector<float> q(static_cast<size_t>(N)); int n = 0;
    for (int k = -e; k <= e; k++) { if (!k || std::abs(k) == 7 || std::abs(k) == 21) continue; const float g = std::norm(H[k & 63]); cf v = g > 0 ? y[k & 63] * std::conj(H[k & 63]) / g * c * std::polar(1.f, -tilt * float(k)) : cf(0); if (turn) v = cf(v.imag(), -v.real()); soft(v, g, bits, &q[size_t(n)]); n += bits; }
    const size_t base = out.size(); out.resize(base + size_t(N)); for (int k = 0; k < N; k++) { const int i = N / col * (k % col) + k / col, j = s * (i / s) + (i + N - col * i / N) % s; out[base + size_t(k)] = q[size_t(j)]; }
  }
  static void raw(const std::vector<float> &c, Bits &o, bool tail) { o = viterbi(c, tail); }
public:
  explicit Reader(const std::vector<cf> &v) : x(v) {}
  // Looks for a packet from at on; moves at behind what it read. False: nothing more here. limit: packets have to begin before it.
  bool next(size_t &at, size_t limit, Packet &p) {
    const size_t n = x.size(); if (n < 2000) return false; cf c = 0; double e = 0, e2 = 0; size_t i = at; const int W = 112;
    auto start = [&](size_t s) { c = 0; e = e2 = 0; for (size_t k = s; k < s + W; k++) { c += x[k + 16] * std::conj(x[k]); e += std::norm(x[k]); e2 += std::norm(x[k + 16]); } i = s; }; start(at); int run = 0; size_t since = at;
    for (; i < limit && i + 1200 < n; i++) {
      if (e > 0 && e2 > .25 * e && e > .25 * e2 && std::norm(c) > .55 * e * e2 && e / W > 100) { if (++run == 24) { size_t to = 0; if (read(i, p, to)) { at = to; return true; } run = -300; } } else if (run > 0) run = 0; else if (run < 0) run++;
      c += x[i + W + 16] * std::conj(x[i + W]) - x[i + 16] * std::conj(x[i]); e += std::norm(x[i + W]) - std::norm(x[i]); e2 += std::norm(x[i + W + 16]) - std::norm(x[i + 16]);
      if (++since % 4096 == 0) { const int r = run; start(i + 1); i--; run = r; }     // no rounding errors piling up
    }
    at = i; return false;
  }
private:
  // Is the signal there for as long as the header says, and gone after it? 1 = as strong at the end as at the start.
  void length(Packet &p, size_t from, int n) { p.dur = n / 20.; auto pw = [&](size_t a, size_t k) { double s = 0; for (size_t i = a; i < a + k; i++) s += std::norm(x[i]); return s / double(k); }; if (from + size_t(n) + 400 >= x.size()) return; const double a = pw(from + 160, 160), b = pw(from + size_t(n) - 200, 160), c = pw(from + size_t(n) + 60, 200); if (a > 0) p.held = c < .25 * b ? b / a : 0; }
  bool read(size_t i, Packet &p, size_t &to) {
    cf c = 0; for (size_t k = i; k < i + 80; k++) c += x[k + 16] * std::conj(x[k]); const double f0 = std::arg(c) / (2 * M_PI * 16); static const auto T = [] { std::array<cf, 64> t; t.fill(0); for (int k = -26; k <= 26; k++) t[size_t(k & 63)] = cf(ltf()[k]); for (auto &v : t) v = std::conj(v); fft64(t.data()); for (auto &v : t) v = std::conj(v); return t; }();
    double best = 0; size_t pos = 0; double fb = 0; if (i + 520 >= x.size()) return false;
    for (int a = -1; a <= 1; a++) { const double f = f0 + a / 16.; if (std::abs(f) > .075) continue; std::array<cf, 448> y; for (size_t k = 0; k < 448; k++) y[k] = x[i + k] * cf(std::polar(1., -2 * M_PI * f * double(k)));
      for (size_t d = 0; d + 128 <= 448; d++) { cf u = 0, w = 0; float pw = 0; for (size_t k = 0; k < 64; k++) { u += y[d + k] * std::conj(T[k]); w += y[d + 64 + k] * std::conj(T[k]); pw += std::norm(y[d + k]) + std::norm(y[d + 64 + k]); } const double m = pw > 0 ? (std::norm(u) + std::norm(w)) / pw : 0; if (m > best) { best = m; pos = d; fb = f; } } }
    if (best < .25 * 52 * 64) return false;
    const size_t l = i + pos - 4;                        // 4 samples early: inside the guard
    cf r = 0; for (size_t k = l; k < l + 64; k++) r += x[k + 64] * std::conj(x[k]); { const double fine = std::arg(r) / (2 * M_PI * 64); cfo = fine + std::round((fb - fine) * 64) / 64; }
    cf a[64], b[64]; sym(l, a); sym(l + 64, b); float pw = 0, nz = 0; for (int k = -28; k <= 28; k++) { const int j = k & 63; H[j] = std::abs(k) <= 26 && k ? (a[j] + b[j]) * .5f * float(ltf()[k]) : cf(0); pw += std::norm(H[j]); nz += std::norm(a[j] - b[j]) / 4; }
    p = Packet(); p.khz = cfo * 20e3; p.db = 10 * std::log10(pw / std::max(nz, 1e-9f)); const float P0[4] = {1, 1, 1, -1}; float q[4];
    size_t s = l + 128 + 16; std::vector<float> v; for (int k = 0; k < 4; k++) q[k] = P0[k] * polarity(0); data(s, false, 1, q, v); Bits g; raw(v, g, true); int par = 0; for (int k = 0; k < 18; k++) par ^= g[size_t(k)]; if (par || g[4]) return false;
    const int rc = g[0] | g[1] << 1 | g[2] << 2 | g[3] << 3; int len = 0; for (int k = 0; k < 12; k++) len |= g[size_t(5 + k)] << k; static const struct { int code, mbit, bits, num, den; } R[8] = {{11, 6, 1, 1, 2}, {15, 9, 1, 3, 4}, {10, 12, 2, 1, 2}, {14, 18, 2, 3, 4}, {9, 24, 4, 1, 2}, {13, 36, 4, 3, 4}, {8, 48, 6, 2, 3}, {12, 54, 6, 3, 4}}; int ri = -1; for (int k = 0; k < 8; k++) if (R[k].code == rc) ri = k; if (ri < 0 || len < 1) return false;
    s += 80; int bits = R[ri].bits, num = R[ri].num, den = R[ri].den, gi = 16, z = 1; const size_t lend = s + size_t(80) * size_t((22 + 8 * len + 48 * bits * num / den - 1) / (48 * bits * num / den)); to = std::min(lend, x.size()); p.rate = R[ri].mbit; p.len = len;
    if (rc == 11 && s + 160 < x.size()) {               // perhaps 802.11n: two symbols of its own header, turned by 90 degrees
      std::vector<float> w; for (int t = 0; t < 2; t++) { for (int k = 0; k < 4; k++) q[k] = P0[k] * polarity(1 + t); data(s + size_t(80 * t), false, 1, q, w, true); } Bits h; raw(w, h, true); int crc = 255; for (int k = 0; k < 34; k++) { const int m = (crc >> 7 ^ h[size_t(k)]) & 1; crc = (crc << 1 & 255) ^ (m ? 7 : 0); } crc ^= 255; int got = 0; for (int k = 0; k < 8; k++) got = got << 1 | h[size_t(34 + k)];
      if (crc == got) { p.ht = true; p.at = double(l) - 160 - 32 + 4; p.rate = 0; for (int k = 0; k < 7; k++) p.rate |= h[size_t(k)] << k; p.len = 0; for (int k = 0; k < 16; k++) p.len |= h[size_t(8 + k)] << k; const bool wide = h[7], ldpc = h[30], stbc = h[28] || h[29], sgi = h[31], ext = h[32] || h[33]; p.wide = wide; p.sgi = sgi;
        if (p.rate > 7 || p.len < 1) return true; if (!stbc && !ext) { static const int K[8] = {1, 2, 3, 4, 6, 8, 9, 10}; const int nd = (wide ? 54 : 26) * K[p.rate]; length(p, l + 128 + 16 + 80 + 160 - 12, 160 + ((22 + 8 * p.len + nd - 1) / nd) * (sgi ? 72 : 80)); to = std::max(to, std::min(x.size(), size_t(l + 368 + p.dur * 20))); }
        if (wide || ldpc || stbc || ext) return true;   // something else's: counted, not read
        static const int M[8][3] = {{1, 1, 2}, {2, 1, 2}, {2, 3, 4}, {4, 1, 2}, {4, 3, 4}, {6, 2, 3}, {6, 3, 4}, {6, 5, 6}}; bits = M[p.rate][0]; num = M[p.rate][1]; den = M[p.rate][2]; len = p.len;
        s += 160 + 80; if (s + 80 >= x.size()) return true; cf y[64]; sym(s, y); for (int k = -28; k <= 28; k++) H[k & 63] = k ? y[k & 63] * float(ltf()[k]) : cf(0); s += 64 + (gi = sgi ? 8 : 16); z = 3; } }
    const int per = (p.ht ? 52 : 48) * bits * num / den; int ns = (22 + 8 * len + per - 1) / per; const bool whole = s + size_t(ns) * size_t(64 + gi) <= x.size(); if (!whole) ns = int((x.size() - s) / size_t(64 + gi)); if (ns < 1) return true;
    std::vector<float> d; d.reserve(size_t(ns) * size_t((p.ht ? 52 : 48) * bits)); for (int t = 0; t < ns; t++) { for (int k = 0; k < 4; k++) q[k] = (p.ht ? P0[(t + k) % 4] : P0[k]) * polarity(z + t); data(s + size_t(t) * size_t(64 + gi), p.ht, bits, q, d); }
    auto f = fill(d, num, den); f.resize(f.size() / 2 * 2); const size_t useful = size_t(22 + 8 * len); if (whole && f.size() / 2 >= useful) f.resize(2 * useful); auto u = viterbi(f, whole); if (u.size() < 40) return true;
    // The first 7 bits were zeros: what came out are the scrambler's first 7 outputs, and those are its state after them. Run back 7 steps for the seed.
    int st = 0; for (int k = 0; k < 7; k++) st = st << 1 | u[size_t(k)]; if (!st) return true; int sd = st; for (int k = 0; k < 7; k++) sd = (sd >> 1) | ((sd ^ sd >> 4) & 1) << 6; const auto pr = prbs(sd, u.size()); for (size_t k = 0; k < u.size(); k++) u[k] ^= pr[k];
    for (int k = 0; k < 16; k++) if (u[size_t(k)]) return true;               // the service field is all zeros: otherwise it was misread
    p.seed = sd; std::vector<uint8_t> by; for (size_t k = 16; k + 8 <= u.size() && by.size() < size_t(len); k += 8) { int v8 = 0; for (int m = 0; m < 8; m++) v8 |= u[k + size_t(m)] << m; by.push_back(uint8_t(v8)); }
    static const char OWN[] = "\x41\x56\x41\x54\x41\x52\x47\x33\x2d\x4f\x57\x4e\x2d\x44\x41\x54";      /* the same 16 bytes as OWN in npi.h */ p.own = std::search(by.begin(), by.end(), OWN, OWN + 16) != by.end(); p.head.assign(by.begin(), by.begin() + long(std::min<size_t>(by.size(), 32))); if (whole && int(by.size()) == len && len > 4) { const uint32_t w = crc32(by.data(), size_t(len - 4)); p.fcs = by[size_t(len - 4)] == uint8_t(w) && by[size_t(len - 3)] == uint8_t(w >> 8) && by[size_t(len - 2)] == uint8_t(w >> 16) && by[size_t(len - 1)] == uint8_t(w >> 24); }
    to = std::max(to, std::min(x.size(), s + size_t(ns) * size_t(64 + gi))); return true;
  }
};
inline std::vector<Packet> packets(const std::vector<avrx::ci16> &in, int threads) {
  static const Resamp20 rs; const int64_t total = int64_t(in.size()) * 20 / 27, B = 2000000, over = 220000; std::vector<std::vector<Packet>> r(size_t((total + B - 1) / B)); std::atomic<size_t> next{0};
  auto work = [&] { std::vector<cf> x; for (size_t j; (j = next++) < r.size();) { const int64_t a = int64_t(j) * B; rs.run(in, a, size_t(std::min(B + over, total - a)), x); Reader R(x); size_t at = 0; Packet p; while (at < size_t(B) && R.next(at, size_t(B), p)) { p.ms = double(a + int64_t(at)) / 20e3; p.at = (double(a) + p.at) / 20e3; r[j].push_back(p); } } };
  std::vector<std::thread> th; for (int i = 1; i < threads; i++) th.emplace_back(work); work(); for (auto &t : th) t.join(); std::vector<Packet> o; for (auto &v : r) for (auto &p : v) { if (!o.empty() && std::abs(p.ms - o.back().ms) < .002) continue; o.push_back(p); } return o;
}
// The question of the self-test: how does the goggles' own Wi-Fi chip choose its seeds? len: the length its test packets have, so that the neighbours' are left out.
inline int report(const std::vector<Packet> &v, int len) {
  int ht = 0, ok = 0, fcs = 0; std::vector<Packet> m; for (auto &p : v) { ht += p.ht; ok += p.seed >= 0; fcs += p.fcs; if (p.seed >= 0 && p.fcs && p.len >= len && p.len <= len + 4) m.push_back(p); }
  std::printf("wifi packets    %zu heard, %d read, %d of them without an error, %d of 802.11n\nown packets     %zu (length %d)\n", v.size(), ok, fcs, ht, m.size(), len);
  std::array<int, 128> n{}; for (auto &p : m) n[size_t(p.seed)]++; const int kinds = int(std::count_if(n.begin(), n.end(), [](int k) { return k > 0; }));
  if (!m.empty()) { std::printf("level           %.0f dB, %+.0f kHz\nseeds           %d different:", m[m.size() / 2].db, m[m.size() / 2].khz, kinds); for (size_t i = 0; i < 128; i++) if (n[i]) std::printf(" %zu(%d)", i, n[i]); std::printf("\nin order       "); for (size_t i = 0; i < std::min<size_t>(m.size(), 150); i++) std::printf(" %s%d:%d", m[i].ht ? "n" : "a", m[i].rate, m[i].seed); std::printf("\nstart           "); for (uint8_t b : m[0].head) std::printf("%02x", b); std::puts(""); }
  if (m.size() < 20) { std::puts(m.empty() ? "RESULT: wifi none" : "RESULT: wifi few"); return 1; }
  if (kinds == 1) { std::printf("RESULT: wifi fixed %d\n", m[0].seed); return 0; }
  // A counter or the scrambler running on: the next seed follows from the one before. Packets can be missed, so most pairs have to agree, not all.
  int step[128] = {}, pairs = 0, follow = 0; std::vector<std::array<int, 128>> to(128); for (auto &a : to) a.fill(0); for (size_t i = 1; i < m.size(); i++) { if (m[i].ms - m[i - 1].ms > 5) continue; pairs++; step[(m[i].seed - m[i - 1].seed + 128) % 128]++; to[size_t(m[i - 1].seed)][size_t(m[i].seed)]++; }
  const int bs = int(std::max_element(step, step + 128) - step); if (pairs > 20 && step[bs] > .8 * pairs) { std::printf("RESULT: wifi counter %d\n", bs); return 0; }
  int from = 0; for (auto &a : to) { const int s = std::accumulate(a.begin(), a.end(), 0); if (s >= 2) { from += s; follow += *std::max_element(a.begin(), a.end()); } } if (from >= 40 && follow > .8 * from) { std::puts("RESULT: wifi pattern"); return 0; }
  std::puts("RESULT: wifi random"); return 0;
}
// The question of the long-packet test: which lengths leave the antenna whole?
inline int lengths(const std::vector<Packet> &v, bool wide) {
  struct S { int n = 0, held = 0, fcs = 0, own = 0, seed = 0; double db = 0, dur = 0; }; std::map<std::array<int, 3>, S> m; int all = 0;
  for (auto &p : v) { if (p.ht && p.wide != wide) continue; static const int L[] = {1015, 2308, 4004, 8004, 12004, 17817}; if (std::find(L, L + 6, p.len) == L + 6) continue; auto &s = m[{p.ht, p.len, p.rate}]; s.n++; s.held += p.held > .5 && p.held < 2; s.fcs += p.fcs; s.own += p.own && p.fcs; s.seed += p.seed >= 0; s.db += p.db; s.dur = p.dur; all++; }
  std::printf("wifi packets    %zu heard, %d of them ours, %s MHz wide\n", v.size(), all, wide ? "40" : "20"); int whole = 0, clean = 0, own = 0, top = 0;
  for (auto &[k, s] : m) { std::printf("length %5d     %s %d: %d heard, %d for the full %.2f ms, %d without an error, %d readable, %.0f dB%s\n", k[1] - 4, k[0] ? "n" : "a", k[2], s.n, s.held, s.dur / 1e3, s.fcs, s.seed, s.db / s.n, s.own ? ", own data in it" : ""); if (k[0] && s.n >= 5) { top = std::max(top, k[1] - 4); if (s.held > .7 * s.n) whole = std::max(whole, k[1] - 4); } if (k[0] && s.fcs >= 3) clean = std::max(clean, k[1] - 4); own += s.own; }
  std::printf("RESULT: long %d heard %d whole %d clean %d own %d\n", wide ? 40 : 20, top, whole, clean, own); return 0;
}
// The question of the signal test: is the goggles' beacon in the packets, as a VTX would hear it? w: the beacon at 5.6 MS/s; hz: where its centre is from the packets' lower or upper half that was recorded.
// The chip changes its scrambling with every packet, so one in 127 fits. Compares the 6 data symbols bit by bit, with the 3 fixed ones as the only help, as a VTX has them.
struct Sent { double at; bool hit; int number = -1; };
inline int beacons(const std::vector<avrx::ci16> &in, const std::vector<Packet> &v, const std::vector<cf> &w, double hz, std::vector<Sent> *list = nullptr, const std::vector<std::vector<cf>> *calls = nullptr, bool quiet = false) {   // calls: several signals that differ in the 6 data symbols only; the one that fits best counts
  constexpr int UP = 28, DN = 135, T = 96; std::vector<float> h(size_t(UP * T)); auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= x * x / (4. * k * k); s += t; } return s; };
  for (int p = 0; p < UP; p++) for (int k = 0; k < T; k++) { const double x = k - (T / 2 - 1) - double(p) / UP, y = x / (T / 2.), a = M_PI * x * 5.6 / 27; h[size_t(p * T + k)] = float((std::abs(a) < 1e-9 ? 1 : std::sin(a) / a) * (std::abs(y) < 1 ? i0(5 * std::sqrt(1 - y * y)) / i0(5) : 0) * 5.6 / 27); }
  auto fft = [](cf *a) { constexpr int N = 512; for (int i = 1, j = 0; i < N; i++) { int b = N / 2; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(a[i], a[j]); } for (int l = 2; l <= N; l <<= 1) for (int i = 0; i < N; i += l) for (int k = 0; k < l / 2; k++) { const cf u = a[i + k], q = a[i + k + l / 2] * std::polar(1.f, float(-2 * M_PI * k / l)); a[i + k] = u + q; a[i + k + l / 2] = u - q; } };
  const int LEAD = 63, SYM = 576; std::vector<std::array<cf, 512>> ref(9); for (int s = 0; s < 9; s++) { std::copy_n(&w[size_t(LEAD + s * SYM + 64)], 512, ref[size_t(s)].begin()); fft(ref[size_t(s)].data()); }
  std::vector<std::array<std::array<bool, 512>, 6>> signs; if (calls) for (auto &c : *calls) { signs.emplace_back(); for (int s = 3; s < 9; s++) { std::array<cf, 512> a; std::copy_n(&c[size_t(LEAD + s * SYM + 64)], 512, a.begin()); fft(a.data()); for (size_t k = 0; k < 512; k++) signs.back()[size_t(s - 3)][k] = (a[k] * std::conj(ref[size_t(s)][k])).real() < 0; } }
  int all = 0, hit = 0, seeds[128] = {}; double best = 1, top = 0, sum = 0; std::vector<cf> y; std::vector<double> times;
  for (auto &p : v) { if (!p.ht || !p.wide || p.len != 17817) continue; all++; if (list) list->push_back({p.at, false}); const int PAD = 40; const double f = hz + p.khz * 1e3; const int64_t o0 = int64_t((p.at + .0432) * 5600) - PAD; const int M = int(w.size()) + 2 * PAD; if (o0 < 0) continue; y.assign(size_t(M), 0); bool ok = true;
    for (int j = 0; j < M && ok; j++) { const int64_t u = (o0 + j) * DN, i = u / UP - (T / 2 - 1); if (i < 0 || i + T > int64_t(in.size())) { ok = false; break; } const float *c = &h[size_t(u % UP) * T]; cf r = 0; for (int k = 0; k < T; k++) { const double ph = -2 * M_PI * std::fmod(f / 27e6 * double(i + k), 1.); r += cf(in[size_t(i + k)].re, in[size_t(i + k)].im) * cf(float(std::cos(ph)), float(std::sin(ph))) * c[k]; } y[size_t(j)] = r; }
    if (!ok) continue; double m = 0; int at = 0; for (int d = 0; d <= 2 * PAD; d++) { double q = 0; for (int s = 0; s < 3; s++) { cf c = 0; double e = 0; for (int k = 0; k < SYM; k++) { const cf a = y[size_t(d + LEAD + s * SYM + k)]; c += a * std::conj(w[size_t(LEAD + s * SYM + k)]); e += std::norm(a); } q += e > 0 ? std::abs(c) / std::sqrt(e * SYM) : 0; } if (q > m) { m = q; at = d; } }
    m /= 3 * std::sqrt([&] { double e = 0; for (int k = 0; k < SYM; k++) e += std::norm(w[size_t(LEAD + k)]); return e / SYM; }()); top = std::max(top, m); if (m < .5) continue;
    std::vector<std::array<cf, 512>> g(9); cf turn = 0; for (int s = 0; s < 9; s++) { std::copy_n(&y[size_t(at + LEAD + s * SYM + 64 - 6)], 512, g[size_t(s)].begin()); fft(g[size_t(s)].data()); }
    for (int s = 0; s < 2; s++) for (int k = 0; k < 512; k++) if (std::abs(ref[size_t(s)][size_t(k)]) > 1 && std::abs(ref[size_t(s + 1)][size_t(k)]) > 1) turn += g[size_t(s + 1)][size_t(k)] * std::conj(ref[size_t(s + 1)][size_t(k)]) * std::conj(g[size_t(s)][size_t(k)] * std::conj(ref[size_t(s)][size_t(k)]));
    // The phase goes on turning a little: follow it from symbol to symbol by the decisions themselves.
    const double step = std::arg(turn); double phase = step;
    std::array<cf, 512> H; H.fill(0); for (int s = 0; s < 3; s++) for (int k = 0; k < 512; k++) if (std::abs(ref[size_t(s)][size_t(k)]) > 1) { const cf a = g[size_t(s)][size_t(k)] * std::conj(ref[size_t(s)][size_t(k)]); H[size_t(k)] += a * std::polar(1.f, float(-step * (s - 1))); }
    int n = 0, bad = 0, number = -1; std::vector<int> off(signs.size()); static const cf Q[4] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    { const auto R = H; for (int k = -216; k <= 216; k++) { if (!k) continue; cf c = 0; for (int q = std::max(-216, k - 3); q <= std::min(216, k + 3); q++) c += R[size_t(q & 511)]; H[size_t(k & 511)] = c; } }
    for (int s = 3; s < 9; s++) { phase += step; for (int it = 0; it < 3; it++) { cf c = 0; for (int k = 0; k < 512; k++) if (std::abs(ref[size_t(s)][size_t(k)]) > 1) { const cf z = g[size_t(s)][size_t(k)] * std::conj(H[size_t(k)]) * std::conj(Q[(s - 2) & 3]) * std::polar(1.f, float(-phase)); c += z.real() < 0 ? -z : z; } phase += std::arg(c); }
      for (int k = 0; k < 512; k++) if (std::abs(ref[size_t(s)][size_t(k)]) > 1) { const cf z = g[size_t(s)][size_t(k)] * std::conj(H[size_t(k)]) * std::polar(1.f, float(-phase)); n++; const bool no = (z * std::conj(ref[size_t(s)][size_t(k)])).real() < 0; bad += no; for (size_t c = 0; c < off.size(); c++) off[c] += no != signs[c][size_t(s - 3)][size_t(k)]; } }
    if (!off.empty()) { number = int(std::min_element(off.begin(), off.end()) - off.begin()); bad = off[size_t(number)]; }
    const double b = double(bad) / std::max(n, 1); sum += b; best = std::min(best, b); hit++; if (list) list->back().hit = b < .15, list->back().number = number; times.push_back(p.at); if (p.seed >= 0) seeds[p.seed]++; if (hit <= 12 && !quiet) std::printf("match           %.1f ms: likeness %.2f, %d of %d bits wrong (%.1f %%)\n", p.at, m, bad, n, 100 * b); }
  if (quiet) return 0;
  std::printf("signal          %d packets, %d with the goggles' signal in them, best likeness %.2f\n", all, hit, top); if (times.size() > 1) { std::vector<double> d; for (size_t i = 1; i < times.size(); i++) d.push_back(times[i] - times[i - 1]); std::nth_element(d.begin(), d.begin() + long(d.size() / 2), d.end()); std::printf("spacing         %.2f ms in the middle\n", d[d.size() / 2]); }
  std::printf("RESULT: signal packets %d hits %d wrong %.1f\n", all, hit, hit ? 100 * sum / hit : 100.); return 0;
}
// The question of the timing test: did every packet of the second part carry the signal, and did they come on time? The first part, 3 ms apart, tries one place of the scrambler after the other:
// where its hits are says how far the prediction is off. The second part has the rhythm of a real link, 7.163 ms or three times that.
inline int beat(const std::vector<avrx::ci16> &in, const std::vector<Packet> &v, const std::vector<cf> &w, double hz) {
  std::vector<Sent> l; beacons(in, v, w, hz, &l); constexpr double A = 3, B = 7.163; auto near = [](double d, double p, int most) { const double k = std::round(d / p); return k >= 1 && k <= most && std::abs(d - k * p) < .3; };
  // A packet belongs to the part whose rhythm its neighbours have. 3 x 7.163 is far from every multiple of 3 that is short enough to count.
  int a = 0, ahit = 0, b = 0, bhit = 0, late = 0, run = 0, longest = 0; size_t first = l.size(); for (size_t i = 0; i + 2 < l.size() && first == l.size(); i++) if (near(l[i + 1].at - l[i].at, B, 3) && near(l[i + 2].at - l[i + 1].at, B, 3) && l[i + 1].at - l[i].at > 6.5 && l[i + 2].at - l[i + 1].at > 6.5 && !near(l[i + 1].at - l[i].at, A, 7)) first = i;
  std::vector<double> off; double worst = 0; std::string places; double t0 = -1; for (size_t i = 0; i < first; i++) { if (i + 1 < l.size() && t0 < 0 && near(l[i + 1].at - l[i].at, A, 2)) t0 = l[i].at; if (t0 < 0) continue; if (i && a < 10 && l[i].at - l[i - 1].at > 9.5) { t0 = l[i].at; a = ahit = 0; places.clear(); } a++; if (l[i].hit) { ahit++; places += " " + std::to_string(int(std::lround((l[i].at - t0) / A))); } }
  for (size_t i = first; i < l.size(); i++) { b++; bhit += l[i].hit; bool ok = true; if (i > first) { const double d = l[i].at - l[i - 1].at, k = std::max(1., std::round(d / B)), e = (d - k * B) * 1e3; off.push_back(std::abs(e)); worst = std::max(worst, std::abs(e)); late += std::abs(e) > 20; ok = std::abs(e) <= 20 && k <= 3; } run = l[i].hit && ok ? run + 1 : l[i].hit; longest = std::max(longest, run); }
  double mid = 0; if (!off.empty()) { std::nth_element(off.begin(), off.begin() + long(off.size() / 2), off.end()); mid = off[off.size() / 2]; }
  std::printf("first part      %d packets, %d with the signal, at places%s\nsecond part     %d packets, %d with the signal; %.1f us off in the middle, %.0f at worst, %d more than 20 us; longest run %d\n", a, ahit, places.empty() ? " -" : places.c_str(), b, bhit, mid, worst, late, longest);
  std::printf("RESULT: beat tried %d found %d heard %d right %d late %d middle %.1f run %d\n", a, ahit, b, bhit, late, mid, longest); return 0;
}
}  // namespace wlan
