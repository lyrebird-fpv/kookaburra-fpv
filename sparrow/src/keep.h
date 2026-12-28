// SPDX-License-Identifier: GPL-2.0-only
// Takes a recording from a pipe and writes it to a file through a memory buffer. OpenOFDM writes in the loop that receives, so that every pause of the storage was a hole in the recording (0.16 s on real goggles).
#pragma once
#ifndef _WIN32
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <cstdlib>
#include <mutex>
#include <poll.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>
// Lets only parts of a long recording through: of every `every` ms the first `part` ms, and from `full` ms on everything. Whole frames only; their own numbers tell a reader what is missing.
class Sieve {
  std::vector<uint8_t> b; uint64_t every, part, full; double ms = 0; int last = -1; size_t want = 0; bool pass = false;
public:
  uint64_t frames = 0, passed = 0;
  Sieve(uint64_t e, uint64_t p, uint64_t f) : every(e), part(p), full(f) {}
  template <class F> void put(const uint8_t *d, size_t n, F &&out) {
    while (n) {
      if (want) { const size_t k = std::min(want, n); if (pass) out(d, k); d += k; n -= k; want -= k; continue; }
      const size_t k = std::min<size_t>(16 - b.size(), n); b.insert(b.end(), d, d + k); d += k; n -= k; if (b.size() < 16) return;
      auto u16 = [&](size_t i) { return b[i] | b[i + 1] << 8; }; const int fmt = b[6] & 15, len = u16(8);
      if (u16(0) != 0x5149 || u16(2) != 0x3150 || fmt < 7 || fmt > 9 || !len) { b.erase(b.begin()); continue; }      // looks for the next header
      const int seq = u16(4), step = last < 0 ? 1 : (seq - last) & 0xffff; const double one = len / 27e3; if (last >= 0) ms += one * (step && step < 2000 ? step : 1); last = seq; frames++;
      pass = ms >= double(full) || uint64_t(ms) % every < part; want = fmt == 8 ? size_t(2 * len) : fmt == 7 ? size_t(len) : size_t(len + 1) / 2 * 3; if (pass) { passed++; out(b.data(), 16); } b.clear(); } }
};
inline int keep(const char *pipe, const char *file, size_t mb) {
  std::unique_ptr<Sieve> sieve; if (const char *e = std::getenv("KOOKA_SIEVE")) { unsigned a = 0, p = 0, f = 0; if (std::sscanf(e, "%u %u %u", &a, &p, &f) != 3 || !a) { std::puts("keep: KOOKA_SIEVE"); return 1; } sieve = std::make_unique<Sieve>(a, p, f); }
  const size_t R = mb << 20; std::vector<uint8_t> b(R); std::memset(b.data(), 1, R);       // in memory before it starts
  unlink(pipe); if (mkfifo(pipe, 0600)) { std::perror("keep: pipe"); return 1; }
  const int out = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0644), in = open(pipe, O_RDONLY | O_NONBLOCK); if (out < 0 || in < 0) { std::perror("keep: open"); unlink(pipe); return 1; }
#ifdef F_SETPIPE_SZ
  fcntl(in, F_SETPIPE_SZ, 1 << 20);
#endif
  std::puts("keep: ready"); std::fflush(stdout);
  std::mutex m; std::condition_variable room, data; uint64_t wr = 0, rd = 0, most = 0; bool end = false, bad = false; int full = 0;
  std::thread w([&] { for (;;) { uint64_t a, n; { std::unique_lock<std::mutex> l(m); data.wait(l, [&] { return wr != rd || end; }); if (wr == rd) return; a = rd % R; n = std::min<uint64_t>({wr - rd, R - a, 1 << 20}); }
      ssize_t k = bad ? ssize_t(n) : write(out, b.data() + a, n); if (k <= 0) { std::perror("keep: write"); bad = true; k = ssize_t(n); }   // goes on taking, so that the receiver is not held up
      { std::lock_guard<std::mutex> l(m); rd += uint64_t(k); } room.notify_one(); } });
  bool begun = false; std::vector<uint8_t> t(sieve ? 1 << 20 : 0); auto store = [&](const uint8_t *d, size_t n) { while (n) { size_t a, k; { std::unique_lock<std::mutex> l(m); most = std::max(most, wr - rd); if (wr - rd == R) { full++; room.wait(l, [&] { return wr - rd < R; }); } a = size_t(wr % R); k = std::min(n, size_t(std::min<uint64_t>(R - (wr - rd), R - a))); }
      std::memcpy(b.data() + a, d, k); { std::lock_guard<std::mutex> l(m); wr += k; } d += k; n -= k; } data.notify_one(); };
  if (sieve) for (;;) { const ssize_t k = read(in, t.data(), t.size()); if (k > 0) { begun = true; sieve->put(t.data(), size_t(k), store); continue; } if (k < 0 && errno == EINTR) continue; if ((k < 0 && errno != EAGAIN) || (!k && begun)) break; if (k < 0) { pollfd p{in, POLLIN, 0}; poll(&p, 1, 100); } else usleep(5000); }
  else for (;;) {
    size_t a, n; { std::unique_lock<std::mutex> l(m); most = std::max(most, wr - rd); if (wr - rd == R) { full++; room.wait(l, [&] { return wr - rd < R; }); } a = size_t(wr % R); n = size_t(std::min<uint64_t>(R - (wr - rd), R - a)); }
    const ssize_t k = read(in, b.data() + a, n);
    if (k > 0) { begun = true; { std::lock_guard<std::mutex> l(m); wr += uint64_t(k); } data.notify_one(); continue; }
    if (k < 0 && errno == EINTR) continue;
    if (k < 0 && errno != EAGAIN) break;
    if (!k && begun) break;                                   // the writer closed it
    if (k < 0) { pollfd p{in, POLLIN, 0}; poll(&p, 1, 100); } else usleep(5000);        // no writer yet
  }
  { std::lock_guard<std::mutex> l(m); end = true; } data.notify_one(); w.join(); close(in); const bool ok = !close(out) && !bad; unlink(pipe);
  if (sieve) std::printf("keep: %llu of %llu pieces kept\n", (unsigned long long)sieve->passed, (unsigned long long)sieve->frames);
  std::printf("keep: %.1f MB written, up to %.1f MB waiting, buffer full %d times\n", double(wr) / 1048576, double(most) / 1048576, full); return ok && begun ? 0 : 1;
}
#endif
