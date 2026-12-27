// SPDX-License-Identifier: GPL-2.0-only
// The goggles' signals in a form small enough for the Wi-Fi chip. Nearly all of a packet follows from fixed equations (Solver in beacongen.cpp); what differs are 150 bits for each of its 261 Wi-Fi symbols that
// carry the signal. The chip puts the packet together from them: x = C + the table rows that the bits choose + what the last 6 bits of the symbol before add. All of it is XOR.
// Host side: makes the tables and the recipes, and does the chip's calculation once more to compare it with the original packet, bit by bit.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <numeric>
#include <tuple>
#include <vector>
#include "../third_party/beacongen.cpp"
namespace recipe {
using namespace avrx;
constexpr int G = 38, P = 2, SW = 17, PW = 4454, RW = 5;      // groups of 4 bits: from the recipe, from the symbol before; words of a symbol, of a packet, of a symbol's recipe
struct Tables {                                              // what the chip gets, once
  std::array<uint8_t, G + P> off{}, len{};                   // the words that a group reaches
  std::array<uint16_t, G + P> at{};                          // where its table begins
  std::vector<uint32_t> tab;                                 // for each group [value][len]
  std::array<uint32_t, SW> C{}, head[2]{}, L{}, LP[6]{};     // constant; symbols 0 and 1; the last symbol: constant, and what each bit before it adds
  std::array<uint8_t, 4 * G> bit{};                          // recipe bit -> bit of the points (255: none)
};
class Kitchen {
  Maker m; double g = 0;
  static std::array<uint32_t, SW> words(const Row &r) { std::array<uint32_t, SW> o{}; for (int i = 0; i < SW; i++) o[size_t(i)] = uint32_t(r[size_t(i / 2)] >> (32 * (i & 1))); return o; }
public:
  Tables t;
  explicit Kitchen(double offset) : m(offset) {
    const Solver &a = m.act; const int nb = 6 * m.nin; std::vector<Row> col(size_t(nb + 6)); Row C{};
    for (int k = 0; k < a.n; k++) { const auto w = a.want[size_t(k)]; if (w.src >= 0) flip(col[size_t(w.src)], a.col[size_t(k)]); else if (w.src == -2) flip(C, a.col[size_t(k)]); for (int j = 0; j < 6; j++) if (w.past >> j & 1) flip(col[size_t(nb + j)], a.col[size_t(k)]); }
    t.C = words(C); std::vector<uint8_t> none(kCar, 0); uint8_t past = 0;
    for (int s = 0; s < 2; s++) { const Row x = (s ? m.idle : m.first).solve(none.data(), past, s * kData, m.val); past = uint8_t(x[8] >> (kData - 6 - 512) & 63); t.head[s] = words(x); }
    const auto l0 = m.last.solve(none.data(), 0, (kSyms - 1) * kData, m.val); t.L = words(l0); for (int j = 0; j < 6; j++) { Row x = m.last.solve(none.data(), uint8_t(1 << j), (kSyms - 1) * kData, m.val); flip(x, l0); t.LP[j] = words(x); }
    // Bits whose rows reach the same words go into one group, so that its table is narrow. A row reaches either a few words or everything up to the end.
    auto lo = [&](int c) { const auto w = words(col[size_t(c)]); for (int i = 0; i < SW; i++) if (w[size_t(i)]) return i; return SW; }; auto hi = [&](int c) { const auto w = words(col[size_t(c)]); for (int i = SW - 1; i >= 0; i--) if (w[size_t(i)]) return i; return -1; };
    std::vector<int> o; for (int c = 0; c < nb; c++) o.push_back(c); std::stable_sort(o.begin(), o.end(), [&](int x, int y) { const bool a2 = hi(x) - lo(x) > 3, b2 = hi(y) - lo(y) > 3; return std::tuple(a2, lo(x), hi(x)) < std::tuple(b2, lo(y), hi(y)); });
    std::array<std::vector<int>, G + P> grp; for (size_t i = 0; i < o.size(); i++) grp[std::min<size_t>(i / 4, G - 1)].push_back(o[i]);
    // Better by swapping, always in the same way.
    std::vector<int> L; L.resize(size_t(nb)); std::vector<int> H = L; for (int c = 0; c < nb; c++) { L[size_t(c)] = lo(c); H[size_t(c)] = hi(c); }
    auto width = [&](const std::vector<int> &q) { int l = SW, h = -1; for (int c : q) { l = std::min(l, L[size_t(c)]); h = std::max(h, H[size_t(c)]); } return h - l + 1; };
    uint32_t rnd = 1; for (int i = 0; i < 400000; i++) { rnd = rnd * 1664525u + 1013904223u; auto &x = grp[(rnd >> 16) % G]; rnd = rnd * 1664525u + 1013904223u; auto &y = grp[(rnd >> 16) % G]; rnd = rnd * 1664525u + 1013904223u; const size_t u = (rnd >> 16) % x.size(), v = (rnd >> 24) % y.size(); if (&x == &y) continue; const int was = width(x) + width(y); std::swap(x[u], y[v]); if (width(x) + width(y) > was) std::swap(x[u], y[v]); }
    for (int j = 0; j < 6; j++) grp[size_t(G + j / 4)].push_back(nb + j);
    t.bit.fill(255);
    for (size_t q = 0; q < G + P; q++) { int l = SW, h = 0; for (int c : grp[q]) { l = std::min(l, lo(c)); h = std::max(h, hi(c)); } const int n = h - l + 1; t.off[q] = uint8_t(l); t.len[q] = uint8_t(n); t.at[q] = uint16_t(t.tab.size()); t.tab.resize(t.tab.size() + size_t(16 * n));
      for (size_t b = 0; b < grp[q].size(); b++) { if (q < G) t.bit[4 * q + b] = uint8_t(grp[q][b]); const auto w = words(col[size_t(grp[q][b])]); for (size_t v = 0; v < 16; v++) if (v >> b & 1) for (int k = 0; k < n; k++) t.tab[t.at[q] + v * size_t(n) + size_t(k)] ^= w[size_t(l + k)]; } }
    // One loudness for all: the original adjusts it by a fraction of a percent to each signal, which would make the parts differ that are otherwise the same.
    BeaconPlan p; p.channel_mhz = 5805; double e = 0; for (int i = 0; i < 32; i++) for (Cx v : m.wave(beacon_message(p, BeaconKind::Search, i))) e += (v.r * v.r + v.i * v.i) / 32; g = kLevel / std::sqrt(e / kLen) * std::sqrt(42.);
  }
  std::vector<std::array<uint8_t, kCar>> points(const BeaconMessage &msg) const {     // as in Maker::packet
    const auto w = m.wave(msg); std::vector<std::array<uint8_t, kCar>> o(kFit); const size_t nin = size_t(m.nin);
    for (int y = 0; y < kFit; y++) { o[size_t(y)] = {}; const int at = 1008 * y, q = at / 50 - 10, m0 = std::max(0, -q), m1 = std::min(kTaps, kLen - q); const Cx *k = &m.ker[size_t(at % 50 / 2) * nin * kTaps];
      for (size_t j = 0; j < nin; j++, k += kTaps) { Cx a; for (int i = m0; i < m1; i++) a = a + k[i] * w[size_t(q + i)]; a = a * m.phase[size_t(y)] * g; o[size_t(y)][j] = uint8_t(level(a.r) | level(a.i) << 3); } }
    return o; }
  std::vector<uint32_t> recipe(const BeaconMessage &msg) const {                      // 261 x 5 words
    const auto p = points(msg); std::vector<uint32_t> o(size_t(kFit * RW)); for (size_t y = 0; y < size_t(kFit); y++) for (size_t b = 0; b < 4 * G; b++) if (const int c = t.bit[b]; c != 255 && (p[y][size_t(c / 6)] >> (c % 6) & 1)) o[y * RW + b / 32] |= 1u << (b % 32);
    return o; }
  // The original way, with the common loudness: the packet's bits on the air (before the scrambler of the original is put on), as words from the first byte on.
  std::vector<uint32_t> original(const BeaconMessage &msg) const {
    const auto p = points(msg); std::vector<uint32_t> o(PW); uint8_t past = 0; const std::vector<uint8_t> none(kCar, 0);
    for (int s = 0; s < kSyms; s++) { const int y = s - kFirst; const bool on = y >= 0 && y < kFit; const Row x = (on ? m.act : s == 0 ? m.first : s == kSyms - 1 ? m.last : m.idle).solve(on ? p[size_t(y)].data() : none.data(), past, s * kData, m.val);
      past = uint8_t(x[8] >> (kData - 6 - 512) & 63); for (int i = 0; i < kData; i++) { const int b = s * kData + i - 16; if (b >= 0 && b < 32 * PW && get(x, i)) o[size_t(b / 32)] |= 1u << (b % 32); } }
    return o; }
  static double loudness_error(const std::vector<uint32_t> &a, const std::vector<uint8_t> &pk) { size_t bad = 0; int s = 71; std::vector<uint8_t> scr; for (int i = 0; i < 127; i++) { const int k = (s >> 6 ^ s >> 3) & 1; scr.push_back(uint8_t(k)); s = (s << 1 | k) & 127; }
    for (size_t b = 0; b < 8 * pk.size(); b++) bad += (a[b / 32] >> (b % 32) & 1) != ((pk[b / 8] >> (b % 8) & 1) ^ scr[(b + 16) % 127]); return double(bad) / double(8 * pk.size()); }
};

// Everything as it lies in the chip's memory. The places are those that chip/caller.c names.
struct Piece { uint32_t at; std::vector<uint32_t> w; };
constexpr uint32_t BUF = 0x40310000, S = 0x403147d8, E = 0x1e0460, END = 0x40338000; constexpr size_t HEAD = 24 + 256 + 17 + 6 * 17;       // words of struct state before the recipes
// msgs: 32, by number, or several times 32: then the first 32 are in the pieces, and more gets one piece for each set, to be written in the place of the first.
inline std::vector<Piece> pieces(const Kitchen &k, const std::vector<BeaconMessage> &msgs, uint32_t gap, std::vector<Piece> *more = nullptr) {
  std::vector<Piece> o; const Tables &t = k.t; std::vector<std::vector<uint32_t>> r; size_t same = size_t(kFit);
  for (auto &m : msgs) { r.push_back(k.recipe(m)); size_t c = 0; while (c < same && std::equal(&r[0][c * RW], &r[0][c * RW] + RW, &r.back()[c * RW])) c++; same = c; }
  Piece h{BUF, std::vector<uint32_t>(6)}; std::memcpy(h.w.data(), kHdr, 24); o.push_back(h);
  Piece s{S, std::vector<uint32_t>(HEAD)}; s.w[6] = gap; const size_t bitsn = (size_t(kFirst) + same) * kData - 16; const auto whole = k.original(msgs[0]); s.w[18] = uint32_t(bitsn / 32); s.w[19] = uint32_t(size_t(kFit) - same); s.w[20] = 1;
  s.w[21] = bitsn % 32 ? whole[bitsn / 32] & ((1u << (bitsn % 32)) - 1) : 0; s.w[22] = uint32_t(bitsn % 32); { const size_t f = bitsn - 6; for (size_t b = 0; b < 6; b++) s.w[23] |= (whole[(f + b) / 32] >> ((f + b) % 32) & 1) << b; }
  size_t a = 24 + 256; for (uint32_t v : t.L) s.w[a++] = v; for (auto &x : t.LP) for (uint32_t v : x) s.w[a++] = v;
  s.w.insert(s.w.end(), whole.begin(), whole.begin() + long(bitsn / 32)); const uint32_t place = S + uint32_t(4 * s.w.size()); for (size_t i = 0; i < 32; i++) s.w.insert(s.w.end(), r[i].begin() + long(same * RW), r[i].end());
  if (more) for (size_t q = 0; q + 32 <= r.size(); q += 32) { Piece x{place, {}}; for (size_t i = q; i < q + 32; i++) x.w.insert(x.w.end(), r[i].begin() + long(same * RW), r[i].end()); more->push_back(std::move(x)); } if (S + 4 * s.w.size() > END) return {};
  // Tables: the widest first, each into the first room that has space. Row 0 is empty and left out.
  Piece room[2] = {{0x1e0b00, {}}, {0x1e3d40, {}}}; const size_t space[2] = {(0x1e3c00 - 0x1e0b00) / 4, (0x1e5190 - 0x1e3d40) / 4}; std::vector<size_t> by(G + P); std::iota(by.begin(), by.end(), 0); std::stable_sort(by.begin(), by.end(), [&](size_t x, size_t y) { return t.len[x] > t.len[y]; });
  Piece e{E, std::vector<uint32_t>(127 + 17 + 40 + 20)}; int st = 62; for (int i = 0; i < 16; i++) st = (st << 1 | ((st >> 6 ^ st >> 3) & 1)) & 127;      // the scrambler after a start, from bit 16 on: see wifi_timing
  for (size_t i = 0; i < 127; i++) for (int b = 0; b < 32; b++) { const int v = (st >> 6 ^ st >> 3) & 1; e.w[i] |= uint32_t(v) << b; st = (st << 1 | v) & 127; }
  for (size_t i = 0; i < 17; i++) e.w[127 + i] = t.C[i];
  for (size_t g : by) { const size_t n = 15u * t.len[g]; int q = 0; while (q < 2 && room[q].w.size() + n > space[q]) q++; if (q == 2) return {}; e.w[144 + g] = room[q].at + uint32_t(4 * room[q].w.size()); const auto f = t.tab.begin() + t.at[g] + t.len[g]; room[q].w.insert(room[q].w.end(), f, f + long(n)); }
  auto *by8 = reinterpret_cast<uint8_t *>(&e.w[184]); for (size_t g = 0; g < 40; g++) { by8[g] = t.off[g]; by8[40 + g] = t.len[g]; }
  o.push_back(std::move(s)); o.push_back(std::move(e)); for (auto &x : room) if (!x.w.empty()) o.push_back(std::move(x));
  return o;
}
}  // namespace recipe
