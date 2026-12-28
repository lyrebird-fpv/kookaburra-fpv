// SPDX-License-Identifier: GPL-2.0-only
// The messages in the goggles while there is no picture (menu/notes/make.py): ready-made pictures with the VTX's own parameter sets, so that the decoder has nothing to change.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
class Notes {
  std::map<std::string, std::vector<uint8_t>> m;
public:
  explicit Notes(const char *file) {
    FILE *f = file ? std::fopen(file, "rb") : nullptr; if (!f) return; char h[4]; uint32_t n = 0; if (std::fread(h, 1, 4, f) == 4 && !std::memcmp(h, "AVNO", 4) && std::fread(&n, 4, 1, f) == 1 && n < 100)
      while (n--) { char w[13] = {}; uint32_t k = 0; if (std::fread(w, 1, 12, f) != 12 || std::fread(&k, 4, 1, f) != 1 || k > 1u << 20) break; std::vector<uint8_t> b(k); if (std::fread(b.data(), 1, k, f) != k) break; m[w] = std::move(b); }
    std::fclose(f); }
  bool empty() const { return m.empty(); }
  const std::vector<uint8_t> *get(const std::string &w) const { const auto i = m.find(w); return i == m.end() ? nullptr : &i->second; }
};
// The word in a small file (the caller writes it), or "".
inline std::string word_in(const char *file) { char w[16] = {}; if (FILE *f = file ? std::fopen(file, "r") : nullptr) { if (std::fscanf(f, "%12s", w) != 1) w[0] = 0; std::fclose(f); } return w; }
