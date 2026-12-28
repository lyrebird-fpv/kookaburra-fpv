// SPDX-License-Identifier: GPL-2.0-only
// The lines of text, and the flight controller's screen, that the full-screen add-on (menu/wide.c, struct osd_page) writes into the picture: a page in memory that both see.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>
class Readout {
public:
  static constexpr int LINES = 14;      // signal, VTX, low signal, heat, then the menu (menu.h)
  struct Line { uint32_t colour = 0; char text[52] = {}; void set(const char *t, uint32_t c) { std::memset(text, 0, sizeof text); std::snprintf(text, sizeof text, "%s", t); colour = c; } };
private:
  struct Page { uint32_t magic, seq, drawn; Line line[LINES]; uint16_t cols, rows, cell[60 * 22]; } *p = nullptr; Line had[LINES];
  template <class F> void write(F f) { const uint32_t q = p->seq; __atomic_store_n(&p->seq, q + 1, __ATOMIC_RELAXED); __atomic_thread_fence(__ATOMIC_SEQ_CST); f(); __atomic_store_n(&p->seq, q + 2, __ATOMIC_RELEASE); }
public:
  explicit Readout(const char *file) { if (!file) return; ::unlink(file); const int fd = ::open(file, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0644); if (fd < 0) return; if (!ftruncate(fd, 4096)) { void *m = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (m != MAP_FAILED) { p = static_cast<Page *>(m); p->magic = 0x3353564f; } } ::close(fd); }
  uint32_t drawn() const { return p ? __atomic_load_n(&p->drawn, __ATOMIC_RELAXED) : 0; }      // counts the pictures that the add-on has written into
  void lines(const Line (&l)[LINES]) { if (!p || !std::memcmp(l, had, sizeof had)) return; std::memcpy(had, l, sizeof had); write([&] { std::memcpy(p->line, l, sizeof had); }); }
  void screen(const std::vector<uint16_t> &v) { if (!p || v.size() < 3 || v.size() - 3 > 60 * 22) return; write([&] { p->cols = v[1]; p->rows = v[2]; std::memcpy(p->cell, &v[3], 2 * (v.size() - 3)); }); }      // as avrx::Osd::screen() gives it
};
