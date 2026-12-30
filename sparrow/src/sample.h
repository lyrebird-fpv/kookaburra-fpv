// SPDX-License-Identifier: GPL-2.0-only
// A look at what a VTX really sends: its own headers with the picture size, and the beginning of its video as a file when the goggles could not show it.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include "../third_party/hevc_fill.h"
class Sample {
  using Bytes = std::vector<uint8_t>; static constexpr size_t MOST = 1536 * 1024; std::mutex m; Bytes kept, seen[3]; int said = 0; bool other = false;
public:
  // The size in an SPS (from its two header bytes on); false: none that makes sense
  static bool size(const uint8_t *p, size_t n, int &w, int &h) {
    Bytes b; b.reserve(n); int z = 0; for (size_t i = 0; i < n; i++) { if (z >= 2 && p[i] == 3) { z = 0; continue; } b.push_back(p[i]); z = p[i] ? 0 : z + 1; }
    avrx::BitR r{b.data(), b.size()}; r.u(16); r.u(4); const int sub = int(r.u(3)); r.u(1); for (int i = 0; i < 12; i++) r.u(8);
    if (sub) { uint32_t f = 0; for (int i = 0; i < 8; i++) f = f << 2 | (i < sub ? r.u(2) : r.u(2) & 0); for (int i = 0; i < sub; i++) { const uint32_t q = f >> (14 - 2 * i) & 3; if (q & 2) for (int k = 0; k < 11; k++) r.u(8); if (q & 1) r.u(8); } }
    r.ue(); const uint32_t c = r.ue(); if (c == 3) r.u(1); w = int(r.ue()); h = int(r.ue()); if (r.bad || c > 3 || w < 16 || h < 16 || w > 8192 || h > 8192) return false;
    if (r.u(1)) { const int sx = c == 1 || c == 2 ? 2 : 1, sy = c == 1 ? 2 : 1; const int l = int(r.ue()), g = int(r.ue()), t = int(r.ue()), u = int(r.ue()); if (r.bad || l + g > w || t + u > h) return false; w -= sx * (l + g); h -= sy * (t + u); } return !r.bad;
  }
  // Every record as it came: number, length, bytes. Kept in memory only
  void record(int seq, const Bytes &d, const uint8_t *ours, size_t n_ours) {
    std::lock_guard<std::mutex> l(m); if (kept.size() + d.size() + 5 <= MOST && d.size() < 65536) { const uint8_t h[5] = {0xa5, uint8_t(seq), uint8_t(d.size() >> 8), uint8_t(d.size()), 0}; kept.insert(kept.end(), h, h + 5); kept.insert(kept.end(), d.begin(), d.end()); }
    for (size_t i = 0; i + 5 < d.size(); i++) if (!d[i] && !d[i + 1] && d[i + 2] == 1) { const int t = d[i + 3] >> 1 & 63; if (t < 32 || t > 34) continue; size_t e = i + 3; while (e < d.size() && !(e + 2 < d.size() && !d[e] && !d[e + 1] && d[e + 2] <= 1)) e++;
      const Bytes u(d.begin() + long(i) + 3, d.begin() + long(e)); if (u == seen[t - 32] || said >= 12) continue; seen[t - 32] = u; said++; bool same = false; for (size_t k = 0; k + u.size() <= n_ours && !same; k++) same = !std::memcmp(ours + k, u.data(), u.size()); if (!same) other = true;
      std::string x; for (size_t k = 0; k < u.size() && k < 120; k++) { char c[4]; std::snprintf(c, sizeof c, "%02x", u[k]); x += c; } int w = 0, h = 0; std::printf("live: the VTX's own %s (%s ours)", t == 32 ? "VPS" : t == 33 ? "SPS" : "PPS", same ? "like" : "NOT like"); if (t == 33 && size(u.data(), u.size(), w, h)) std::printf(", picture %dx%d", w, h); std::printf(": %s\n", x.c_str()); }
  }
  // At the end, when nothing has to be in time any more. Only if there was trouble
  void end(const char *file, uint64_t units, uint64_t shown) {
    std::lock_guard<std::mutex> l(m); if (!file || !*file || kept.empty() || !(other || (units > 100 && shown < units / 2))) return;
    const std::string t = std::string(file) + ".new"; FILE *f = std::fopen(t.c_str(), "wb"); if (!f) return; const bool ok = std::fwrite(kept.data(), 1, kept.size(), f) == kept.size(); if (std::fclose(f) || !ok || std::rename(t.c_str(), file)) { std::remove(t.c_str()); return; }
    std::printf("the beginning of the video was kept for a look (%zu KB)\n", kept.size() / 1024);
  }
};
