// SPDX-License-Identifier: GPL-2.0-only
// Talks to the test mode of the goggles' Wi-Fi chip (Unisoc UWE5622) as its maker's tool iwnpi does, only without starting a program for every command. Runs on the goggles.
// It never sends the commands that write permanent settings: only the ones named here exist.
#pragma once
#ifdef __linux__
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <net/if.h>
#include <signal.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include "beat.h"
#include "caller.h"
#include "recipe.h"
class Npi {
  int fd = -1; uint16_t fam = 0; uint32_t seq = 1, ifx = 0;
  static void attr(std::vector<uint8_t> &b, uint16_t t, const void *p, size_t n) { const uint16_t h[2] = {uint16_t(4 + n), t}; b.insert(b.end(), (const uint8_t *)h, (const uint8_t *)h + 4); b.insert(b.end(), (const uint8_t *)p, (const uint8_t *)p + n); b.resize((b.size() + 3) & ~size_t(3)); }
  // Sends one request; the attribute want of the answer, or false.
  bool ask(uint16_t family, uint8_t cmd, uint8_t ver, const std::vector<uint8_t> &attrs, uint16_t want, std::vector<uint8_t> &got) {
    std::vector<uint8_t> m(20); nlmsghdr h{}; h.nlmsg_len = uint32_t(20 + attrs.size()); h.nlmsg_type = family; h.nlmsg_flags = NLM_F_REQUEST; h.nlmsg_seq = ++seq; std::memcpy(m.data(), &h, 16); m[16] = cmd; m[17] = ver; m.insert(m.end(), attrs.begin(), attrs.end());
    if (send(fd, m.data(), m.size(), 0) != ssize_t(m.size())) { why = std::string("send: ") + std::strerror(errno); return false; }
    uint8_t r[8192]; for (int tries = 0; tries < 20; tries++) {
      const ssize_t n = recv(fd, r, sizeof r, 0); if (n < 0) { if (errno == EINTR) continue; why = errno == EAGAIN ? "no answer" : std::string("receive: ") + std::strerror(errno); return false; }
      for (size_t o = 0; o + 16 <= size_t(n);) { nlmsghdr q; std::memcpy(&q, r + o, 16); if (q.nlmsg_len < 16 || o + q.nlmsg_len > size_t(n)) break; const size_t e = o + q.nlmsg_len;
        if (q.nlmsg_seq == seq || (q.nlmsg_type == family && family != GENL_ID_CTRL)) {   // the driver's own answers need not carry our number
          if (q.nlmsg_type == NLMSG_ERROR) { int32_t c = 0; if (q.nlmsg_len >= 20) std::memcpy(&c, r + o + 16, 4); if (c) { why = std::string("refused: ") + std::strerror(-c); return false; } }
          else if (q.nlmsg_type == family) for (size_t a = o + 20; a + 4 <= e;) { uint16_t l, t; std::memcpy(&l, r + a, 2); std::memcpy(&t, r + a + 2, 2); if (l < 4 || a + l > e) break; if ((t & 0x3fff) == want) { got.assign(r + a + 4, r + a + l); return true; } a += (l + 3u) & ~3u; } }
        o += (q.nlmsg_len + 3) & ~3u; } }
    why = "no fitting answer"; return false; }
public:
  std::string why; int status = 0;
  ~Npi() { if (fd >= 0) close(fd); }
  bool open(const char *family = "SPRDWL_NL", const char *dev = "wlan0") {
    if (const char *t = std::getenv("KOOKA_NPI_SOCK")) { fd = socket(AF_UNIX, SOCK_SEQPACKET, 0); sockaddr_un a{}; a.sun_family = AF_UNIX; std::snprintf(a.sun_path, sizeof a.sun_path, "%s", t); if (connect(fd, (sockaddr *)&a, sizeof a)) { why = "test socket"; return false; } ifx = 7; }
    else { fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC); sockaddr_nl a{}; a.nl_family = AF_NETLINK; if (fd < 0 || bind(fd, (sockaddr *)&a, sizeof a) || connect(fd, (sockaddr *)&a, sizeof a)) { why = std::string("netlink: ") + std::strerror(errno); return false; } ifx = if_nametoindex(dev); if (!ifx) { why = "there is no wlan0"; return false; } }
    timeval tv{5, 0}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    std::vector<uint8_t> a, g; attr(a, CTRL_ATTR_FAMILY_NAME, family, std::strlen(family) + 1); if (!ask(GENL_ID_CTRL, CTRL_CMD_GETFAMILY, 1, a, CTRL_ATTR_FAMILY_ID, g) || g.size() < 2) { why = "the Wi-Fi driver's test channel: " + why; return false; } fam = uint16_t(g[0] | g[1] << 8); return true; }
  uint16_t family() const { return fam; }
  enum Cmd : uint8_t { RATE = 0x0b, LEN = 0x11, COUNT = 0x1c, BEAT = 0x13, TX = 0x1e, TXSTOP = 0x1f, PEEK = 0x22, POKE = 0x23 };
  bool cmd(Cmd c, const void *p, size_t n, std::vector<uint8_t> *data = nullptr) {
    std::vector<uint8_t> b{1, uint8_t(c), uint8_t(n), uint8_t(n >> 8)}, a, g; b.insert(b.end(), (const uint8_t *)p, (const uint8_t *)p + n); attr(a, 1, &ifx, 4); attr(a, 2, b.data(), b.size());
    if (!ask(fam, 1, 1, a, 3, g)) return false; if (g.size() < 8 || g[0] != 2 || g[1] != c) { why = "a strange answer from the chip"; return false; }
    std::memcpy(&status, &g[4], 4); if (status) { why = "the chip said " + std::to_string(status); return false; } if (data) data->assign(g.begin() + 8, g.end()); return true; }
  bool num(Cmd c, uint32_t v) { return cmd(c, &v, 4); }
  bool go(Cmd c) { return cmd(c, "", 0); }
  bool peek(uint32_t at, uint32_t *to, uint8_t words) { uint8_t p[9] = {1}; const uint32_t n = words; std::memcpy(p + 1, &at, 4); std::memcpy(p + 5, &n, 4); std::vector<uint8_t> d; if (!cmd(PEEK, p, 9, &d)) return false; if (d.size() < size_t(words) * 4) { why = "too little memory came back"; return false; } std::memcpy(to, d.data(), size_t(words) * 4); return true; }
  bool poke(uint32_t at, uint32_t v) { uint8_t p[9] = {1}; std::memcpy(p + 1, &at, 4); std::memcpy(p + 5, &v, 4); return cmd(POKE, p, 9); }
};
static constexpr uint32_t OWN[4] = {0x54415641, 0x33475241, 0x4e574f2d, 0x5441442d};   // "KOOKAG3-OWN-DAT"
// The packets of the long-packet test. rec: the recording that is being made; log: its recorder's; stop: a file that ends everything.
inline int wifi_send(const char *rec, const char *log, const char *stop, bool wide) {
  signal(SIGPIPE, SIG_IGN); using C = std::chrono::steady_clock; const auto t0 = C::now(); auto ms = [&] { return std::chrono::duration<double, std::milli>(C::now() - t0).count(); }; auto nap = [](double m) { std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(m)); };
  setvbuf(stdout, nullptr, _IOLBF, 0); Npi n; if (!n.open()) { std::printf("failed: %s\n", n.why.c_str()); return 1; }
  auto there = [](const char *p) { struct stat s; return !stat(p, &s); }; auto size = [&]() -> long long { struct stat s; return stat(rec, &s) ? 0 : (long long)s.st_size; };
  auto done = [&] { FILE *f = std::fopen(log, "r"); if (!f) return true; bool d = false; char l[1024]; while (std::fgets(l, sizeof l, f)) d |= std::strstr(l, "dump done") != nullptr; std::fclose(f); return d; };
  uint32_t v = 0; const bool known = n.peek(0x182d38, &v, 1) && v == 0x18fa24; std::printf("%.0f ms: chip memory %s (%08x)\n", ms(), known ? "as expected" : "NOT as expected", v);
  if (!known) { std::printf("failed: the Wi-Fi chip's software is not the one this test was made for%s%s\n", n.why.empty() ? "" : ": ", n.why.c_str()); return 1; }
  while (!size()) { if (there(stop)) return 1; if (ms() > 90000) { std::puts("failed: the recording did not begin"); return 1; } nap(5); }
  std::printf("%.0f ms: the recording has begun\n", ms());
  bool own = wide, stuck = false; int groups = 0;
  auto group = [&](int rate, int len, int count, double each) {       // each: ms a packet takes
    const double b = ms(); if (!n.num(Npi::RATE, uint32_t(rate)) || !n.num(Npi::LEN, uint32_t(len)) || !n.num(Npi::COUNT, uint32_t(count)) || !n.go(Npi::TX)) { std::printf("failed: %.0f ms: rate %d, %d bytes: %s\n", ms(), rate, len, n.why.c_str()); return false; }
    const double s = ms(); const char *o = "";
    if (!own && len < 2300) { own = true; uint32_t d = 0, u = 0, r[4] = {}; o = ", own data NOT written";   // into the test packet's own buffer, nowhere else
      if (n.peek(0x182d3c, &d, 1) && d >= 0x100000 && d < 0x1a0000 && !(d & 3) && n.peek(d + 0x28, &u, 1) && u >= 0x100000 && u < 0x1a0000 && !(u & 3)) { bool w = true; for (uint32_t i = 0; i < 4 && w; i++) w = n.poke(u + 0x200 + 4 * i, OWN[i]); if (w && n.peek(u + 0x200, r, 4) && !std::memcmp(r, OWN, 16)) o = ", own data written"; std::printf("buffer %08x of %08x\n", u, d); } }
    uint32_t left = 1; const double wait = 2 * each * count + 400; while (left && ms() - s < wait) { nap(3); if (!n.peek(0x182d3c, &left, 1)) { std::printf("failed: %.0f ms: rate %d, %d bytes: %s\n", ms(), rate, len, n.why.c_str()); return false; } }
    std::printf("%.0f ms: rate %d, %d packets of %d bytes: %s in %.0f ms, commands %.1f ms%s\n", b, rate, count, len, left ? "NOT finished" : "finished", ms() - s, s - b, o); groups++; if (left) { stuck = true; n.go(Npi::TXSTOP); } return !left; };
  struct G { int rate, len, count; double each; }; static const G W[2][9] = {{{15, 1011, 40, 1.4}, {22, 1011, 150, .25}, {22, 2304, 100, .4}, {15, 4000, 15, 5.1}, {22, 4000, 80, .6}, {22, 8000, 60, 1.1}, {22, 12000, 45, 1.6}, {19, 17813, 25, 3.8}, {22, 17813, 45, 2.4}},
                                                                      {{15, 1011, 40, .8}, {22, 1011, 150, .2}, {22, 2304, 100, .3}, {22, 4000, 80, .4}, {19, 8000, 60, 1.0}, {22, 8000, 60, .6}, {22, 12000, 50, .8}, {19, 17813, 40, 2.0}, {22, 17813, 60, 1.1}}};
  bool ok = group(7, 1011, 600, 1.45);           // the main radio needs up to a second of steady signal to turn itself down
  for (int c = 0; ok && c < 6 && !done() && !there(stop); c++) for (const G &g : W[wide]) { if (!ok || done() || there(stop)) break; ok = group(g.rate, g.len, g.count, g.each); }
  std::printf("groups sent: %d%s\n", groups, stuck ? "; the transmitter got stuck" : ""); return ok || stuck ? 0 : 1;
}
// The goggles' signal itself. The packet (made on this machine, 17813 bytes) goes into the lowest part of the chip's store for host packets, which its test mode does not use; then the
// test packet that the chip repeats by itself is pointed at it for a while. Everything is put back before the chip has finished with it.
inline int wifi_signal(const std::vector<uint8_t> &pk, const char *rec, const char *log, const char *stop) {
  using C = std::chrono::steady_clock; const auto t0 = C::now(); auto ms = [&] { return std::chrono::duration<double, std::milli>(C::now() - t0).count(); }; auto nap = [](double m) { std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(m)); };
  setvbuf(stdout, nullptr, _IOLBF, 0); auto there = [](const char *p) { struct stat s; return !stat(p, &s); }; auto size = [&]() -> long long { struct stat s; return stat(rec, &s) ? 0 : (long long)s.st_size; };
  auto done = [&] { FILE *f = std::fopen(log, "r"); if (!f) return true; bool d = false; char l[1024]; while (std::fgets(l, sizeof l, f)) d |= std::strstr(l, "dump done") != nullptr; std::fclose(f); return d; };
  Npi n; auto bad = [&](const char *w) { std::printf("failed: %.0f ms: %s%s%s\n", ms(), w, n.why.empty() ? "" : ": ", n.why.c_str()); return 1; };
  if (pk.size() != 17813) return bad("the signal could not be made"); if (!n.open()) return bad("no way to the chip");
  constexpr uint32_t AT = 0x40310000, MARK = 0x18e080 + 0x30 + 8 * 39, IDLE = 10, SENDING = 0, LO = 0x40300000, HI = 0x40350000; constexpr size_t W = (17813 + 3) / 4; uint32_t v = 0, e[3] = {};
  if (!n.peek(0x182d38, &v, 1) || v != 0x18fa24) return bad("the Wi-Fi chip's software is not the one this test was made for");
  if (!n.peek(0x18cba8, e, 3) || e[0] != (117u | 117u << 16) || (e[1] & 0xffff) != 1664 || e[2] < AT + 0x20000 || e[2] >= HI) { std::printf("store: %08x %08x %08x\n", e[0], e[1], e[2]); return bad("the chip's packet store is in use"); }
  // The chip keeps a mark for every buffer it knows and stops itself when a packet comes back from one that was not marked as sending. Number 39 begins where our signal goes.
  uint32_t mark[2] = {}; if (!n.peek(MARK, mark, 2) || mark[0] != AT || mark[1] != IDLE) { std::printf("mark: %08x %u\n", mark[0], mark[1]); return bad("the chip's packet store is in use"); }
  std::vector<uint32_t> want(W), was(W), now(W); std::memcpy(want.data(), pk.data(), pk.size());
  auto readall = [&](std::vector<uint32_t> &o) { for (size_t i = 0; i < W; i += 128) if (!n.peek(AT + uint32_t(4 * i), &o[i], uint8_t(std::min<size_t>(128, W - i)))) return false; return true; };
  auto write = [&](const std::vector<uint32_t> &o) { for (size_t i = 0; i < W; i++) if (!n.poke(AT + uint32_t(4 * i), o[i])) return false; return readall(now) && now == o; };
  if (!readall(was)) return bad("the chip's packet store cannot be read"); std::memcpy((uint8_t *)want.data() + 17813, (uint8_t *)was.data() + 17813, 3);
  if (!write(want)) { bad("the signal did not get into the chip"); write(was); return 1; } std::printf("%.0f ms: the signal is in the chip, every byte checked\n", ms());
  int r = 1; uint32_t d = 0, u = 0, l[2] = {};
  while (!size() && !there(stop) && ms() < 90000) nap(5);
  if (!size() || there(stop)) bad("the recording did not begin");
  else {
    std::printf("%.0f ms: the recording has begun\n", ms()); const uint32_t many = 4500;           // 4.7 s at most, whatever happens here
    if (!n.num(Npi::RATE, 22) || !n.num(Npi::LEN, 17813) || !n.num(Npi::COUNT, many) || !n.go(Npi::TX)) bad("the chip did not begin to send");
    else { const double s = ms(); bool on = false;
      if (n.peek(0x182d3c, &d, 1) && d >= LO && d < HI && !(d & 3) && n.peek(d + 0x28, &u, 1) && u >= LO && u < HI && !(u & 3) && n.peek(d + 0x10, l, 1) && n.peek(d + 0x2c, l + 1, 1) && l[0] >> 16 == 17817 && l[1] >> 16 == 17787) on = n.poke(MARK + 4, SENDING) && n.poke(d + 0x28, AT) && n.peek(d + 0x28, &v, 1) && v == AT;
      std::printf("%.0f ms: packet %08x, buffer %08x, lengths %u and %u: %s\n", ms(), d, u, l[0] >> 16, l[1] >> 16, on ? "sending the signal" : "NOT switched");
      while (on && ms() - s < 3000 && !done() && !there(stop)) nap(20);
      bool back = true; if (on) { back = false; for (int i = 0; i < 3 && !back; i++) back = n.poke(d + 0x28, u) && n.peek(d + 0x28, &v, 1) && v == u; } uint32_t left = 1; n.peek(0x18fa24, &left, 1); std::printf("%.0f ms: %s, %u of %u packets left\n", ms(), back ? "switched back" : "NOT switched back", left, many);
      nap(10); n.num(Npi::COUNT, 1); left = 1; for (const double q = ms(); left && ms() - q < 6000;) { nap(3); if (!n.peek(0x182d3c, &left, 1)) break; }
      if (left) { n.go(Npi::TXSTOP); std::puts("the transmitter got stuck"); } std::printf("%.0f ms: %s\n", ms(), left ? "NOT finished" : "finished"); if (!left) n.poke(MARK + 4, IDLE); if (on && back && !left) { r = 0; std::puts("signal sent"); } } }
  std::printf("%.0f ms: the chip's memory is %s\n", ms(), write(was) ? "as it was before" : "NOT as before: no answer"); return r;
}
// The same signal at exact times. chip/beat.c, a kilobyte, goes where the chip's software keeps its WPA3 code, which its test mode does not use. It is started by a command that the test mode has no
// use for, takes over from the chip's own "test packet was sent", and works out for each packet how the chip is going to scramble it. It ends by itself after nA + nB packets.
inline int wifi_timing(const std::vector<uint8_t> &pk, const char *rec, const char *log, const char *stop) {
  using C = std::chrono::steady_clock; const auto t0 = C::now(); auto ms = [&] { return std::chrono::duration<double, std::milli>(C::now() - t0).count(); }; auto nap = [](double m) { std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(m)); };
  setvbuf(stdout, nullptr, _IOLBF, 0); auto there = [](const char *p) { struct stat s; return !stat(p, &s); }; auto size = [&]() -> long long { struct stat s; return stat(rec, &s) ? 0 : (long long)s.st_size; };
  auto done = [&] { FILE *f = std::fopen(log, "r"); if (!f) return true; bool d = false; char l[1024]; while (std::fgets(l, sizeof l, f)) d |= std::strstr(l, "dump done") != nullptr; std::fclose(f); return d; };
  Npi n; auto bad = [&](const char *w) { std::printf("failed: %.0f ms: %s%s%s\n", ms(), w, n.why.empty() ? "" : ": ", n.why.c_str()); return 1; };
  if (pk.size() != 17813) return bad("the signal could not be made"); if (!n.open()) return bad("no way to the chip");
  constexpr uint32_t AT = 0x40310000, X = 0x403147d8, S = 0x40318e00, END = 0x40319904, MARK = 0x18e080 + 0x30 + 8 * 39, IDLE = 10, CLOCK = 0x40080200, HOOKS = 0x18ffa8, SENTBY = 0x1671cd, CMD = 0x18fab0, CMDBY = 0x1480af, GAPA = 3000, GAPB = 7163, NA = 254, NB = 250; constexpr size_t W = (17813 + 3) / 4, NC = std::size(beat::CODE); constexpr int HN = 11;
  using V = std::vector<uint32_t>; uint32_t v = 0, e[3] = {}, mark[2] = {};
  auto readall = [&](uint32_t at, V &o) { for (size_t i = 0; i < o.size(); i += 128) if (!n.peek(at + uint32_t(4 * i), &o[i], uint8_t(std::min<size_t>(128, o.size() - i)))) return false; return true; };
  auto write = [&](uint32_t at, const V &o) { for (size_t i = 0; i < o.size(); i++) if (!n.poke(at + uint32_t(4 * i), o[i])) return false; V now(o.size()); return readall(at, now) && now == o; };
  // Everything that is relied on is looked at first. Nothing has been changed until all of it fits.
  if (!n.peek(0x182d38, &v, 1) || v != 0x18fa24) return bad("the Wi-Fi chip's software is not the one this test was made for");
  if (!n.peek(0x18cba8, e, 3) || e[0] != (117u | 117u << 16) || (e[1] & 0xffff) != 1664 || e[2] < AT + 0x20000 || e[2] >= 0x40350000) { std::printf("store: %08x %08x %08x\n", e[0], e[1], e[2]); return bad("the chip's packet store is in use"); }
  if (!n.peek(MARK, mark, 2) || mark[0] != AT || mark[1] != IDLE) { std::printf("mark: %08x %u\n", mark[0], mark[1]); return bad("the chip's packet store is in use"); }
  if (!n.peek(0x182d3c, &v, 1) || v) return bad("the chip is already sending");
  V code(beat::CODE, beat::CODE + NC), codewas(NC), was((END - AT) / 4); uint32_t hook[HN] = {}, cmdby = 0; bool fits = n.peek(CMD, &cmdby, 1) && cmdby == CMDBY; for (int i = 0; i < HN && fits; i++) fits = n.peek(HOOKS + 44 * uint32_t(i), &hook[i], 1) && hook[i] == SENTBY;
  if (!fits) return bad("the chip's tables are not as expected"); if (!readall(beat::AT, codewas) || !readall(AT, was)) return bad("the chip's memory cannot be read");
  uint32_t sum = 0; for (uint32_t w : codewas) sum = (sum << 5 | sum >> 27) ^ w; if (sum != beat::BEFORE) { std::printf("sum: %08x\n", sum); return bad("the chip's program is not as expected"); }
  { uint32_t a = 0, b = 0; const double x0 = ms(); if (!n.peek(CLOCK, &a, 1)) return bad("no clock"); const double x1 = ms(); nap(200); const double y0 = ms(); if (!n.peek(CLOCK, &b, 1)) return bad("no clock"); const double y1 = ms(), r = (b - a) / 1e3 / ((y0 + y1 - x0 - x1) / 2); std::printf("%.0f ms: the chip's clock runs at %.3f per microsecond\n", ms(), r); if (r < .97 || r > 1.03) return bad("the chip's clock is not as expected"); }
  // The chip has a data cache that keeps what is written until it needs the room (write-back), and a separate cache for instructions. So code that was written has to be pushed out to the memory, and the
  // instructions' cache told to forget the place, before it is run. Registers and commands as in the maker's own library (hal_uwp5, soc/cache.h) and in this chip's software.
  constexpr uint32_t DC = 0x401e0000, IC = 0x401c0000, FROM = beat::AT & ~31u, TO = (beat::AT + uint32_t(4 * NC) + 31) & ~31u;
  auto order = [&](uint32_t c, uint32_t what) { for (int t = 0; t < 5; t++) { uint32_t q[2] = {}, st = 0, was2 = 0;
      if (!n.peek(c + 0x6c, &was2, 1) || !n.poke(c + 0x6c, was2 | 1) || !n.poke(c + 0x50, FROM) || !n.poke(c + 0x54, TO) || !n.poke(c + 0x58, 0x80000000u | what)) return false;
      for (int i = 0; i < 50 && !(st & 1); i++) if (!n.peek(c + 0x64, &st, 1)) return false;
      const bool ours = n.peek(c + 0x50, q, 2) && !((q[0] ^ FROM) & 0x3ffffe0) && !((q[1] ^ TO) & 0x3ffffe0); if (!n.poke(c + 0x6c, was2 | 1)) return false; if (!(st & 1)) std::printf("cache %08x: order %u not confirmed (%08x)\n", c, what, st); if (ours) return true; }   // the chip's own use of the same registers can come between
    return false; };
  auto sync = [&](const V &o) { V now(o.size()); return order(DC, 9) && readall(beat::AT, now) && now == o && order(IC, 5); };   // read again after the data cache let go of it: now it comes from the memory
  { uint32_t q[2][8] = {}, m[2] = {}; if (!n.peek(IC, q[0], 8) || !n.peek(DC, q[1], 8) || !n.peek(IC + 0x40, &m[0], 1) || !n.peek(DC + 0x40, &m[1], 1)) return bad("the chip's caches cannot be read");
    for (int i = 0; i < 2; i++) { std::printf("%s cache: mode %08x, blocks", i ? "data" : "code", m[i]); for (uint32_t w : q[i]) std::printf(" %08x", w); std::puts(""); } }
  // The scrambler: x^7 + x^4 + 1, from 62 after a start: at 40 MHz that is 6 steps before the 37 seen at 20 MHz. Checked on every packet of two recordings, test/rule_check.py. Word j: its 32 bits from bit 16 + 32 j on, as they meet the packet's words. x: the packet without the scrambling it was made for (71).
  auto bits = [](int s, size_t skip) { for (size_t i = 0; i < skip; i++) s = (s << 1 | ((s >> 6 ^ s >> 3) & 1)) & 127; return [s](size_t) mutable { uint32_t w = 0; for (int b = 0; b < 32; b++) { const int k = (s >> 6 ^ s >> 3) & 1; w |= uint32_t(k) << b; s = (s << 1 | k) & 127; } return w; }; };
  V x(W), head(18 + 127); std::memcpy(x.data(), pk.data(), pk.size()); { auto g = bits(71, 16); for (size_t i = 0; i < W; i++) { const uint32_t k = g(i); if (i >= 6) x[i] ^= k; } } { auto g = bits(62, 16); for (size_t i = 0; i < 127; i++) head[18 + i] = g(i); }
  head[2] = 1; head[6] = GAPA; head[7] = 3; head[8] = GAPB; head[9] = NB;
  bool stuck = false; int r = 1;
  auto back = [&] { bool ok = true; for (int i = 0; i < HN; i++) ok &= n.poke(HOOKS + 44 * uint32_t(i), SENTBY); ok = ok && n.poke(CMD, CMDBY) && write(beat::AT, codewas) && sync(codewas) && write(AT, was); std::printf("%.0f ms: the chip's memory is %s\n", ms(), ok ? "as it was before" : "NOT as before: no answer"); };
  if (!write(X, x) || !write(S, head) || !write(beat::AT, code) || !sync(code)) { bad("the signal did not get into the chip"); back(); return 1; }
  std::printf("%.0f ms: the signal is in the chip, every byte checked, and its program is in the memory\n", ms());
  while (!size() && !there(stop) && ms() < 90000) nap(5);
  if (!size() || there(stop)) { bad("the recording did not begin"); back(); return 1; }
  std::printf("%.0f ms: the recording has begun\n", ms());
  // One packet the chip's own way: this sets the transmitter up, and the scrambler starts afresh.
  uint32_t left = 1; if (!n.num(Npi::RATE, 22) || !n.num(Npi::LEN, 17813) || !n.num(Npi::COUNT, 1) || !n.go(Npi::TX)) { bad("the chip did not begin to send"); left = 1; }
  else for (const double q = ms(); left && ms() - q < 1000;) { nap(2); if (!n.peek(0x182d3c, &left, 1)) break; }
  if (left) { n.go(Npi::TXSTOP); std::puts("the transmitter got stuck"); stuck = true; }
  else {
    bool on = n.poke(CMD, beat::BEGIN); for (int i = 0; i < HN && on; i++) on = n.poke(HOOKS + 44 * uint32_t(i), beat::SENT);
    uint32_t h[18] = {}, nb = 0; bool told = false; auto call = [&](const char *op, const char *what) { if (n.cmd(Npi::BEAT, op, 4)) return true; const int st = n.status; bad(what); if (st && n.peek(S + 44, e, 2)) std::printf("sleep %u is %u us\n", e[1], e[0]); if (!st) stuck = true; return false; };
    // Sends a packets of the first part and b of the second, and waits for the end.
    auto send = [&](uint32_t a, uint32_t b2) { if (!n.poke(S + 28, a) || !n.poke(S + 36, b2) || !n.poke(S + 16, 0) || !call("\2\0\0\0", "the program did not send")) return false;
      const char *slow = std::getenv("KOOKA_NPI_SOCK"); const double b = ms(), most = ((a * GAPA + b2 * h[8]) / 1e3 + 500) * (slow ? 6 : 1);   // the emulated chip of the tests is slower
      while (true) { nap(a + b2 > 9 ? 40 : 3); if (!n.peek(S, h, 18)) { stuck = true; break; } if (h[4] && !h[0]) break; if (!told && (ms() - b > most || done() || there(stop))) { told = true; n.poke(S + 12, 1); } if (ms() - b > most + 1500) { stuck = true; break; } }
      return !stuck && !told && h[15] == a + b2 && !h[13]; };
    // One thing after the other: the program runs at all and measures; three packets; then the real thing.
    if (on) on = call("\1\0\0\0", "the program did not start") && n.peek(S, h, 18); nb = h[9];
    if (on) { std::printf("%.0f ms: the program runs: %u us to prepare a packet, sleep %u is %u us\n", ms(), h[17], h[12], h[11]); on = send(3, 0); std::printf("%.0f ms: three packets: %s, %u came back\n", ms(), on ? "good" : "NOT good", h[15]); if (!on && !stuck && !told) bad("the first three packets did not all come back"); }
    if (on) { std::printf("%.0f ms: sending the signal\n", ms()); const bool good = send(NA, nb);
      std::printf("%.0f ms: %s: %u packets, %u too late, %u from an interrupt, %u strange; %u us to prepare one, last wait %u us\n", ms(), stuck ? "NOT finished" : "finished", h[15], h[10], h[13], h[14], h[17], h[16]);
      V t(std::min<uint32_t>(h[15], 560)); if (!stuck && !t.empty() && readall(S + 580, t)) { for (int part = 0; part < 2; part++) { const size_t lo = part ? NA : 0, hi = std::min<size_t>(t.size(), part ? NA + h[9] : NA); const uint32_t gap = part ? h[8] : GAPA; if (hi < lo + 3) continue; uint32_t least = ~0u, most2 = 0; int off = 0; for (size_t i = lo + 1; i < hi; i++) { const uint32_t d = t[i] - t[i - 1]; least = std::min(least, d); most2 = std::max(most2, d); off += d + 5 < gap || d > gap + 5; } std::printf("handed over: every %u us: %zu gaps, shortest %u, longest %u, %d more than 5 us off\n", gap, hi - lo - 1, least, most2, off); } }
      if (good) { r = 0; std::puts("signal sent"); } else if (!stuck && !told) bad("the program ended early"); } }
  if (stuck) { std::puts("the transmitter got stuck"); std::puts("the chip's memory is NOT as before: it is left alone"); return 1; }
  back(); return r;
}
// Calls a VTX: the goggles' signal every 7.163 ms, each time the one with the next number, for 30 seconds at most (chip/caller.c, src/recipe.h). Goes the way of wifi_timing, step by step.
// go: a file that this waits for before it sends. Ends when the recording is finished, or by itself.
// steps: seconds for each 32 messages; one step alone is the VTX test. rec: a recording that has to have begun before the last step, or null.
// For watching live: goes on until `secs` are over. link: the file in which the receiver says when it last heard a VTX (live.h). bind: the first four sets are the steps of a binding, the fifth the search of an ordinary link; else 1 search, 2 connected.
// both: from the goggles' own menu, where nobody says which one it is: by turns the search for a VTX that is bound already (12 s) and the call for one in bind mode (10 s), until one answers; also after a loss. A sixth set then: an ordinary link, connected.
// state: a file for one word, what is going on (notes.h), or null.
struct LiveCall { double secs; bool bind; const char *link; bool both = false; const char *state = nullptr;
  // vtx: the VTX that belongs to these goggles, 0: none yet. One in bind mode says its ID (live.h); then `make` gives the messages for that one, and `keep` is where the ID is written once it has come back to us.
  uint32_t vtx = 0; std::function<std::vector<avrx::BeaconMessage>(uint32_t)> make = nullptr; const char *keep = nullptr;
  double idle = 0;      // ask: a file with a number and the name of a setting for the VTX (menu.h); set: the messages for one, on top of make()'s
  const char *ask = nullptr; std::function<std::vector<avrx::BeaconMessage>(uint32_t, const std::string &)> set = nullptr; };      // idle: seconds without any VTX after which it ends; then `secs` is no limit but a very long time
inline int wifi_call(const std::vector<avrx::BeaconMessage> &msgs, const std::vector<double> &steps, double offset, const char *rec, double least, const char *log, const char *stop, const LiveCall *live = nullptr) {
  using Cl = std::chrono::steady_clock; const auto t0 = Cl::now(); auto ms = [&] { return std::chrono::duration<double, std::milli>(Cl::now() - t0).count(); }; auto nap = [](double m) { std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(m)); };
  setvbuf(stdout, nullptr, _IOLBF, 0); auto there = [](const char *q) { struct stat s; return !stat(q, &s); };
  auto done = [&] { FILE *f = std::fopen(log, "r"); if (!f) return false; bool d = false; char l[1024]; while (std::fgets(l, sizeof l, f)) d |= std::strstr(l, "dump done") != nullptr; std::fclose(f); return d; };
  Npi n; auto bad = [&](const char *w) { std::printf("failed: %.0f ms: %s%s%s\n", ms(), w, n.why.empty() ? "" : ": ", n.why.c_str()); return 1; };
  using V = std::vector<uint32_t>; constexpr uint32_t BUF = recipe::BUF, S = recipe::S, MARK = 0x18e080 + 0x30 + 8 * 39, IDLE = 10, CLOCK = 0x40080200, HOOKS = 0x18ffa8, SENTBY = 0x1671cd, CMD = 0x18fab0, CMDBY = 0x1480af, GAP = 7163, MOST = 8400; constexpr int HN = 11;
  enum { DESC, ORIG, N, STOP, DONE, NEXT, GAPW, SLOT, TOT, LATE, TICK, UNIT, ISR, WARN, SENT, TAKE, SPIN, WORST, READY, SYMBOLS, EVERY, LOGW = 24 };
  std::vector<recipe::Piece> load, more; { const recipe::Kitchen k(offset); if (!steps.empty() && msgs.size() == 32 * steps.size()) load = recipe::pieces(k, msgs, GAP, &more); } if (load.empty()) return bad("the signals could not be made");
  // The packet itself is written by the chip, the full length of it.
  if (!n.open()) return bad("no way to the chip"); uint32_t v = 0, e[3] = {}, mark[2] = {};
  auto readall = [&](uint32_t at, V &o) { for (size_t i = 0; i < o.size(); i += 128) if (!n.peek(at + uint32_t(4 * i), &o[i], uint8_t(std::min<size_t>(128, o.size() - i)))) return false; return true; };
  auto same = [&](uint32_t at, const V &o) { V now(o.size()); return readall(at, now) && now == o; };
  auto poke = [&](uint32_t at, const V &o) { for (size_t i = 0; i < o.size(); i++) if (!n.poke(at + uint32_t(4 * i), o[i])) return false; return same(at, o); };
  size_t chunk = 124; auto fast1 = [&](uint32_t at, const V &o) { for (size_t i = 0; i < o.size(); i += chunk) { const uint32_t q = uint32_t(std::min(chunk, o.size() - i)); std::vector<uint8_t> b(12 + 4 * q); b[0] = 3; const uint32_t to = at + uint32_t(4 * i); std::memcpy(&b[4], &to, 4); std::memcpy(&b[8], &q, 4); std::memcpy(&b[12], &o[i], 4 * q); if (!n.cmd(Npi::BEAT, b.data(), b.size())) return false; } return same(at, o); };
  // Large pieces first; if they do not arrive whole, smaller ones, then word by word (10 seconds).
  auto fast = [&](uint32_t at, const V &o) { while (chunk) { n.status = 0; if (fast1(at, o)) return true; uint32_t alive = 0; if (!n.peek(0x182d38, &alive, 1)) return false; chunk = chunk > 28 ? 28 : 0; std::printf("loading in pieces of %zu\n", chunk ? 4 * chunk : 4); } return poke(at, o); };
  // Everything that is relied on is looked at first. Nothing has been changed until all of it fits.
  if (!n.peek(0x182d38, &v, 1) || v != 0x18fa24) return bad("the Wi-Fi chip's software is not the one this test was made for");
  if (!n.peek(0x18cba8, e, 3) || e[0] != (117u | 117u << 16) || (e[1] & 0xffff) != 1664 || e[2] < recipe::END || e[2] >= 0x40350000) { std::printf("store: %08x %08x %08x\n", e[0], e[1], e[2]); return bad("the chip's packet store is in use"); }
  if (!n.peek(MARK, mark, 2) || mark[0] != BUF || mark[1] != IDLE) { std::printf("mark: %08x %u\n", mark[0], mark[1]); return bad("the chip's packet store is in use"); }
  if (!n.peek(0x182d3c, &v, 1) || v) return bad("the chip is already sending");
  uint32_t cmdby = 0, hook[HN] = {}; bool fits = n.peek(CMD, &cmdby, 1) && cmdby == CMDBY; for (int i = 0; i < HN && fits; i++) fits = n.peek(HOOKS + 44 * uint32_t(i), &hook[i], 1) && hook[i] == SENTBY; if (!fits) return bad("the chip's tables are not as expected");
  const V code(std::begin(caller::CODE), std::end(caller::CODE)), code2(std::begin(caller::CODE2), std::end(caller::CODE2)); constexpr uint32_t FM = recipe::E, FMEND = 0x1e5190;
  V was1(code.size()), was2((FMEND - FM) / 4), wasp((S - BUF) / 4 + load[1].w.size()); if (!readall(caller::AT, was1) || !readall(FM, was2) || !readall(BUF, wasp)) return bad("the chip's memory cannot be read");
  auto sum = [](const V &o) { uint32_t s = 0; for (uint32_t w : o) s = (s << 5 | s >> 27) ^ w; return s; }; if (sum(was1) != caller::BEFORE || sum(was2) != caller::BEFORE_FM) { std::printf("sums: %08x %08x\n", sum(was1), sum(was2)); return bad("the chip's program is not as expected"); }
  { uint32_t a = 0, b = 0; const double x0 = ms(); if (!n.peek(CLOCK, &a, 1)) return bad("no clock"); const double x1 = ms(); nap(200); const double y0 = ms(); if (!n.peek(CLOCK, &b, 1)) return bad("no clock"); const double y1 = ms(), r = (b - a) / 1e3 / ((y0 + y1 - x0 - x1) / 2); std::printf("%.0f ms: the chip's clock runs at %.3f per microsecond\n", ms(), r); if (r < .97 || r > 1.03) return bad("the chip's clock is not as expected"); }
  // The caches: see wifi_timing. from..to: whole lines of 32 bytes.
  auto order = [&](uint32_t c, uint32_t what, uint32_t from, uint32_t to) { for (int t = 0; t < 5; t++) { uint32_t q[2] = {}, st = 0, old = 0;
      if (!n.peek(c + 0x6c, &old, 1) || !n.poke(c + 0x6c, old | 1) || !n.poke(c + 0x50, from) || !n.poke(c + 0x54, to) || !n.poke(c + 0x58, 0x80000000u | what)) return false;
      for (int i = 0; i < 50 && !(st & 1); i++) if (!n.peek(c + 0x64, &st, 1)) return false;
      const bool ours = n.peek(c + 0x50, q, 2) && !((q[0] ^ from) & 0x3ffffe0) && !((q[1] ^ to) & 0x3ffffe0); if (!n.poke(c + 0x6c, old | 1)) return false; if (!(st & 1)) std::printf("cache %08x: order %u not confirmed (%08x)\n", c, what, st); if (ours) return true; }
    return false; };
  auto sync = [&](uint32_t at, const V &o) { const uint32_t f = at & ~31u, t = (at + uint32_t(4 * o.size()) + 31) & ~31u; return order(0x401e0000, 9, f, t) && same(at, o) && order(0x401c0000, 5, f, t); };
  bool stuck = false, told = false; int r = 1; uint32_t h[24] = {};
  auto call = [&](const char *op, const char *what) { if (n.cmd(Npi::BEAT, op, 4)) return true; const int st = n.status; bad(what); if (!st) stuck = true; return false; };
  // Back to how it was: first the data, with the program's own help, then the ways into the program, then the program's places.
  bool ways = false; auto back = [&] { const auto part = [&](uint32_t f, uint32_t t) { return V(wasp.begin() + (f - BUF) / 4, wasp.begin() + (t - BUF) / 4); }; const uint32_t end = BUF + uint32_t(4 * wasp.size()); const bool quick = ways && fast(BUF, part(BUF, S)) && fast(S + 96, part(S + 96, end)) && poke(S, part(S, S + 96)); bool ok = true;   // the program's own notes last
    for (int i = 0; i < HN; i++) ok &= n.poke(HOOKS + 44 * uint32_t(i), SENTBY); ok = ok && n.poke(CMD, CMDBY) && (quick || poke(BUF, wasp)) && poke(caller::AT, was1) && sync(caller::AT, was1) && poke(FM, was2) && sync(FM, was2); std::printf("%.0f ms: the chip's memory is %s\n", ms(), ok ? "as it was before" : "NOT as before: no answer"); };
  if (!n.poke(S, 0) || !poke(caller::AT, code) || !poke(caller::AT2, code2) || !sync(caller::AT, code) || !sync(caller::AT2, code2) || !n.poke(CMD, caller::BEGIN)) { bad("the program did not get into the chip"); back(); return 1; }
  ways = true; std::printf("%.0f ms: the program is in the chip\n", ms());
  for (auto &q : load) if (!fast(q.at, q.w)) { bad("the signals did not get into the chip"); uint32_t alive = 0; if (n.peek(0x182d38, &alive, 1)) back(); else { std::puts("the transmitter got stuck"); std::puts("the chip's memory is NOT as before: it is left alone"); } return 1; }
  if (!sync(caller::AT2, code2)) { bad("the program did not stay in the chip"); back(); return 1; }      // the data before it shares a line of the cache with it
  // It measures without sending anything; what it has put together is compared with what it should be, for a few numbers.
  const recipe::Kitchen k(offset); auto scr = [](uint32_t num, V o) { int s = 62; for (uint32_t i = 0; i < (num % 127 * 66 + 16) % 127; i++) s = (s << 1 | ((s >> 6 ^ s >> 3) & 1)) & 127; for (uint32_t &w : o) for (int b = 0; b < 32; b++) { const int q = (s >> 6 ^ s >> 3) & 1; w ^= uint32_t(q) << b; s = (s << 1 | q) & 127; } return o; };
  bool on = true; uint32_t slowest = 0; for (uint32_t i : {0u, 5u, 31u}) { if (!on) break; on = n.poke(S + 4 * SLOT, i) && n.poke(S + 4 * N, 40 * i + 1) && call("\1\0\0\0", "the program did not start") && n.peek(S, h, 24); if (!on) break; slowest = std::max(slowest, h[TAKE]); V now(recipe::PW), want = scr(40 * i + 1, k.original(msgs[i])); if (!readall(BUF, now)) { on = false; stuck = true; break; }
    int off = 0; for (size_t w = 6; w + 1 < now.size(); w++) off += now[w] != want[w]; off += ((now.back() ^ want.back()) & 0xff) != 0; if (off) { std::printf("number %u: %d words differ\n", i, off); bad("the chip put a packet together wrongly"); on = false; } }
  if (on) std::printf("%.0f ms: the program runs: %u us to put a packet together, sleep %u is %u us\n", ms(), slowest, h[UNIT], h[TICK]);
  if (on && slowest > 5500) { const uint32_t every = slowest > 12500 ? 0 : slowest > 5500 ? 2 : 1; if (!every) { bad("the chip is too slow for this"); on = false; } else { std::printf("too slow for every place: every %u. one is used\n", every); on = n.poke(S + 4 * EVERY, every); } }
  if (on && there(stop)) { bad("stopped before anything was sent"); on = false; told = true; }
  if (!on) { if (stuck) { std::puts("the transmitter got stuck"); std::puts("the chip's memory is NOT as before: it is left alone"); } else back(); return 1; }
  std::printf("%.0f ms: the signals are in the chip and checked\n", ms());
  // One packet the chip's own way: this sets the transmitter up, and the scrambler starts afresh.
  uint32_t left = 1; if (!n.num(Npi::RATE, 22) || !n.num(Npi::LEN, 17813) || !n.num(Npi::COUNT, 1) || !n.go(Npi::TX)) bad("the chip did not begin to send");
  else for (const double q = ms(); left && ms() - q < 1000;) { nap(2); if (!n.peek(0x182d3c, &left, 1)) break; }
  if (left) { n.go(Npi::TXSTOP); stuck = true; }
  else {
    for (int i = 0; i < HN && on; i++) on = n.poke(HOOKS + 44 * uint32_t(i), caller::SENT); on = on && n.poke(S + 4 * N, 1) && n.poke(S + 4 * SLOT, 0);
    double heard = -1; auto recording = [&] { struct stat s; if (heard < 0 && rec && !stat(rec, &s) && s.st_size) { heard = ms(); std::printf("%.0f ms: the recording has begun\n", ms()); } return heard >= 0 && ms() - heard > 1200; };
    // hold: this step goes on until the recording has run for 1.2 s, and for `least` seconds at any rate. OpenOFDM records 13 s at most, so it has to begin just before the step that matters; its end stops nothing then.
    auto send = [&](uint32_t total, const char *op, bool hold = false, double least = 0) { bool enough = false; if (!n.poke(S + 4 * TOT, total) || !n.poke(S + 4 * DONE, 0) || !n.poke(S + 4 * STOP, 0) || !call(op, "the program did not send")) return false;
      const char *slow = std::getenv("KOOKA_NPI_SOCK"); const double b = ms(), most = (total * GAP * (h[EVERY] ? h[EVERY] : 1) / 1e3 + 500) * (slow ? 6 : 1); double said = b;
      uint32_t seen = 0; double moved = b; while (true) { nap(total > 9 ? 40 : 3); if (!n.peek(S, h, 24)) { stuck = true; break; } if (h[DONE] && !h[DESC]) break; if (h[SENT] != seen) { seen = h[SENT]; moved = ms(); } else if (ms() - moved > (slow ? 4000 : 1000)) { stuck = true; break; } if (total > 9 && ms() - said > 2000) { said = ms(); std::printf("%.0f ms: %u calls sent\n", ms(), h[SENT]); }
        if (hold && !enough && recording() && ms() - b > 1e3 * least) { enough = true; n.poke(S + 4 * STOP, 1); }
        if (!told && (ms() - b > most || (total > 9 && !rec && done()) || there(stop))) { told = true; n.poke(S + 4 * STOP, 1); } if (ms() - b > most + 1500) { stuck = true; break; } }
      if (hold && !enough && !stuck && !told && !there(stop)) { bad("the recording did not begin"); return false; }
      return !stuck && !h[ISR]; };
    if (on) { on = send(3, "\2\0\0\0") && !told && h[SENT] == 3; std::printf("%.0f ms: three calls: %s, %u came back\n", ms(), on ? "good" : "NOT good", h[SENT]); if (!on && !stuck && !told) bad("the first three calls did not all come back"); }
    if (on && live) {
      // The chip never has leave for more than 3 seconds: this program renews it all the time, so if it dies, the sending ends.
      const uint32_t ev = h[EVERY] ? h[EVERY] : 1, LEASE = 420 / ev; const char *slow = std::getenv("KOOKA_NPI_SOCK"); const double end = ms() + 1e3 * live->secs; double alone = ms(); size_t now = 0; bool good = true, first = true; uint32_t sum2 = 0, late = 0, worst = 0;
      // What the receiver has heard (live.h): seconds since any signal of a VTX, since video, and the ID that a VTX in bind mode has said in the last 3 s, or 0.
      struct Heard { double any = 1e6, video = 1e6; uint32_t vtx = 0; }; auto heard_now = [&] { Heard o; unsigned long long a = 0, v = 0, t = 0; unsigned id = 0; FILE *f = std::fopen(live->link, "r"); if (!f) return o; const int c = std::fscanf(f, "%llu %llu %x %llu", &a, &v, &id, &t); std::fclose(f); const double nw = double(std::chrono::duration_cast<std::chrono::milliseconds>(Cl::now().time_since_epoch()).count()); if (c >= 1 && a) o.any = (nw - double(a)) / 1e3; if (c >= 2 && v) o.video = (nw - double(v)) / 1e3; if (c == 4 && t && nw - double(t) < 3000) o.vtx = id; return o; };
      auto age = [&]() -> double { return heard_now().any * 1e3; };
      auto leg = [&](size_t set, auto &&over) { if (set != now) { if (!fast(more[set].at, more[set].w)) { bad("the next signals did not get into the chip"); uint32_t alive = 0; if (!n.peek(0x182d38, &alive, 1)) stuck = true; return false; } now = set; }
        if (!n.poke(S + 4 * TOT, LEASE) || !n.poke(S + 4 * DONE, 0) || !n.poke(S + 4 * STOP, 0) || !call(first ? "\2\0\0\0" : "\4\0\0\0", "the program did not send")) return false; first = false;
        const double b = ms(); uint32_t seen = 0; double moved = b, heard = -1; bool asked = false; for (;;) { nap(heard >= 0 && ms() - b > 8000 && ms() - heard > 5000 ? 120 : 40);      /* while all is well it is enough to look now and then: every look costs time */ if (!n.peek(S, h, 24)) { stuck = true; break; } if (h[DONE] && !h[DESC]) break; const double t = ms(); if (h[SENT] != seen) { seen = h[SENT]; moved = t; } else if (t - moved > (slow ? 4000 : 1000)) { stuck = true; break; }
          if (asked) continue; if (!n.poke(S + 4 * TOT, h[SENT] + LEASE)) { stuck = true; break; } const double q = age(); if (q < 1000) alone = t; if (q < 250) { if (heard < 0) heard = t; } else heard = -1; if (there(stop) || t > end || (live->idle > 0 && t - alone > 1e3 * live->idle)) told = true; if (told || over((t - b) / 1e3, heard < 0 ? 0 : (t - heard) / 1e3, q / 1e3)) { asked = true; n.poke(S + 4 * STOP, 1); } }
        sum2 += h[SENT]; late += h[LATE]; worst = std::max(worst, h[WORST]); if (!stuck && !asked) { bad("the sending ended by itself"); return false; } return !stuck && !h[ISR]; };
      auto say = [&](const char *w, const char *word) { std::printf("%.0f ms: state: %s\n", ms(), w); if (!live->state) return; const std::string t = std::string(live->state) + ".new"; if (FILE *f = std::fopen(t.c_str(), "w")) { std::fprintf(f, "%s\n", word); std::fclose(f); std::rename(t.c_str(), live->state); } }; std::printf("%.0f ms: calling\n", ms());
      const size_t LINK = live->bind ? 4 : 0; size_t ON = live->bind ? 3 : 1; bool bound = !live->bind, back2 = false; uint32_t ours = live->vtx; double gone = -1e9; int vain = 0;      /* when the link was lost; how many times in a row there was a signal but never a picture */ auto dwell = [&] { static const double w[] = {.5, 1.5, 3}; return w[vain % 3]; };
      while (good && !told) {
        if (live->both) { bool there2 = false, found = false; uint32_t id = 0; say("looking for the VTX", "look");
          while (good && !told && !there2 && !found) {
            // A VTX that was there a moment ago has most likely restarted, which takes 20 s: then its own calls go on for that long, before one in bind mode is asked for.
            const bool wait = ms() - gone < 5000; if (ours) good = leg(4, [&](double t, double q, double) { there2 = t > 1.1 && q > dwell(); return there2 || t > (wait ? 26 : 12); });
            // Any VTX in bind mode. It says its ID with every answer; if that cannot be read within 4 s, it is taken for the one that we know.
            if (good && !told && !there2) good = leg(0, [&](double t, double q, double) { id = heard_now().vtx; found = t > 1 && ((q > .5 && id) || (q > 4 && ours)); return found || t > (ours ? 10 : 30); });
            // The one that is ours answers these calls as well after a start. It need not be bound again: only if it does not take its own calls.
            if (good && !told && found && id && id == ours) { std::printf("%.0f ms: it is the one that is ours\n", ms()); good = leg(4, [&](double t, double q, double) { there2 = t > 1.1 && q > dwell(); return there2 || t > 5; }); if (there2) found = false; } }
          if (!good || told) break; ON = 5;
          if (found) {
            if (id && id != ours) {      // its own calls are made while the general ones go on
              std::vector<recipe::Piece> l2, m2; std::atomic<bool> ready{false}; std::thread th([&] { l2 = recipe::pieces(k, live->make(id), GAP, &m2); ready = true; }); const double a = ms(); good = leg(0, [&](double, double, double) { return ready.load(); }); th.join();
              if (!good || told) break; if (l2.empty() || m2.size() != more.size()) { bad("the calls for this VTX could not be made"); good = false; break; } more = std::move(m2); ours = id; std::printf("%.0f ms: VTX %08x, its calls took %.0f ms\n", ms(), id, ms() - a); }
            say("found, taking it over", "take"); good = leg(1, [&](double t, double, double) { return t > 2; }); if (!good || told) break;
            say("waiting for it to restart", "back"); there2 = false; good = leg(2, [&](double t, double q, double) { there2 = t > 2 && q > .3; return there2 || t > 25; }); if (!good || told) break; if (!there2) { std::printf("%.0f ms: it did not come back\n", ms()); continue; } ON = 3;
            if (live->keep) { const std::string t = std::string(live->keep) + ".new"; if (FILE *f = std::fopen(t.c_str(), "w")) { std::fprintf(f, "%08x\n", ours); std::fclose(f); std::rename(t.c_str(), live->keep); } } } }
        else         if (!bound) { bool found = false; say("press the bind button", "look"); good = leg(0, [&](double t, double q, double) { found = q > .8 && t > 1; return found || t > 60; }); if (!good || told) break; if (!found) { bad("no VTX in bind mode answered"); break; }
          say("found, taking it over", "take"); good = leg(1, [&](double t, double, double) { return t > 2; }); if (!good || told) break;
          say("waiting for it to restart", "back"); found = false; good = leg(2, [&](double t, double q, double) { found = t > 2 && q > .3; return found || t > 25; }); if (!good || told) break; if (!found) { say("it did not come back, once more", "look"); if (back2) { bad("the VTX did not come back"); break; } back2 = true; continue; } bound = true; }
        else { say("looking for the VTX", "look"); good = leg(LINK, [&](double t, double q, double) { return t > 1.1 && q > .3; }); if (!good || told) break; }
        say("connected", "on"); const double b = ms(); bool seen = false; auto dropped = [&](double t, double q) { const double v = heard_now().video; if (v < t - .5) seen = true; return (t > 5 && (q > 2.5 || (t > 6 && v > 4))) || (!seen && t > 3 && q > 1.5); };
        for (int last = 0;;) {      // a setting for the VTX goes out in the same calls, until it answers, 8 s at most
          std::string what; int number = 0; auto wanted = [&] { if (!live->ask || !live->both) return false; char w[32] = ""; int k = 0; if (FILE *f = std::fopen(live->ask, "r")) { if (std::fscanf(f, "%d %31s", &k, w) != 2) k = 0; std::fclose(f); } if (!k || k == last) return false; number = k; what = w; return true; }; bool want = false;
          good = leg(ON, [&](double t, double, double q) { return dropped(t, q) || (ms() - b > 3000 && q < .3 && (want = wanted())); }); if (!good || told || !want) break;
          last = number; std::vector<recipe::Piece> l2, m2; std::atomic<bool> ready{false}; std::thread th([&] { const auto x = live->set(ours, what); if (x.size() == msgs.size()) l2 = recipe::pieces(k, x, GAP, &m2); ready = true; }); const double a = ms(); good = leg(ON, [&](double, double, double) { return ready.load(); }); th.join(); if (!good || told) break;
          if (l2.empty() || m2.size() != more.size() || m2[5].at != more[5].at || m2[5].w.size() != more[5].w.size()) { std::printf("%.0f ms: %s: the calls for it could not be made\n", ms(), what.c_str()); continue; }
          auto ok = [&] { int g = 0; if (FILE *f = std::fopen(live->link, "r")) { if (std::fscanf(f, "%*s %*s %*s %*s %d", &g) != 1) g = 0; std::fclose(f); } return g == number; };
          std::swap(more[5], m2[5]); now = 99; bool yes = false; const double c = ms(); good = leg(5, [&](double t, double, double q) { yes = ok(); return yes || t > 8 || q > 2.5; }); std::swap(more[5], m2[5]); now = 99; std::printf("%.0f ms: %s: %s after %.1f s, its calls took %.0f ms\n", ms(), what.c_str(), yes ? "answered" : "NOT answered", (ms() - c) / 1e3, c - a); if (!good || told) break; ON = 5; }
        if (!good || told) break; say("lost", "lost"); gone = ms(); vain = seen ? 0 : vain + 1; std::printf("%.0f ms: it was there for %.0f s, %s\n", ms(), (ms() - b) / 1e3, seen ? "with a picture" : "never with a picture");
        for (int i = 0; i < 48 && !there(stop); i++) nap(50); }                                // 2.4 s of silence: the VTX lets go of the old link
      if (good && told) say(there(stop) ? "ending" : "the time is over", there(stop) ? "end" : "over"); good = good && told; std::printf("all calls: %u, %u places left out, at most %u us late\n", sum2, late, worst); if (good) { r = 0; std::puts("all calls done"); } }
    else if (on) { std::printf("%.0f ms: calling\n", ms()); bool good = true; const uint32_t ev = h[EVERY] ? h[EVERY] : 1; uint32_t sum2 = 0, late = 0, worst = 0;
      for (size_t i = 0; i < steps.size() && good && !told; i++) {
        if (i) { const double a = ms(); if (!fast(more[i].at, more[i].w)) { bad("the next signals did not get into the chip"); uint32_t alive = 0; if (!n.peek(0x182d38, &alive, 1)) stuck = true; good = false; break; } std::printf("%.0f ms: step %zu, the change took %.0f ms\n", ms(), i + 1, ms() - a); }
        good = send(std::min<uint32_t>(uint32_t(steps[i] * 1e6 / GAP), MOST) / ev, i ? "\4\0\0\0" : "\2\0\0\0", rec && i + 2 == steps.size(), least); sum2 += h[SENT]; late += h[LATE]; worst = std::max(worst, h[WORST]); }
      good = good && sum2 > 100; if (steps.size() > 1) std::printf("all steps: %u calls, %u places left out, at most %u us late\n", sum2, late, worst);
      std::printf("%.0f ms: %s: %u calls, %u places left out, at most %u us late, %u from an interrupt, %u strange; %u us to put one together, last wait %u us\n", ms(), stuck ? "NOT finished" : "finished", h[SENT], h[LATE], h[WORST], h[ISR], h[WARN], h[TAKE], h[SPIN]);
      V t(256); if (!stuck && h[SENT] >= 258 && readall(S + 4 * LOGW, t)) { const uint32_t a = h[SENT] % 256; int off = 0; uint32_t least = ~0u, most = 0; for (uint32_t i = 1; i < 256; i++) { const uint32_t d = t[(a + i) % 256] - t[(a + i - 1) % 256]; least = std::min(least, d); most = std::max(most, d); off += d + 5 < GAP || d > GAP + 5; } std::printf("the last 256: shortest gap %u, longest %u, %d more than 5 us off\n", least, most, off); }
      if (good && !there(stop)) { r = 0; std::puts("all calls done"); } else if (!stuck && !there(stop)) bad("the program ended early"); } }
  if (stuck) { std::puts("the transmitter got stuck"); std::puts("the chip's memory is NOT as before: it is left alone"); return 1; }
  back(); return r;
}
// Copies the memory the chip's Wi-Fi software uses. Only reads.
inline int wifi_read(const char *out, const char *stop) {
  Npi n; if (!n.open()) { std::printf("failed: %s\n", n.why.c_str()); return 1; } FILE *f = std::fopen(out, "wb"); if (!f) { std::perror("wifi-read"); return 1; } uint32_t b[128]; const auto t0 = std::chrono::steady_clock::now(); bool ok = true; size_t w = 0;
  for (const auto &r : {std::pair<uint32_t, uint32_t>{0x100000, 0x1a0000}, {0x200000, 0x237000}}) for (uint32_t a = r.first; ok && a < r.second; a += sizeof b) { struct stat s; if (!stat(stop, &s) || std::chrono::steady_clock::now() - t0 > std::chrono::seconds(60) || !n.peek(a, b, 128)) { std::printf("memory: ended at %08x: %s\n", a, n.why.c_str()); ok = false; break; } w += std::fwrite(b, 1, sizeof b, f); }
  std::fclose(f); std::printf("memory: %zu bytes read in %.1f s\n", w, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()); return ok ? 0 : 1;
}
#endif
