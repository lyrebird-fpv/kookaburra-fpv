// SPDX-License-Identifier: GPL-2.0-only
// Reads raw samples as OpenOFDM's receive hook delivers them (OFDM_DUMP / .iqp): frames of a 16-byte header and packed 27 MS/s I/Q.
// Written from the format's description; formats 7 (4+4 bits), 8 (8+8) and 9 (6+6). Lost samples become zeros, so time is kept.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include <algorithm>
#include "fast.h"
using avrx::ci16;
struct IqpInfo { uint64_t frames = 0, samples = 0, lost = 0, gaps = 0; int fmt = 0, peak = 0, bad = 0, other = 0; uint64_t skipped = 0; };
class IqpReader {
  FILE *f; std::vector<uint8_t> b; int seq = 0, last = 0, full = 0;
  bool end() { if (!info.frames) throw std::runtime_error(info.skipped ? "the frames have format " + std::to_string(info.other) + ", need 7, 8 or 9 (27 MS/s)" : "no raw 27 MS/s frames in this file"); return false; }
  bool seek() { int c, k = 0; static const int M[4] = {0x49, 0x51, 0x50, 0x31}; while ((c = std::fgetc(f)) != EOF) { k = c == M[k] ? k + 1 : c == M[0]; if (k == 4) return std::fseek(f, -4, SEEK_CUR) == 0; } return false; }
public:
  IqpInfo info; int split = 0; bool parted = false; uint64_t clock = 0;   // split: so many frames or more missing are a pause on purpose (keep.h, Sieve). It is not filled: next() gives nothing, once, with parted set. clock: samples since the start, pauses included, up to the end of what came last
  explicit IqpReader(const std::string &p) : f(std::fopen(p.c_str(), "rb")) { if (!f) throw std::runtime_error("cannot open " + p); }
  ~IqpReader() { std::fclose(f); }
  IqpReader(const IqpReader &) = delete;
  bool next(std::vector<ci16> &o) {      // appends one frame; false at the end
    uint8_t h[16]; int fmt, sh, n; uint32_t lost;
    for (;;) {                                           // a frame cut short at a receiver pause leaves filler behind it, and other formats may come first: go on to the next header
      if (std::fread(h, 1, 16, f) != 16) return end();
      auto u16 = [&](int i) { return h[i] | h[i + 1] << 8; };
      fmt = h[6] & 15; sh = h[7]; n = u16(8); lost = uint32_t(u16(12)) | uint32_t(u16(14)) << 16;
      if (u16(0) == 0x5149 && u16(2) == 0x3150 && sh <= 15 && n > 0) {
        if (fmt >= 7 && fmt <= 9) { info.peak = std::max(info.peak, u16(10)); seq = u16(4); break; }
        info.other = fmt; info.skipped++;
      }
      if (std::fseek(f, -15, SEEK_CUR)) return end();
      if (!seek()) return end();
    }
    b.resize(fmt == 8 ? size_t(2) * n : fmt == 7 ? size_t(n) : size_t(n + 1) / 2 * 3); if (std::fread(b.data(), 1, b.size(), f) != b.size()) return end();
    if (info.frames && !lost && ((seq - last - 1) & 0xffff) && ((seq - last - 1) & 0xffff) < 2000) lost += uint32_t((seq - last - 1) & 0xffff) * uint32_t(full);   // whole frames missing from the file
    if (parted) lost = 0;                                // counted when the pause was found
    if (split && info.frames && ((seq - last - 1) & 0xffff) >= 2000 && !parted) { last = (seq + 0xffff) & 0xffff; parted = true; return std::fseek(f, -16 - long(b.size()), SEEK_CUR) == 0; }   // the radio began to count afresh: how long it was away is not known
    if (split && info.frames && lost >= uint32_t(split) * uint32_t(full)) { clock += lost; full = std::max(full, n); last = (seq + 0xffff) & 0xffff; parted = true; return std::fseek(f, -16 - long(b.size()), SEEK_CUR) == 0; }
    parted = false; last = seq; full = std::max(full, n); clock += lost + uint32_t(n);
    if (info.frames && lost) { if (lost > 27000000) { info.bad++; lost = 27000000; } info.lost += lost; info.gaps++; if (info.lost > 270000000) throw std::runtime_error("the recording is damaged: more than 10 s missing"); o.resize(o.size() + lost); }
    auto v = [&](int x) { return int16_t(std::clamp((2 * x + 1) * (1 << sh), -32768, 32767)); };   // twice the radio's own scale
    const size_t at = o.size(); o.resize(at + n);
    if (fmt == 8) for (int i = 0; i < n; i++) o[at + i] = {v(int8_t(b[2 * i])), v(int8_t(b[2 * i + 1]))};
    else if (fmt == 7) for (int i = 0; i < n; i++) o[at + i] = {v(int8_t(b[i]) >> 4), v(int8_t(uint8_t(b[i] << 4)) >> 4)};
    else for (int i = 0; i < n; i++) { const uint8_t *p = &b[size_t(i / 2) * 3]; const uint32_t w = (p[0] | p[1] << 8 | p[2] << 16) >> (i & 1 ? 12 : 0); auto s6 = [](uint32_t x) { x &= 63; return x >= 32 ? int(x) - 64 : int(x); }; o[at + i] = {v(s6(w)), v(s6(w >> 6))}; }
    info.fmt = fmt; info.frames++; info.samples += n; return true;
  }
};
