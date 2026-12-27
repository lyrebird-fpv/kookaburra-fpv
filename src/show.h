// SPDX-License-Identifier: GPL-2.0-only
// Gives H.265 pictures to tinkerglass's own PC Display bridge on the goggles (its protocol, version 4: protobuf behind a four-byte length),
// which decodes them in hardware and shows them. Written from the protocol's description; none of the bridge's code is in here.
#pragma once
#ifndef _WIN32
#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <csignal>
#include <mutex>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include "play.h"
class Screen {
  using Bytes = avrx::Bytes; int fd = -1; std::thread rd; std::mutex tx;
  static void var(Bytes &o, uint64_t v) { while (v > 127) { o.push_back(uint8_t(v) | 128); v >>= 7; } o.push_back(uint8_t(v)); }
  static void num(Bytes &o, int f, uint64_t v) { var(o, uint64_t(f) << 3); var(o, v); }
  static void str(Bytes &o, int f, const uint8_t *p, size_t n) { var(o, uint64_t(f) << 3 | 2); var(o, n); o.insert(o.end(), p, p + n); }
  bool send(int field, const Bytes &m, const char *id = nullptr) {
    Bytes e; if (id) str(e, 1, reinterpret_cast<const uint8_t *>(id), std::strlen(id)); str(e, field, m.data(), m.size()); Bytes o; o.reserve(e.size() + 4); for (int k = 24; k >= 0; k -= 8) o.push_back(uint8_t(e.size() >> k)); o.insert(o.end(), e.begin(), e.end());
    std::lock_guard<std::mutex> l(tx); for (size_t i = 0; i < o.size();) { const ssize_t k = ::send(fd, o.data() + i, o.size() - i, MSG_NOSIGNAL); if (k <= 0) return false; i += size_t(k); } return true;
  }
  static uint64_t get(const uint8_t *&p, const uint8_t *e) { uint64_t v = 0; for (int s = 0; p < e && s < 64; s += 7) { const uint8_t b = *p++; v |= uint64_t(b & 127) << s; if (b < 128) break; } return v; }
  // Calls f(field, number, data, size) for every field of a message.
  template <class F> static void fields(const uint8_t *p, const uint8_t *e, F f) { while (p < e) { const uint64_t t = get(p, e); const int w = int(t & 7); if (w == 0) f(int(t >> 3), get(p, e), nullptr, size_t(0)); else if (w == 2) { const uint64_t n = get(p, e); if (n > uint64_t(e - p)) return; f(int(t >> 3), uint64_t(0), p, size_t(n)); p += n; } else if (w == 5 && e - p >= 4) p += 4; else if (w == 1 && e - p >= 8) p += 8; else return; } }
  void listen_() {
    Bytes b; auto all = [&](uint8_t *p, size_t n) { while (n) { const ssize_t k = recv(fd, p, n, 0); if (k <= 0) return false; p += k; n -= size_t(k); } return true; };
    for (;;) { uint8_t h[4]; if (!all(h, 4)) break; const size_t n = size_t(h[0]) << 24 | size_t(h[1]) << 16 | size_t(h[2]) << 8 | h[3]; if (!n || n > 1 << 20) break; b.resize(n); if (!all(b.data(), n)) break;
      fields(b.data(), b.data() + n, [&](int f, uint64_t, const uint8_t *p, size_t m) { if (!p) return; uint64_t v[8] = {}; std::string s; fields(p, p + m, [&](int g, uint64_t x, const uint8_t *q, size_t c) { if (q) s.assign(reinterpret_cast<const char *>(q), c); else if (g < 8) v[g] = x; });
        if (f == 66) ack = int(v[2]); else if (f == 31 || f == 32) { std::printf("bridge: %s\n", s.c_str()); std::fflush(stdout); }
        else if (f == 58) { shown++; dropped = v[7]; decode_us += v[4]; const uint64_t w = v[3] - v[2]; wait_us += w; if (w > worst_us) worst_us = w; } }); }
    gone = true;
  }
public:
  std::atomic<int> ack{-1}; std::atomic<bool> gone{false}; std::atomic<uint64_t> shown{0}, dropped{0}, decode_us{0}, wait_us{0}, worst_us{0}; uint64_t sent = 0;
  static uint64_t now() { return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }
  bool open(int port, int seconds) {
    for (int i = 0; i < seconds * 10; i++) { fd = socket(AF_INET, SOCK_STREAM, 0); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(uint16_t(port)); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); if (!connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof a)) break; ::close(fd); fd = -1; usleep(100000); }
    if (fd < 0) return false;
    int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one); rd = std::thread([this] { listen_(); });
    Bytes m; num(m, 1, now()); send(51, m); m.clear(); num(m, 1, 1); num(m, 2, 0); send(65, m, "1");                                   // Ping; Configure: H.265, one picture for both eyes
    for (int i = 0; i < 240 && ack < 0 && !gone; i++) usleep(50000); return ack == 0;
  }
  bool picture(const Bytes &a, bool key) { Bytes m; m.reserve(a.size() + 32); num(m, 1, now()); num(m, 2, 1); num(m, 3, key); str(m, 4, a.data(), a.size()); sent++; return send(50, m) && !gone; }
  void close() { if (fd < 0) return; Bytes m; num(m, 1, 2); send(52, m); for (int i = 0; i < 40 && !gone; i++) usleep(50000); shutdown(fd, SHUT_RDWR); if (rd.joinable()) rd.join(); ::close(fd); fd = -1; }
  ~Screen() { close(); }
};
// Plays a file made by `decode`, times over and over.
inline int show(const std::string &file, int port, double fps, int times) {
  using avrx::Bytes; Bytes d; { FILE *f = std::fopen(file.c_str(), "rb"); if (!f) throw std::runtime_error("cannot open " + file); uint8_t b[65536]; size_t k; while ((k = std::fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + k); std::fclose(f); }
  std::vector<std::pair<Bytes, bool>> pics; { size_t start = 0; bool has = false, key = false; auto cut = [&](size_t e) { if (has) pics.push_back({Bytes(d.begin() + long(start), d.begin() + long(e)), key}); start = e; has = key = false; };
    for (size_t i = 0; i + 6 < d.size(); i++) if (!d[i] && !d[i + 1] && d[i + 2] == 1) { const size_t at = i && !d[i - 1] ? i - 1 : i; const int t = d[i + 3] >> 1 & 63; if (has && (t >= 32 || d[i + 5] & 128)) cut(at); if (t < 32) { has = true; if (t >= 16 && t <= 21) key = true; } i += 3; } cut(d.size()); }
  if (pics.empty() || !pics[0].second) throw std::runtime_error("this is no video from kooka-core decode");
  Screen s; if (!s.open(port, 15)) { std::printf("the goggles' PC Display did not answer (%d)\n", s.ack.load()); return 1; }
  std::printf("%zu pictures, %.0f a second\n", pics.size(), fps); std::fflush(stdout); const uint64_t t0 = Screen::now(); uint64_t n = 0; bool ok = true;
  for (int k = 0; k < times && ok; k++) for (auto &p : pics) { const int64_t w = int64_t(t0 + uint64_t(double(n++) * 1e6 / fps)) - int64_t(Screen::now()); if (w > 0) usleep(useconds_t(w)); if (!(ok = s.picture(p.first, p.second))) break; }
  const double sec = double(Screen::now() - t0) / 1e6; usleep(400000); const uint64_t sh = s.shown; s.close(); const uint64_t q = std::max<uint64_t>(sh, 1);
  std::printf("SHOWN %llu of %llu pictures, %.1f a second, %llu dropped; decoder %.1f ms, from received to shown %.1f ms on average, %.1f at worst\n", (unsigned long long)sh, (unsigned long long)s.sent, double(sh) / sec, (unsigned long long)s.dropped.load(), double(s.decode_us) / double(q) / 1e3, double(s.wait_us) / double(q) / 1e3, double(s.worst_us) / 1e3);
  return ok && sh * 2 > s.sent ? 0 : 1;
}
#endif
