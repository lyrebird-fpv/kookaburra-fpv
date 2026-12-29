// SPDX-License-Identifier: GPL-2.0-only
// The quick way through a burst whose place is known, for the goggles' Cortex-A55: half-precision floats, eight at a time (plain floats on a PC).
// Same signal and same steps as AVATAR-OPENRX's decoder.h (one antenna, the VTX's second port silent), less exact where it does not show. Says no when
// something is unusual; then decoder.h does the burst. Input: 27 MS/s, two int16 a sample.
#pragma once
#include <chrono>
#include <memory>
#include "../third_party/decoder.h"
namespace avrx {
#if defined(__aarch64__)
typedef __fp16 hf;
#else
typedef float hf;
#endif
typedef hf hv __attribute__((vector_size(8 * sizeof(hf))));
struct ci16 { int16_t re, im; };
static inline hv ld(const hf *p) { hv v; __builtin_memcpy(&v, p, sizeof v); return v; }
static inline void st(hf *p, hv v) { __builtin_memcpy(p, &v, sizeof v); }
static inline hv all(float x) { const hf h = hf(x); return hv{h, h, h, h, h, h, h, h}; }
#if defined(__aarch64__)
static inline hv vab(hv a) { return (hv)vabsq_f16((float16x8_t)a); }
static inline hv vmn(hv a, hv b) { return (hv)vminq_f16((float16x8_t)a, (float16x8_t)b); }
static inline hv vmx(hv a, hv b) { return (hv)vmaxq_f16((float16x8_t)a, (float16x8_t)b); }
static inline hv vinv(hv a) { const float16x8_t x = (float16x8_t)a; float16x8_t e = vrecpeq_f16(x); e = vmulq_f16(e, vrecpsq_f16(x, e)); return (hv)e; }
static inline hv vsgn(hv m, hv s) { return (hv)vbslq_f16(vdupq_n_u16(0x8000), (float16x8_t)s, (float16x8_t)m); }          // |m| with the sign of s
static inline hv pairs(hv a, hv b) { return (hv)vpaddq_f16((float16x8_t)a, (float16x8_t)b); }
#else
static inline hv vab(hv a) { for (int i = 0; i < 8; i++) a[i] = std::fabs(a[i]); return a; }
static inline hv vmn(hv a, hv b) { return a < b ? a : b; }
static inline hv vmx(hv a, hv b) { return a > b ? a : b; }
static inline hv vinv(hv a) { return all(1) / a; }
static inline hv vsgn(hv m, hv s) { for (int i = 0; i < 8; i++) m[i] = std::copysign(m[i], s[i]); return m; }
static inline hv pairs(hv a, hv b) { return __builtin_shufflevector(a, b, 0, 2, 4, 6, 8, 10, 12, 14) + __builtin_shufflevector(a, b, 1, 3, 5, 7, 9, 11, 13, 15); }
#endif
static inline float sum(hv v) { float s = 0; for (int i = 0; i < 8; i++) s += float(v[i]); return s; }

// 2048 points forward, separate parts: one radix-8 pass, then four radix-4 passes, so that every inner loop has whole vectors.
struct FastFft {
  static constexpr int N = 2048; alignas(16) hf w8r[7][256], w8i[7][256]; hf w4r[4][3][64], w4i[4][3][64];
  FastFft() {
    for (int k = 1; k < 8; k++) for (int p = 0; p < 256; p++) { w8r[k - 1][p] = hf(std::cos(-2 * M_PI * k * p / 2048)); w8i[k - 1][p] = hf(std::sin(-2 * M_PI * k * p / 2048)); }
    for (int t = 0, n = 256; t < 4; t++, n /= 4) for (int k = 1; k < 4; k++) for (int p = 0; p < n / 4; p++) { w4r[t][k - 1][p] = hf(std::cos(-2 * M_PI * k * p / n)); w4i[t][k - 1][p] = hf(std::sin(-2 * M_PI * k * p / n)); }
  }
  static inline void tr8(hv *v) {
    hv a[8], b[8];
    for (int i = 0; i < 4; i++) { a[2 * i] = __builtin_shufflevector(v[2 * i], v[2 * i + 1], 0, 8, 2, 10, 4, 12, 6, 14); a[2 * i + 1] = __builtin_shufflevector(v[2 * i], v[2 * i + 1], 1, 9, 3, 11, 5, 13, 7, 15); }
    for (int i = 0; i < 8; i += 4) for (int j = 0; j < 2; j++) { b[i + j] = __builtin_shufflevector(a[i + j], a[i + j + 2], 0, 1, 8, 9, 4, 5, 12, 13); b[i + j + 2] = __builtin_shufflevector(a[i + j], a[i + j + 2], 2, 3, 10, 11, 6, 7, 14, 15); }
    for (int i = 0; i < 4; i++) { v[i] = __builtin_shufflevector(b[i], b[i + 4], 0, 1, 2, 3, 8, 9, 10, 11); v[i + 4] = __builtin_shufflevector(b[i], b[i + 4], 4, 5, 6, 7, 12, 13, 14, 15); }
  }
  // xr, xi are used up; the result is in yr, yi after five passes.
  void run(hf *xr, hf *xi, hf *yr, hf *yi) const {
    const hv h = all(.70710678f);
    for (int p = 0; p < 256; p += 8) {
      hv r[8], i[8], a[8], b[8]; for (int k = 0; k < 8; k++) { r[k] = ld(xr + p + 256 * k); i[k] = ld(xi + p + 256 * k); }
      for (int k = 0; k < 4; k++) { a[k] = r[k] + r[k + 4]; b[k] = i[k] + i[k + 4]; a[k + 4] = r[k] - r[k + 4]; b[k + 4] = i[k] - i[k + 4]; }
      const hv e0 = a[0] + a[2], f0 = b[0] + b[2], e1 = a[0] - a[2], f1 = b[0] - b[2], e2 = a[1] + a[3], f2 = b[1] + b[3], e3 = b[1] - b[3], f3 = a[3] - a[1];
      const hv c5 = (a[5] + b[5]) * h, d5 = (b[5] - a[5]) * h, c7 = (b[7] - a[7]) * h, d7 = (-a[7] - b[7]) * h, c6 = b[6], d6 = -a[6];
      const hv g0 = a[4] + c6, k0 = b[4] + d6, g1 = a[4] - c6, k1 = b[4] - d6, g2 = c5 + c7, k2 = d5 + d7, g3 = d5 - d7, k3 = c7 - c5;
      hv ur[8] = {e0 + e2, g0 + g2, e1 + e3, g1 + g3, e0 - e2, g0 - g2, e1 - e3, g1 - g3}, ui[8] = {f0 + f2, k0 + k2, f1 + f3, k1 + k3, f0 - f2, k0 - k2, f1 - f3, k1 - k3};
      for (int k = 1; k < 8; k++) { const hv c = ld(w8r[k - 1] + p), s = ld(w8i[k - 1] + p), t = ur[k] * c - ui[k] * s; ui[k] = ur[k] * s + ui[k] * c; ur[k] = t; }
      tr8(ur); tr8(ui); for (int k = 0; k < 8; k++) { st(yr + 8 * (p + k), ur[k]); st(yi + 8 * (p + k), ui[k]); }
    }
    hf *ar = yr, *ai = yi, *br = xr, *bi = xi;
    for (int t = 0, n = 256, s = 8; t < 4; t++, n /= 4, s *= 4) {
      const int q4 = n / 4;
      for (int p = 0; p < q4; p++) {
        const hv c1 = all(w4r[t][0][p]), s1 = all(w4i[t][0][p]), c2 = all(w4r[t][1][p]), s2 = all(w4i[t][1][p]), c3 = all(w4r[t][2][p]), s3 = all(w4i[t][2][p]);
        const hf *pr = ar + s * p, *pi = ai + s * p; hf *or_ = br + 4 * s * p, *oi = bi + 4 * s * p; const int d = s * q4;
        for (int q = 0; q < s; q += 8) {
          const hv r0 = ld(pr + q), i0 = ld(pi + q), r1 = ld(pr + q + d), i1 = ld(pi + q + d), r2 = ld(pr + q + 2 * d), i2 = ld(pi + q + 2 * d), r3 = ld(pr + q + 3 * d), i3 = ld(pi + q + 3 * d);
          const hv a = r0 + r2, b = i0 + i2, c = r0 - r2, e = i0 - i2, f = r1 + r3, g = i1 + i3, u = i1 - i3, v = r3 - r1;
          st(or_ + q, a + f); st(oi + q, b + g); const hv x1 = c + u, y1 = e + v, x2 = a - f, y2 = b - g, x3 = c - u, y3 = e - v;
          if (p) { st(or_ + q + s, x1 * c1 - y1 * s1); st(oi + q + s, x1 * s1 + y1 * c1); st(or_ + q + 2 * s, x2 * c2 - y2 * s2); st(oi + q + 2 * s, x2 * s2 + y2 * c2); st(or_ + q + 3 * s, x3 * c3 - y3 * s3); st(oi + q + 3 * s, x3 * s3 + y3 * c3); }
          else { st(or_ + q + s, x1); st(oi + q + s, y1); st(or_ + q + 2 * s, x2); st(oi + q + 2 * s, y2); st(or_ + q + 3 * s, x3); st(oi + q + 3 * s, y3); }
        }
      }
      std::swap(ar, br); std::swap(ai, bi);
    }
  }
};

// What all threads share.
struct FastTables {
  // The resampler's 8 taps: the images from 17 MHz on are 34 dB down or more, the band edge 0.9 dB, which the channel estimate takes back. taps and step (input places after a period's start) go by output, for two periods.
  static constexpr int UP = 112, DN = 135, TP = 8, LINE = 64; static constexpr int line(int M) { return M == 2 ? 32 : LINE; }      // QPSK has 16 codewords: rows of half the length, and half the memory to go through
  const Tables &T; const Decoder &D; FastFft fft; alignas(16) hf taps[2 * UP][TP]; int32_t step[2 * UP]; std::vector<hf> sign; std::vector<uint32_t> take[3]; std::vector<uint8_t> pn; std::vector<uint16_t> edge; int bitat[1152]; float fitc[9]; struct Run { int from, n, edges; }; std::vector<Run> runs;
  FastTables(const Tables &t, const Decoder &d) : T(t), D(d), sign(1800), pn(48 * 144), edge(t.edge.begin(), t.edge.end()) {
    for (int j = 0; j < 2 * UP; j++) { const int p = j * DN % UP; double s = 0, h[TP]; for (int k = 0; k < TP; k++) { const double x = k - (TP / 2 - 1) - double(p) / UP, w = x / (TP / 2.), a = M_PI * x * .9; h[k] = (std::abs(a) < 1e-9 ? 1 : std::sin(a) / a) * (std::abs(w) < 1 ? bessel0(2.5 * std::sqrt(1 - w * w)) / bessel0(2.5) : 0); s += h[k]; } for (int k = 0; k < TP; k++) taps[j][k] = hf(h[k] / s); }
    for (int j = 0; j < 2 * UP; j++) step[j] = j * DN / UP;
    for (int y = 0; y < 1800; y++) sign[y] = hf(T.A[(2653 - y + 2047) % 2047] ? -1 : 1);
    // From one codeword to the next every bit sits the same 18432 / words carriers on. So the bits lie in 2304 rows of one byte a codeword (see words()), and codeword w has bit i in row at[i], byte (first[i] + w) mod words.
    for (int M = 2; M <= 6; M += 2) { const auto &ga = M == 6 ? T.gather : D.gather_of(M); const int W = 8 * M, S = 2304 / M; auto &g = take[M / 2 - 1]; g.resize(size_t(W / 16) * 2304);
      auto place = [&](int w, int i) { const int o = ga[size_t(w) * 2304 + i], in = o % (ND * M); return std::pair<int, int>(o / (ND * M) * 1536 + 1535 - in / M, in % M); };
      for (int i = 0; i < 2304; i++) { const auto a = place(0, i); for (int w = 0; w < W; w++) if (place(w, i) != std::pair<int, int>((a.first + w * S) % 18432, a.second)) throw std::runtime_error("the interleaver is not regular");
        for (int h = 0; h < W / 16; h++) g[size_t(h) * 2304 + i] = uint32_t((a.second * S + a.first % S) * line(M) + (a.first / S + 16 * h) % W); } }
    for (int k = 0; k < 48 * 1152; k++) pn[k >> 3] |= uint8_t(T.seq[(5097 + k) % 32767] << (7 - (k & 7)));
    for (int c = 0; c < 1152; c++) { const int k = T.start[c + 1] - T.start[c]; if (k != 6 && k != 7) throw std::runtime_error("an unknown code"); if (runs.empty() || runs.back().edges != k) runs.push_back({c, 0, k}); runs.back().n++; }
    for (int b = 0; b < 1152; b++) bitat[b] = b / 96 * 96 + (b % 96 + 1) % 96;
    for (int k = 0; k < 9; k++) fitc[k] = D.sgc[20][k];
  }
};

struct Stages { double t[6] = {}; static const char *name(int i) { static const char *const n[6] = {"find", "resample", "fft", "equalise", "bits", "ldpc"}; return n[i]; } };

// Samples as the radio sends them, 6 + 6 bits, two in three bytes, from an even one on. Each of the radio's frames has a scale of its own: piece k goes up to sample `to`.
struct Packed { struct Piece { int64_t to; int sh; }; const uint8_t *p = nullptr; int n = 0; Piece piece[24]; };

// Samples as this radio program gives them: 22.4 MS/s, which is the VTX's own rate, 16 + 16 bits. Nothing has to be resampled. Places in them are the decoder's own.
struct Native { const ci16 *p = nullptr; };

class FastDecoder {
  static constexpr int LOOK = 48, W = 2 * LOOK + CP, G = 16, KN = 1729, TP = FastTables::TP; static constexpr double FS = 22.4e6;
  const FastTables &F; const Tables &T;
  alignas(16) hf cr[2640], ci[2640];  alignas(16) hf  ar[N], ai[N], fr[N], fi[N], rr[N], ri[N], zr[12][KN + 7], zi[12][KN + 7], tr[KN + 7], ti[KN + 7];
  alignas(16) hf sr[12 * ND + 8], si[12 * ND + 8], llr[ND * 6 + 8]; float flo[12][64]; alignas(16) int8_t q[12 * ND * 6], rows[2304 * FastTables::LINE]; float scale[7] = {};
  std::vector<b16> tot = std::vector<b16>(2304), msg; uint8_t packed[48][144];
  using Clock = std::chrono::steady_clock; Clock::time_point mark; void lap(int i) { const auto n = Clock::now(); st_.t[i] += std::chrono::duration<double>(n - mark).count(); mark = n; }
public:
  Stages st_; int lay = 1; /* pilots: 1 two antennas with one silent, 0 one antenna; as in decoder.h */ int ITER = 25; bool skim = false /* of a burst whose first block shows no pilots the rest is not looked at: for the search */, only = false, robust = false, hint_bpsk = false; /* only: no other modulation than the hint is tried; robust: the last burst was BPSK, as a VTX answers before it has a link: not for this decoder, and so not tried */ float gain = 1, dcr = 0, dci = 0;
  explicit FastDecoder(const FastTables &f) : F(f), T(f.T), msg(f.edge.size()) {}

  // len samples from i0 on to cr, ci: scaled, without DC. Returns where the first one is in them (0 or 1).
  int fetch(const ci16 *in, int64_t i0, int len) {
    const int16_t *p = &in[i0].re;
#if defined(__aarch64__)
    const float16x8_t g = vdupq_n_f16(__fp16(gain)), dr = vdupq_n_f16(__fp16(dcr * gain)), di = vdupq_n_f16(__fp16(dci * gain));
    for (int i = 0; i < len; i += 8) { const int16x8x2_t v = vld2q_s16(p + 2 * i); vst1q_f16(cr + i, vfmsq_f16(vnegq_f16(dr), vnegq_f16(vcvtq_f16_s16(v.val[0])), g)); vst1q_f16(ci + i, vfmsq_f16(vnegq_f16(di), vnegq_f16(vcvtq_f16_s16(v.val[1])), g)); }
#else
    for (int i = 0; i < len; i++) { cr[i] = (p[2 * i] - dcr) * gain; ci[i] = (p[2 * i + 1] - dci) * gain; }
#endif
    return 0; }
  int fetch(const Packed &in, int64_t i0, int len) {
    const int odd = int(i0 & 1); const int64_t a0 = i0 - odd, e = i0 + len; int k = 0; while (k + 1 < in.n && in.piece[k].to <= a0) k++;
    for (int64_t a = a0; a < e;) { const int64_t to = k + 1 < in.n ? std::min(e, in.piece[k].to) : e; const float sc = float(1 << in.piece[k].sh); k++;       // a value x of 6 bits means (2 x + 1) * sc
      const uint8_t *p = in.p + a / 2 * 3; hf *re = cr + (a - a0), *im = ci + (a - a0); const int n = int(to - a);
#if defined(__aarch64__)
      const float16x8_t g = vdupq_n_f16(__fp16(.5f * sc * gain)), br = vdupq_n_f16(__fp16((sc - dcr) * gain)), bi = vdupq_n_f16(__fp16((sc - dci) * gain)); const uint8x16_t m = vdupq_n_u8(0xfc);
      for (int i = 0; i < n; i += 32, p += 48) { const uint8x16x3_t b = vld3q_u8(p);
        const uint8x16_t x = vshlq_n_u8(b.val[0], 2), y = vandq_u8(vorrq_u8(vshrq_n_u8(b.val[0], 4), vshlq_n_u8(b.val[1], 4)), m), z = vandq_u8(vorrq_u8(vshrq_n_u8(b.val[1], 2), vshlq_n_u8(b.val[2], 6)), m), w = vandq_u8(b.val[2], m);      // re, im, re, im: 4 x each
        const int8x16x2_t u = vzipq_s8(vreinterpretq_s8_u8(x), vreinterpretq_s8_u8(z)), v = vzipq_s8(vreinterpretq_s8_u8(y), vreinterpretq_s8_u8(w));
        auto put = [&](hf *o, float16x8_t c, int8x8_t t) { vst1q_f16(o, vfmaq_f16(c, vcvtq_f16_s16(vmovl_s8(t)), g)); };
        put(re + i, br, vget_low_s8(u.val[0])); put(re + i + 8, br, vget_high_s8(u.val[0])); put(re + i + 16, br, vget_low_s8(u.val[1])); put(re + i + 24, br, vget_high_s8(u.val[1]));
        put(im + i, bi, vget_low_s8(v.val[0])); put(im + i + 8, bi, vget_high_s8(v.val[0])); put(im + i + 16, bi, vget_low_s8(v.val[1])); put(im + i + 24, bi, vget_high_s8(v.val[1])); }
#else
      auto val = [&](uint32_t t) { t &= 63; return float(2 * (t >= 32 ? int(t) - 64 : int(t)) + 1) * sc; };
      for (int i = 0; i < n; i += 2, p += 3) { const uint32_t t = uint32_t(p[0] | p[1] << 8 | p[2] << 16); re[i] = (val(t) - dcr) * gain; im[i] = (val(t >> 6) - dci) * gain; re[i + 1] = (val(t >> 12) - dcr) * gain; im[i + 1] = (val(t >> 18) - dci) * gain; }
#endif
      a = to; }
    return odd; }
  // The mean and the power of the burst.
  void level(const ci16 *in, int64_t a, int len, double &mr, double &mi, double &pw) const {
    int64_t sr_ = 0, si_ = 0; double e = 0; const int16_t *p = &in[a].re; len = len / 64 * 64;
    for (int i = 0; i < len; i += 64) { int32_t x = 0, y = 0; uint32_t z = 0; for (int k = 0; k < 64; k++) { const int32_t u = p[2 * (i + k)], v = p[2 * (i + k) + 1]; x += u; y += v; z += (uint32_t(u * u) + uint32_t(v * v)) >> 4; } sr_ += x; si_ += y; e += z; }
    mr = double(sr_) / len; mi = double(si_) / len; pw = e * 16 / len - mr * mr - mi * mi; }
  void level(const Packed &in, int64_t a, int len, double &mr, double &mi, double &pw) const {      // of every sixteenth stretch of 64 samples
    double x = 0, y = 0, e = 0, cnt = 0; int k = 0; a &= ~int64_t(1);
    for (int64_t i = a; i + 64 <= a + len; i += 1024) { while (k + 1 < in.n && in.piece[k].to <= i) k++; if (k + 1 < in.n && in.piece[k].to < i + 64) continue; const uint8_t *p = in.p + i / 2 * 3; int32_t u = 0, v = 0, z = 0;
      for (int j = 0; j < 32; j++) { const uint32_t t = uint32_t(p[3 * j] | p[3 * j + 1] << 8 | p[3 * j + 2] << 16); const int32_t a1 = (int32_t(t << 26) >> 26) * 2 + 1, b1 = (int32_t(t << 20) >> 26) * 2 + 1, a2 = (int32_t(t << 14) >> 26) * 2 + 1, b2 = (int32_t(t << 8) >> 26) * 2 + 1; u += a1 + a2; v += b1 + b2; z += a1 * a1 + b1 * b1 + a2 * a2 + b2 * b2; }
      const double sc = double(1 << in.piece[k].sh); x += u * sc; y += v * sc; e += z * sc * sc; cnt += 64; }
    if (!cnt) { mr = mi = pw = 0; return; } mr = x / cnt; mi = y / cnt; pw = e / cnt - mr * mr - mi * mi; }

  template <class S> static int64_t pos(const S &, int64_t a) { return a * 135 / 112; } static int64_t pos(const Native &, int64_t a) { return a; }      // a place at 22.4 MS/s in the input
  void level(const Native &in, int64_t a, int len, double &mr, double &mi, double &pw) const {      // of every sixteenth stretch of 64 samples
    int64_t x = 0, y = 0; double e = 0, cnt = 0; for (int64_t i = a; i + 64 <= a + len; i += 1024) { const int16_t *p = &in.p[i].re; int32_t u = 0, v = 0; uint32_t z = 0; for (int k = 0; k < 64; k++) { const int32_t r = p[2 * k], q = p[2 * k + 1]; u += r; v += q; z += (uint32_t(r * r) + uint32_t(q * q)) >> 4; } x += u; y += v; e += z; cnt += 64; }
    if (!cnt) { mr = mi = pw = 0; return; } mr = double(x) / cnt; mi = double(y) / cnt; pw = e * 16 / cnt - mr * mr - mi * mi; }
  void resample(const Native &in, int64_t o0, int m, hf *re, hf *im) {      // only scaled, without DC
    const int16_t *p = &in.p[o0].re;
#if defined(__aarch64__)
    const float16x8_t g = vdupq_n_f16(__fp16(gain)), dr = vdupq_n_f16(__fp16(-dcr * gain)), di = vdupq_n_f16(__fp16(-dci * gain));
    for (int i = 0; i < m; i += 8) { const int16x8x2_t v = vld2q_s16(p + 2 * i); vst1q_f16(re + i, vfmaq_f16(dr, vcvtq_f16_s16(v.val[0]), g)); vst1q_f16(im + i, vfmaq_f16(di, vcvtq_f16_s16(v.val[1]), g)); }
#else
    for (int i = 0; i < m; i++) { re[i] = (p[2 * i] - dcr) * gain; im[i] = (p[2 * i + 1] - dci) * gain; }
#endif
  }
  // m samples at 22.4 MS/s from place o0 of the 27 MS/s input, scaled, without DC.
  template <class S> void resample(const S &in, int64_t o0, int m, hf *re, hf *im) {
    const int64_t u0 = o0 * FastTables::DN, i0 = u0 / FastTables::UP - (TP / 2 - 1); const int len = m * FastTables::DN / FastTables::UP + TP + 2, sh = fetch(in, i0, len);
    // Output o0 + j reads input step[o] + ... with o = (o0 + j) mod 112 and the tap row o * 135 mod 112. Four outputs at a time: eight sums that do not wait for each other.
    int o = int(o0 % FastTables::UP); const hf *x0 = cr + sh - FastTables::DN * o / FastTables::UP, *y0 = ci + sh - FastTables::DN * o / FastTables::UP;
    for (int j = 0; j < m; j += 8) { hv s4[4]; const int32_t *sp = F.step + o; const hf *c = F.taps[o];
      for (int h = 0; h < 2; h++, sp += 4, c += 4 * TP) {
        const hv w0 = ld(c), w1 = ld(c + 8), w2 = ld(c + 16), w3 = ld(c + 24); const int32_t a = sp[0], b = sp[1], d = sp[2], e = sp[3];
        s4[2 * h] = pairs(pairs(ld(x0 + a) * w0, ld(x0 + b) * w1), pairs(ld(x0 + d) * w2, ld(x0 + e) * w3)); s4[2 * h + 1] = pairs(pairs(ld(y0 + a) * w0, ld(y0 + b) * w1), pairs(ld(y0 + d) * w2, ld(y0 + e) * w3)); }
      st(re + j, pairs(s4[0], s4[2])); st(im + j, pairs(s4[1], s4[3])); o += 8; if (o >= FastTables::UP) { o -= FastTables::UP; x0 += FastTables::DN; y0 += FastTables::DN; } }
  }

  // Where a burst is and how its carrier lies: found once, then its four blocks can be read by four threads.
  struct Place { float cp = 0, rms = 0, gain = 1, dcr = 0, dci = 0; int64_t a0 = 0; double cfo = 0; int b = 0; };
  static constexpr int HEAD = 13;                                              // early: symbols that have to be there
  // Expected at place `at` (22.4 MS/s) of in. early: from its first symbols, while the rest is still on its way; quick: the bursts before were clear and in their places. 1 found, 0 nothing there, -1 not for this way.
  template <class S> int locate(const S &in, int64_t at, double carrier, bool quick, bool early, Place &P) {
    mark = Clock::now();
    { double mr, mi, pw; level(in, pos(in, at), int(pos(in, (early ? HEAD : ROWS) * L)), mr, mi, pw); dcr = float(mr); dci = float(mi); if (pw <= 0) return 0; P.rms = float(std::sqrt(pw)); gain = .125f / P.rms; }
    // Place and carrier from the prefixes of twelve symbols; while all goes well, of six, and not so far to the sides
    const int LK = quick ? 16 : LOOK, WK = 2 * LK + CP;
    float kr[W] = {}, ki[W] = {}, ke[W] = {}; alignas(16) hf pr[W + 8], pi[W + 8], qr[W + 8], qi[W + 8];
    for (int j = 1, st_ep = (quick ? 2 : 1) * (early ? 1 : 4); j <= (early ? 12 : 48); j += st_ep) { const int64_t o = at - LK + j * L; resample(in, o, WK, pr, pi); resample(in, o + N, WK, qr, qi);
      for (int i = 0; i < WK; i++) { const float a = pr[i], b = pi[i], c = qr[i], d = qi[i]; kr[i] += a * c + b * d; ki[i] += b * c - a * d; ke[i] += .5f * (a * a + b * b + c * c + d * d); } }
    float xr = 0, xi = 0, xe = 0, best = 0, br = 0, bi = 0; int t0 = 0; for (int i = 0; i < CP; i++) { xr += kr[i]; xi += ki[i]; xe += ke[i]; }
    for (int i = 0;; i++) { const float v = std::sqrt(xr * xr + xi * xi) / std::max(xe, 1e-20f); if (v > best) { best = v; t0 = i; br = xr; bi = xi; } if (i == 2 * LK) break; xr += kr[i + CP] - kr[i]; xi += ki[i + CP] - ki[i]; xe += ke[i + CP] - ke[i]; }
    P.cp = best; lap(0); if (best < .3f) return 0;
    if (t0 == 0 || t0 == 2 * LK) return -1;
    P.a0 = at - LK + t0; const double cfo = -std::atan2(double(bi), double(br)) / (2 * M_PI); P.cfo = cfo; P.b = int(std::lround(carrier - cfo)); P.gain = gain; P.dcr = dcr; P.dci = dci; return 1;     // in carrier steps
  }
  // Block g (0 to 3) of a burst that has been found. 1: B is the result, 0: nothing to read in it, -1: not for this way. sync: the pilots are there.
  template <class S> int block(const S &in, const Place &P, int g, int hint, BlockResult &B, float &score, bool &sync) {
    mark = Clock::now(); const int64_t a0 = P.a0; const double cfo = P.cfo; const int b = P.b; gain = P.gain; dcr = P.dcr; dci = P.dci; score = 0; sync = false;
    { std::complex<double> ph = 1, d = std::polar(1., -2 * M_PI * cfo / N); for (int i = 0; i < N; i++) { rr[i] = hf(ph.real()); ri[i] = hf(ph.imag()); ph *= d; } }

      double acr = 0, aci = 0; float e[2] = {0, 0}, sc = 0;
      for (int k = 0; k < 12; k++) { const int r = 2 + 12 * g + k;
        resample(in, a0 + r * L + CP - G, N, ar, ai); for (int i = 0; i < N; i += 8) { const hv x = ld(ar + i), y = ld(ai + i), u = ld(rr + i), v = ld(ri + i); st(ar + i, x * u - y * v); st(ai + i, x * v + y * u); }
        lap(1); F.fft.run(ar, ai, fr, fi);
        for (int o = 0, s = (b - 864) & (N - 1); o < KN;) { const int l = std::min(KN - o, N - s); std::memcpy(zr[k] + o, fr + s, size_t(l) * sizeof(hf)); std::memcpy(zi[k] + o, fi + s, size_t(l) * sizeof(hf)); o += l; s = 0; }
        lap(2);
      }
      // The pilots: which comb is on (the sending antenna changes combs with every symbol), and the slope that the window's place gives. No match: the other layout.
      // Some rows are the same in both, so a middling match is compared with the other one.
      float other = 0; for (int go = 0; go < 3; go++) { acr = aci = 0; e[0] = e[1] = sc = 0; for (int k = 0; k < 12; k++) { const int r = 2 + 12 * g + k, c = first_pilot(lay, r);
        const float *sg = F.D.sg[lay][r]; float pr0 = 0, pi0 = 0, pr1 = 0, pi1 = 0, cr_ = 0, ci_ = 0, en[2] = {0, 0};
        for (int p = 0; p < NP; p += 2) { const float a = float(zr[k][c + 9 * p]) * sg[p], bb = float(zi[k][c + 9 * p]) * sg[p], c1 = float(zr[k][c + 9 * p + 9]) * sg[p + 1], d1 = float(zi[k][c + 9 * p + 9]) * sg[p + 1];
          if (p) { cr_ += a * pr0 + bb * pi0 + c1 * pr1 + d1 * pi1; ci_ += bb * pr0 - a * pi0 + d1 * pr1 - c1 * pi1; } pr0 = a; pi0 = bb; pr1 = c1; pi1 = d1; en[0] += a * a + bb * bb; en[1] += c1 * c1 + d1 * d1; }
        acr += cr_; aci += ci_; sc += std::sqrt(cr_ * cr_ + ci_ * ci_) / std::max(en[0] + en[1], 1e-20f);
        for (int h = 0; h < 2; h++) e[((c + h) & 1) ^ (r & 1)] += en[h];                // pilot h sits on carriers of parity c + h
        }
        if (go == 2 || (!go && sc / 12 >= .6f) || (go && sc >= other)) break; other = sc; lay ^= 1; }
      score = sc / 12; if (sc / 12 < .25f) { lap(3); return 0; }
      const int first = e[1] > e[0]; if (lay && e[first] < 3 * e[!first]) { lap(3); if (sc / 12 < .6f) return -1; sync = true; return 0; }  // both combs on: two antennas send, or this is another place that looks a little like the right one. No video can be read this way, but a VTX is there: it answers like that while it is being looked for
      { const double sl = std::atan2(aci, acr) / 18; std::complex<double> ph = 1, d = std::polar(1., -sl); for (int i = 0; i < KN; i++) { tr[i] = hf(ph.real()); ti[i] = hf(ph.imag()); ph *= d; } }
      for (int k = 0; k < 12; k++) equalise(2 + 12 * g + k, k, first ^ (k & 1));
      lap(3); sync = true;
      if (hint_bpsk) { float x = 0, y = 0; for (int i = 0; i < 2 * ND; i += 8) { const hv a = vmn(vab(ld(sr + i)), all(2)), b = vmn(vab(ld(si + i)), all(2)); x += sum(a * a); y += sum(b * b); } if (std::abs(x - y) > .5f * (x + y)) { robust = true; return 0; } }
      bool any = false;
      for (int t = 0; t < (only ? 1 : 3) && !B.ok; t++) { const int m = t == 0 ? hint : t == 1 ? (hint == 6 ? 4 : 6) : (hint == 2 ? 4 : 2); if (any && B.words) break;
        BlockResult C; C.block = g; C.nsym = 12; C.bits = m; m == 2 ? demap<2>(C) : m == 4 ? demap<4>(C) : demap<6>(C); lap(4); ldpc(C); if (C.words == 8 * m) record(C); lap(5); if (!any || C.words > B.words) B = std::move(C); any = true; }
      
      return 1;
  }
  // A whole burst at place `at` of in[0, n). carrier: of the last good one, in carrier steps. false: not for this way.
  template <class S> bool burst(const S &in, int64_t n, int64_t at, double carrier, int hint, ShotResult &R) {
    R = ShotResult(); robust = false; if (at < 200 || pos(in, at + ROWS * L + 200) + 64 > n) return false;
    Place P; const int f = locate(in, at, carrier, false, false, P); R.cp = P.cp; R.rms[0] = P.rms; if (f <= 0) return !f;
    float score = 0; for (int g = 0; g < 4; g++) { BlockResult B; float sc; bool sy; const int k = block(in, P, g, hint, B, sc, sy); if (k < 0 || (skim && !g && !sy)) return false; score += sc; R.sync |= sy; if (k) { if (B.ok) hint = B.bits; R.blocks.push_back(std::move(B)); } }
    R.score = score / 4 - .15f; R.layout = lay; R.shift = P.b; R.cfo = float((P.cfo + P.b) * FS / N); R.r1 = ROWS - 1; R.sym0 = double(P.a0); return true;
  }

  static int first_pilot(int lay, int r) { return (8 + (lay ? 3 * (r / 2) : 6 * r)) % 9; }

private:
  void equalise(int r, int k, int port) { lay ? equal<1>(r, k, port) : equal<0>(r, k, port); }
  // One symbol: channel from the pilots that are on (96, or all 192 with one antenna), straight lines between them; the carriers go into sr/si in their row's place.
  template <int Y> void equal(int r, int k, int port) {
    constexpr int SP = Y ? 18 : 9, ST = Y ? 2 : 1;
    hf *zr_ = zr[k], *zi_ = zi[k]; const int c = first_pilot(Y, r), o = Y ? port ^ (c & 1) : 0, pr3 = (r - 2) / 2, row = Y ? (2 * pr3 + (((5 >> (pr3 % 3)) & 1) ^ port)) % 12 : (r - 2) % 12, a = pr3 % 3 == 1 ? 1 : -1; const float *sg = F.D.sg[Y][r];
    for (int i = 0; i < KN; i += 8) { const hv x = ld(zr_ + i), y = ld(zi_ + i), u = ld(tr + i), v = ld(ti + i); st(zr_ + i, x * u - y * v); st(zi_ + i, x * v + y * u); }
    constexpr int M = NP / ST; float vr[M], vi[M], hr[M], hi[M]; for (int j = 0; j < M; j++) { const int p = o + ST * j; vr[j] = float(zr_[c + 9 * p]) * sg[p]; vi[j] = float(zi_[c + 9 * p]) * sg[p]; }
    for (int j = 4; j < M - 4; j++) hr[j] = hi[j] = 0;
    for (int t = 0; t < 9; t++) { const float w = F.fitc[t]; for (int j = 4; j < M - 4; j++) { hr[j] += w * vr[j + t - 4]; hi[j] += w * vi[j + t - 4]; } }
    for (int e = 0; e < 8; e++) { const int j = e < 4 ? e : M - 8 + e, lo = e < 4 ? 0 : M - 9; const float *w = F.D.sgc[e < 4 ? j : NP - M + j]; float x = 0, y = 0; for (int t = 0; t < 9; t++) { x += w[t] * vr[lo + t]; y += w[t] * vi[lo + t]; } hr[j] = x; hi[j] = y; }
    float nv = 1e-7f; for (int j = 0; j < M; j++) nv += ((vr[j] - hr[j]) * (vr[j] - hr[j]) + (vi[j] - hi[j]) * (vi[j] - hi[j])) / M;
    alignas(16) hf Hr[KN + 48], Hi[KN + 48]; const int k0 = c + 9 * o; { const hv x = all(hr[0]), y = all(hi[0]); for (int i = 0; i < k0; i += 8) { st(Hr + i, x); st(Hi + i, y); } }
    static const hv t0 = {0, hf(1. / SP), hf(2. / SP), hf(3. / SP), hf(4. / SP), hf(5. / SP), hf(6. / SP), hf(7. / SP)}; const hv t1 = t0 + all(8.f / SP), t2 = t0 + all(16.f / SP);
    for (int j = 0; j < M; j++) { const float dr = j + 1 < M ? hr[j + 1] - hr[j] : 0, di = j + 1 < M ? hi[j + 1] - hi[j] : 0; const hv x = all(hr[j]), y = all(hi[j]), u = all(dr), v = all(di); hf *p = Hr + k0 + SP * j, *q_ = Hi + k0 + SP * j; st(p, x + u * t0); st(p + 8, x + u * t1); st(q_, y + v * t0); st(q_ + 8, y + v * t1); if (Y) { st(p + 16, x + u * t2); st(q_ + 16, y + v * t2); } }
    // divide, unscramble, turn the odd row of a pair back
    const float sn = Y && (r & 1) ? float(port ? -a : a) : 1; const hv sR = all(sn), sI = all(Y && (r & 1) ? -sn : sn); const hf *S = &F.sign[31 - r % 32]; alignas(16) hf iv[KN + 7];
    const hv tiny = all(2e-4f); for (int i = 0; i < KN; i += 8) { const hv x = ld(Hr + i), y = ld(Hi + i), u = ld(zr_ + i), v = ld(zi_ + i), w = vinv(vmx(x * x + y * y, tiny)), g = w * ld(S + i); st(iv + i, w); st(zr_ + i, (u * x + v * y) * g * sR); st(zi_ + i, (v * x - u * y) * g * sI); }
    pack(zr_, c, sr + row * ND, 0); pack(zi_, c, si + row * ND, 0); pack(zr_ + 865, c - 1, sr + row * ND + 768, 0); pack(zi_ + 865, c - 1, si + row * ND + 768, 0);
    for (int h = 0; h < 2; h++) for (int g = 0; g < 32; g++) { const hf *p = iv + 865 * h + 27 * g; flo[row][32 * h + g] = nv / 24 * sum(ld(p) + ld(p + 8) + ld(p + 16)); }
  }
  // 864 carriers without every ninth one (the first pilot is number c)
  static void pack(const hf *p, int c, hf *o, int) { for (int i = 0; i < c; i++) o[i] = p[i]; p += c + 1; o += c; for (int k = 0; k < 95; k++, p += 9, o += 8) st(o, ld(p)); for (int i = 0; i < 8 - c; i++) o[i] = p[i]; }

  // Nearest point's distance gives the noise per 24 carriers; then max-log values, the bits of a carrier 1536 apart.
  // The values go to 8 bits with the scale of the block before (for the first, of this one's first rows); if that was far off, once more.
  template <int M> void demap(BlockResult &B) {
    float sc = scale[M]; if (sc <= 0) sc = 20 / std::max(demap_rows<M>(B, 0, 3, 0), 1e-6f);
    const float mean = demap_rows<M>(B, 0, 12, sc), want = 20 / std::max(mean, 1e-6f); if (want > 1.4f * sc || want < sc / 1.4f) demap_rows<M>(B, 0, 12, want); scale[M] = want;
  }
  // Gives the mean size of the values. sc 0: only that.
  template <int M> float demap_rows(BlockResult &B, int r0, int r1, float sc) {
    constexpr float A = M == 6 ? 6.4807407f : M == 4 ? 3.1622777f : 1.4142136f; constexpr int H = M / 2; const hv one = all(1), two = all(2), four = all(4), a_ = all(A), lim = all(A * A); double mean = 0, ev = 0;
    for (int row = r0; row < r1; row++) {
      float er[66]; const hf *x = sr + row * ND, *y = si + row * ND;
      auto dist = [&](hv v) { v = vab(v * a_); if (M == 6) v = vab(v - four); if (M >= 4) v = vab(v - two); v = v - one; return v * v; };
      for (int g = 0; g < 64; g++) { hv s = all(0); for (int i = 0; i < 24; i += 8) s += vmn(dist(ld(x + 24 * g + i)) + dist(ld(y + 24 * g + i)), lim); er[g + 1] = sum(s) / (24 * A * A); }
      er[0] = er[1]; er[65] = er[64];
      for (int g = 0; g < 64; g++) { const float nl = std::max({.25f * (er[g] + er[g + 2]) + .5f * er[g + 1], flo[row][g], 2e-4f}); ev += er[g + 1]; const hv w = all(1 / (nl * A * A)), cap = all(240); hv m = all(0);
        for (int i = 24 * g; i < 24 * g + 24; i += 8) for (int c = 0; c < 2; c++) { const hv v = ld((c ? y : x) + i) * a_, a = vab(v); hv l[3]; hf *o = llr + c * H * ND + i;
          if (M == 2) l[0] = v * all(-4);
          else { const hv u = a - (M == 4 ? two : four), au = vab(u); const hv e = M == 4 ? au - one : vab(au - two) - one, z = a + one; l[0] = vsgn(z * z - e * e, -v);
            if (M == 4) l[1] = four * u; else { const hv e2 = vab(au - two) - one, z2 = au + one; l[1] = vsgn(z2 * z2 - e2 * e2, u); l[2] = four * (au - two); } }
          for (int h = 0; h < H; h++) { hv t = l[h] * w; if (c || h) t = -t; t = vmx(vmn(t, cap), -cap); st(o + h * ND, t); m += vmn(vab(t), all(60)); } }
        mean += sum(m) / 64; }
      if (sc > 0) quantise(llr, q + row * ND * M, ND * M, sc);
    }
    const int nr = r1 - r0; B.evm = float(10 * std::log10(ev / (64 * nr) + 1e-9)); return float(mean * 64 / (nr * ND * M));
  }
  static void quantise(const hf *l, int8_t *o, int n, float sc) {
#if defined(__aarch64__)
    const float16x8_t s = vdupq_n_f16(__fp16(std::min(sc, 1000.f))), hh = vdupq_n_f16(.5f); const int16x8_t mx = vdupq_n_s16(63), mn = vdupq_n_s16(1);
    for (int i = 0; i < n; i += 16) { int16x8_t t[2]; for (int k = 0; k < 2; k++) { const float16x8_t v = vld1q_f16(l + i + 8 * k); int16x8_t z = vcvtq_s16_f16(vfmaq_f16(hh, vabsq_f16(v), s)); z = vmaxq_s16(vminq_s16(z, mx), mn); const int16x8_t g = vshrq_n_s16(vreinterpretq_s16_f16(v), 15); t[k] = vsubq_s16(veorq_s16(z, g), g); } vst1q_s8(o + i, vcombine_s8(vmovn_s16(t[0]), vmovn_s16(t[1]))); }
#else
    for (int i = 0; i < n; i++) { const int z = std::clamp(int(std::fabs(l[i]) * sc + .5f), 1, 63); o[i] = int8_t(l[i] < 0 ? -z : z); }
#endif
  }

  // 16 x 16 bytes turned over, the columns from the last to the first
  typedef int8_t bv __attribute__((vector_size(16)));
  static inline void turn(const int8_t *const *in, int8_t *out, int stride) {
    bv a[16], b[16]; for (int i = 0; i < 16; i++) __builtin_memcpy(&a[i], in[i], 16);
    #define LO(x, y) __builtin_shufflevector(x, y, 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23)
    #define HI(x, y) __builtin_shufflevector(x, y, 8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, 15, 31)
    for (int t = 0; t < 4; t++) { bv *x = t & 1 ? b : a, *y = t & 1 ? a : b; for (int i = 0; i < 8; i++) { y[2 * i] = LO(x[i], x[i + 8]); y[2 * i + 1] = HI(x[i], x[i + 8]); } }
    #undef LO
    #undef HI
    for (int i = 0; i < 16; i++) __builtin_memcpy(out + (15 - i) * stride, &a[i], 16);
  }
  // The block's values so that one row has one bit of every codeword (FastTables says which); the first 16 codewords again at a row's end.
  void line_up(int M) {
    const int W = 8 * M, S = 2304 / M; const int LN = FastTables::line(M);
    for (int b = 0; b < M; b++) for (int r = 0; r < S; r += 16) { int8_t *o = rows + size_t(b * S + r) * LN;
      for (int h = 0; h < W; h += 16) { const int8_t *in[16]; for (int k = 0; k < 16; k++) { const int f = (h + k) * S + r; in[k] = q + (f / 1536 * M + b) * ND + 1520 - f % 1536; } turn(in, o + h, LN); }
      for (int i = 0; i < 16; i++) std::memcpy(o + i * LN + W, o + i * LN, 16); }
  }

  // With the right modulation some checks hold already, down to where the code gives up (0.45 fail); else half of them fail. 4096 of them say which.
  bool chance(const uint16_t *E) const {
    alignas(16) int8_t t[16]; int n = 0; for (int c = 0; c < 1152; c += 9) { b16 p = T.target[c] ? v_set(-1) : v_set(0); for (int e = T.start[c]; e < T.start[c + 1]; e++) p = v_xor(p, tot[E[e]]); v_store(t, v_signs(p)); for (int w = 0; w < 16; w++) n += t[w] != 0; }
    for (int c = 4; c < 1152; c += 9) { b16 p = T.target[c] ? v_set(-1) : v_set(0); for (int e = T.start[c]; e < T.start[c + 1]; e++) p = v_xor(p, tot[E[e]]); v_store(t, v_signs(p)); for (int w = 0; w < 16; w++) n += t[w] != 0; }
    return n > 4096 * 47 / 100;
  }
  // The checks come in runs of 96 or more with 6 or 7 bits each.
  template <int NE> bool hold(int c, int n, bool first, const uint16_t *&E, b16 &bad) const {
    const b16 zero = v_set(0); for (int e = c + n; c < e; c++, E += NE) { b16 t = tot[E[0]], p = v_xor(T.target[c] ? v_set(-1) : zero, t), m = v_abs(t); for (int k = 1; k < NE; k++) { t = tot[E[k]]; p = v_xor(p, t); m = v_min(m, v_abs(t)); }
      bad = v_or(bad, v_signs(p)); if (!first) bad = v_or(bad, v_eq(m, zero)); if ((c & 31) == 31 && v_all(bad)) return false; } return true;
  }
  template <int NE, bool FIRST> void round(int c, int n, const uint16_t *&E, b16 *&ms) {
    const b16 cap = v_set(63), zero = v_set(0), minus = v_set(-1); b16 *const to = tot.data();
    for (int e = c + n; c < e; c++, E += NE, ms += NE) { b16 t[NE], ab[NE], m1 = cap, m2 = cap, sg = T.target[c] ? minus : zero;
      #pragma GCC unroll 8
      for (int k = 0; k < NE; k++) { t[k] = FIRST ? to[E[k]] : v_sub(to[E[k]], ms[k]); ab[k] = v_min(v_abs(t[k]), cap); sg = v_xor(sg, t[k]); m2 = v_min(m2, v_max(ab[k], m1)); m1 = v_min(m1, ab[k]); }
      const b16 r1 = v_78(m1), r2 = v_78(m2);
      #pragma GCC unroll 8
      for (int k = 0; k < NE; k++) { const b16 nm = v_neg_if(v_xor(sg, t[k]), v_sel(v_eq(ab[k], m1), r2, r1)); ms[k] = nm; to[E[k]] = v_add(t[k], nm); } }
  }
  void words16(const uint32_t *g, int base, BlockResult &B) {
    const b16 zero = v_set(0); alignas(16) int8_t t16[16]; for (int i = 0; i < 2304; i++) tot[i] = v_load(rows + g[i]);
    b16 bad = zero;
    for (int it = 0;; it++) {
      bad = zero; { const uint16_t *E = F.edge.data(); for (const auto &u : F.runs) if (!(u.edges == 6 ? hold<6>(u.from, u.n, !it, E, bad) : hold<7>(u.from, u.n, !it, E, bad))) break; }
      if (!it && v_all(bad) && chance(F.edge.data())) break;                             // the wrong modulation, or nothing there
      if (!v_any(bad) || it == ITER) break;
      const uint16_t *E = F.edge.data(); b16 *ms = msg.data();
      for (const auto &u : F.runs) { if (it) u.edges == 6 ? round<6, false>(u.from, u.n, E, ms) : round<7, false>(u.from, u.n, E, ms); else u.edges == 6 ? round<6, true>(u.from, u.n, E, ms) : round<7, true>(u.from, u.n, E, ms); }
    }
    v_store(t16, bad); for (int w = 0; w < 16; w++) B.words += !t16[w];
    const b16 one = v_set(1); for (int j = 0; j < 144; j++) { b16 a = zero; for (int k = 0; k < 8; k++) { const b16 s = v_signs(tot[F.bitat[8 * j + k]]); a = v_or(v_dbl(a), v_and(s, one)); } v_store(t16, a); for (int w = 0; w < 16; w++) packed[base + w][j] = uint8_t(t16[w]); }
  }
void ldpc(BlockResult &B) { B.words = 0; line_up(B.bits); for (int g = 0; g < 8 * B.bits; g += 16) words16(F.take[B.bits / 2 - 1].data() + size_t(g / 16) * 2304, g, B); }
  void record(BlockResult &B) const {
    const int nw = 8 * B.bits, nr = nw / 2, turn = B.bits == 6 ? 28 : 0; uint8_t o[24 * 288]; for (int w = 0; w < nw; w++) for (int j = 0; j < 144; j++) o[w * 144 + j] = packed[(w + turn) % nw][j] ^ F.pn[size_t(w) * 144 + j];
    for (int r = 1; r < nr; r++) if (std::memcmp(o, o + r * 288, 8)) return;
    if (o[7] != 0x5a) return;
    const size_t len = size_t(o[1] << 8 | o[2]), off = (uint32_t(o[3]) << 24 | uint32_t(o[4]) << 16 | uint32_t(o[5]) << 8 | o[6]) / 32, all_ = size_t(nr) * 280; if (off + len > all_) return;
    uint8_t d[24 * 280]; for (int r = 0; r < nr; r++) std::memcpy(d + r * 280, o + r * 288 + 8, 280);
    for (size_t i = off + len; i < all_; i++) if (d[i]) return;
    B.rec.seq = o[0]; B.rec.len = int(len); B.rec.data.assign(d + off, d + off + len); B.rec.user.assign(d, d + off); B.ok = true;
  }
};
} // namespace avrx
