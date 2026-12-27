// SPDX-License-Identifier: GPL-2.0-only
// A made-up WS VTX for tests: the decoder's steps backwards (records, scrambler, LDPC, bit order, carriers, pilots, one silent port), in samples only.
#pragma once
#include <random>
#include "../third_party/decoder.h"
namespace avrx {
struct Synth {
  const Tables &T; int lay = 1; /* as in decoder.h */ Decoder d; std::vector<std::vector<uint64_t>> inv; Fft2048 fft;   // inv: inverse of H's parity half
  explicit Synth(const Tables &t) : T(t), d(t), inv(1152, std::vector<uint64_t>(18)) {
    std::vector<std::vector<uint64_t>> a(1152, std::vector<uint64_t>(36));
    for (int c = 0; c < 1152; c++) { for (int e = T.start[c]; e < T.start[c + 1]; e++) if (T.edge[e] >= 1152) a[c][(T.edge[e] - 1152) >> 6] ^= 1ull << ((T.edge[e] - 1152) & 63); a[c][18 + (c >> 6)] |= 1ull << (c & 63); }
    for (int c = 0; c < 1152; c++) { int p = c; while (p < 1152 && !(a[p][c >> 6] >> (c & 63) & 1)) p++; if (p == 1152) throw std::runtime_error("parity half has no inverse"); std::swap(a[p], a[c]);
      for (int r = 0; r < 1152; r++) if (r != c && (a[r][c >> 6] >> (c & 63) & 1)) for (int k = 0; k < 36; k++) a[r][k] ^= a[c][k]; }
    for (int c = 0; c < 1152; c++) for (int k = 0; k < 18; k++) inv[c][k] = a[c][18 + k];
  }
  static int room(int M, size_t user) { return 4 * M * 280 - int(user); }
  // 12 x 1536 points of a block. user's length must be a multiple of 1; the offset field counts it in bits x 4.
  std::vector<cf> block(int M, int seq, const std::vector<uint8_t> &user, const std::vector<uint8_t> &data) {
    const int nw = 8 * M, nr = nw / 2, turn = M == 6 ? 28 : 0; std::vector<uint8_t> o(size_t(nr) * 288), pay(size_t(nr) * 280);
    std::copy(user.begin(), user.end(), pay.begin()); std::copy(data.begin(), data.end(), pay.begin() + long(user.size())); const uint32_t off = uint32_t(user.size()) * 32;
    for (int r = 0; r < nr; r++) { uint8_t *q = &o[size_t(r) * 288]; const uint8_t hd[8] = {uint8_t(seq), uint8_t(data.size() >> 8), uint8_t(data.size()), uint8_t(off >> 24), uint8_t(off >> 16), uint8_t(off >> 8), uint8_t(off), 0x5a}; std::copy(hd, hd + 8, q); std::copy(&pay[size_t(r) * 280], &pay[size_t(r) * 280] + 280, q + 8); }
    std::vector<std::vector<uint8_t>> cw(nw, std::vector<uint8_t>(2304));
    for (int w = 0; w < nw; w++) for (int b = 0; b < 1152; b++) { const size_t k = size_t(w) * 1152 + b; cw[(w + turn) % nw][b / 96 * 96 + (b % 96 + 1) % 96] = uint8_t((o[k >> 3] >> (7 - (k & 7)) & 1) ^ T.seq[(5097 + k) % 32767]); }
    for (auto &c : cw) { uint64_t s[18] = {}; for (int i = 0; i < 1152; i++) { int p = T.target[i] & 1; for (int e = T.start[i]; e < T.start[i + 1]; e++) if (T.edge[e] < 1152) p ^= c[T.edge[e]]; if (p) s[i >> 6] |= 1ull << (i & 63); }
      for (int i = 0; i < 1152; i++) { uint64_t p = 0; for (int k = 0; k < 18; k++) p ^= inv[i][k] & s[k]; c[1152 + i] = __builtin_parityll(p); } }
    const auto &ga = M == 6 ? T.gather : d.gat[M / 2 - 1]; std::vector<uint8_t> air(size_t(12) * ND * M); for (int g = 0; g < nw; g++) for (int i = 0; i < 2304; i++) air[ga[size_t(g) * 2304 + i]] = cw[g][i];
    const int H = M / 2, Q = 1 << H; const float A = M == 6 ? 6.4807407f : M == 4 ? 3.1622777f : 1.4142136f; std::vector<cf> s(size_t(12) * ND);
    for (size_t p = 0; p < s.size(); p++) { float v[2]; for (int q = 0; q < 2; q++) { int gr = 0; for (int b = 0; b < H; b++) gr = gr << 1 | (air[p * M + q * H + b] ^ !(q == 0 && b == 0)); int l = 0; while ((l ^ (l >> 1)) != gr) l++; v[q] = (2 * l - (Q - 1)) / A; } s[p] = {v[0], v[1]}; }
    return s;
  }
  // One burst (50 symbols, 4 blocks) at 22.4 MS/s, mean power near 1.
  std::vector<cf> burst(const std::vector<cf> (&bl)[4], std::mt19937 &g, int first = 0) {
    std::vector<cf> out; out.reserve(size_t(ROWS) * L);
    for (int r = 0; r < ROWS; r++) {
      cf X[N] = {}, y[N]; const cf *s = nullptr; cf tmp[ND]; const int k = (r - 2) / 2, port = first ^ (r & 1);   // the sending antenna changes combs on the pair's second symbol
      if (r < 2) for (auto &v : tmp) v = {g() & 1 ? .70710678f : -.70710678f, g() & 1 ? .70710678f : -.70710678f};
      else if (!lay) std::copy_n(&bl[(r - 2) / 12][size_t((r - 2) % 12) * ND], ND, tmp);
      else { const int row = (2 * k + (((5 >> (k % 3)) & 1) ^ port)) % 12; s = &bl[(r - 2) / 12][size_t(row) * ND]; const int a = k % 3 == 1 ? 1 : -1; const float sn = float(port ? -a : a); for (int i = 0; i < ND; i++) tmp[i] = r & 1 ? std::conj(s[i]) * sn : s[i]; }
      for (int p = 0; p < NP; p++) { const int i = d.pos[lay][r][p]; if (!lay || (d.K[i] & 1) == port) X[d.K[i] & (N - 1)] = d.sg[lay][r][p]; }
      for (int i = 0; i < ND; i++) X[d.K[d.dat[lay][r][i]] & (N - 1)] = tmp[i] * d.scr[lay][r][i];
      for (auto &v : X) v = std::conj(v); fft.run(X, y); const float c = 1 / std::sqrt(1632.f); for (int i = -CP; i < N; i++) out.push_back(std::conj(y[i & (N - 1)]) * c);
    }
    return out;
  }
};
}
