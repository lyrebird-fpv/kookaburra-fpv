// SPDX-License-Identifier: GPL-2.0-only
// The question of the VTX test: does a VTX answer the goggles' calls? In a recording made while the goggles' Wi-Fi chip calls (npi.h, wifi_call): our own calls first, then what lies between them.
// A VTX follows the calls: its burst starts 1.29 ms after the beginning of the goggles' signal and lasts 5.3 ms. The answer is read by third_party/reply.h.
#pragma once
#include <atomic>
#include <map>
#include <thread>
#include "iqp.h"
#include "wlan.h"
#include "../third_party/reply.h"
namespace answer {
using avrx::ci16; using cf = std::complex<float>;
constexpr double PERIOD = 7.163055, LEAD = .0432, FROM = 1.15, LEN = 5.7;      // ms: beacon after the start of its packet; the window for the burst, after the start of the packet
struct Window { double at = 0; bool sync = false, any = false; float cp = 0, db = -99, quality = 0; int state = 0; uint32_t vtx = 0, goggles = 0; double khz = 0; };
// 27 MS/s -> 20 MS/s around f Hz.
inline std::vector<cf> cut(const std::vector<ci16> &in, int64_t at, int n, double f) {
  constexpr int UP = 20, DN = 27, T = 96; static const auto H = [] { std::vector<float> h(size_t(UP * T)); auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= x * x / (4. * k * k); s += t; } return s; };
    for (int p = 0; p < UP; p++) for (int k = 0; k < T; k++) { const double x = k - (T / 2 - 1) - double(p) / UP, y = x / (T / 2.), a = M_PI * x * 20 / 27; h[size_t(p * T + k)] = float((std::abs(a) < 1e-9 ? 1 : std::sin(a) / a) * (std::abs(y) < 1 ? i0(6 * std::sqrt(1 - y * y)) / i0(6) : 0) * 20 / 27); } return h; }();
  const int64_t m = int64_t(n) * DN / UP + T + 2; std::vector<cf> x(static_cast<size_t>(m)), o(static_cast<size_t>(n)); for (int64_t i = 0; i < m; i++) { const int64_t q = at - (T / 2 - 1) + i; if (q < 0 || q >= int64_t(in.size())) continue; const double t = f / 27e6 * double(i), a = -2 * M_PI * (t - std::floor(t)); x[size_t(i)] = cf(in[size_t(q)].re, in[size_t(q)].im) * cf(float(std::cos(a)), float(std::sin(a))); }
  for (int j = 0; j < n; j++) { const int64_t u = int64_t(j) * DN, i = u / UP; const float *c = &H[size_t(u % UP) * T]; cf r = 0; for (int k = 0; k < T; k++) r += x[size_t(i + k)] * c[k]; o[size_t(j)] = r; }
  return o;
}
inline double power(const std::vector<ci16> &in, double from, double to) { double s = 0; size_t n = 0; for (auto i = int64_t(from * 27000); i < int64_t(to * 27000); i++) if (i >= 0 && i < int64_t(in.size()) && (in[size_t(i)].re || in[size_t(i)].im)) { s += double(in[size_t(i)].re) * in[size_t(i)].re + double(in[size_t(i)].im) * in[size_t(i)].im; n++; } return n > size_t((to - from) * 9000) ? s / double(n) : -1; }

// The windows: after every call that was heard, and after those between two of them that were not. What is in them?
inline std::vector<Window> look(const std::vector<ci16> &in, const std::vector<wlan::Sent> &l, double khz0, int threads) {
  std::vector<double> t; for (size_t i = 0; i < l.size(); i++) { if (i) { const int k = int(std::lround((l[i].at - l[i - 1].at) / PERIOD)); if (std::abs(l[i].at - l[i - 1].at - k * PERIOD) < .1 && k < 20) for (int j = 1; j < k; j++) t.push_back(l[i - 1].at + j * PERIOD); } t.push_back(l[i].at); }
  std::vector<Window> w(t.size()); std::atomic<size_t> next{0}; auto work = [&] { avrx::ReplyDecoder d; for (size_t i; (i = next++) < w.size();) { Window &o = w[i]; o.at = t[i];
      double q = -1; for (auto [a, b] : {std::pair(1.03, 1.27), std::pair(6.78, 7.12)}) { const double p = power(in, t[i] + a, t[i] + b); if (p > 0 && (q < 0 || p < q)) q = p; } const double p = power(in, t[i] + 1.6, t[i] + 6.3); if (p > 0 && q > 0) o.db = float(10 * std::log10(p / q));
      const auto x = cut(in, int64_t((t[i] + FROM) * 27000), int(LEN * 20000), khz0 * 1e3); const auto r = d.decode(x.data(), nullptr, x.size(), 0); o.sync = d.info.sync && d.info.bpsk >= .25f;   // the pilots of a VTX are there as well: a bare carrier, as our own chip leaks one, looks like a sync too
       o.cp = d.info.cp; o.khz = khz0 + d.info.cfo_hz / 1e3; if (r) { o.any = true; o.vtx = r->vtx; o.goggles = r->goggles; o.quality = r->quality; o.state = d.info.state; } } };
  std::vector<std::thread> pool; for (int i = 1; i < threads; i++) pool.emplace_back(work); work(); for (auto &x : pool) x.join(); return w;
}

inline int listen(const std::vector<ci16> &in, int threads, const std::vector<std::vector<cf>> &calls, double khz0) {
  const auto pk = wlan::packets(in, threads); std::vector<wlan::Sent> l; wlan::beacons(in, pk, calls[0], 2.5e6, &l, &calls);
  // Our calls: right content, and do the numbers go on with the time?
  int right = 0, order = 0, pairs = 0; for (size_t i = 0; i < l.size(); i++) { right += l[i].hit; if (i && l[i].hit && l[i - 1].hit) { const double k = (l[i].at - l[i - 1].at) / PERIOD; if (std::abs(k - std::round(k)) < .01 && k < 20) { pairs++; order += (l[i - 1].number + int(std::lround(k))) % 32 == l[i].number; } } }
  std::printf("our calls       %zu heard, %d right, numbers in order %d of %d\n", l.size(), right, order, pairs);
  if (l.empty()) { std::printf("RESULT: answer calls 0 right 0 order 0 of 0 windows 0 loud 0 synced 0 read 0 vtx 00000000 goggles 00000000 quality 0.00 db 0.0\n"); return 0; }
  auto w = look(in, l, khz0, threads);
  int loud = 0, sync = 0, read = 0; std::vector<float> db; std::map<std::pair<uint32_t, uint32_t>, int> who; float quality = 0; for (auto &o : w) { db.push_back(o.db); loud += o.db > 3; sync += o.sync; if (o.any) { read++; who[{o.vtx, o.goggles}]++; quality += o.quality; } }
  std::nth_element(db.begin(), db.begin() + long(db.size() / 2), db.end()); const float mid = db[db.size() / 2]; std::pair<uint32_t, uint32_t> best{0, 0}; int most = 0; for (auto &[k, n] : who) if (n > most) { most = n; best = k; }
  // A little picture of the time, 40 steps: . nothing, - something louder than the quiet, + a signal of a VTX's kind, # read
  std::string s; for (size_t k = 0; k < 40; k++) { char c = '.'; auto up = [&](char x) { static const std::string o = ".-+#"; if (o.find(x) > o.find(c)) c = x; }; for (size_t i = k * w.size() / 40; i < (k + 1) * w.size() / 40; i++) up(w[i].any ? '#' : w[i].sync ? '+' : w[i].db > 3 ? '-' : '.'); s += c; }
  std::printf("between them    %zu places: %d louder than the quiet (%.1f dB in the middle), %d with a signal of a VTX's kind, %d answers read\ntime            %s\n", w.size(), loud, mid, sync, read, s.c_str());
  for (auto &[k, n] : who) std::printf("answer          VTX %08x, to goggles %s, %d times\n", k.first, k.second == 0xffffffffu ? "any (it is in bind mode)" : [&] { static char b[16]; std::snprintf(b, sizeof b, "%08x", k.second); return b; }(), n);
  int shown = 0; for (auto &o : w) if ((o.any || o.sync) && shown++ < 8) std::printf("  %.1f ms: %.1f dB, likeness %.2f, %+.0f kHz%s\n", o.at, o.db, o.cp, o.khz, o.any ? ", read" : "");
  std::printf("RESULT: answer calls %zu right %d order %d of %d windows %zu loud %d synced %d read %d vtx %08x goggles %08x quality %.2f db %.1f\n", l.size(), right, order, pairs, w.size(), loud, sync, read, best.first, best.second, read ? quality / float(read) : 0.f, mid); return 0;
}
// The question of the bind test: did the VTX take our ID? The recording has short pieces all along and one long piece near the end (keep.h, Sieve). calls: 32 for each of the 4 steps. Gives back the longest piece, for the video decoder.
struct Bound { int calls = 0, right = 0, order = 0, pairs = 0; struct Step { double from = -1, to = -1; int calls = 0, places = 0, loud = 0, sync = 0, any = 0, mine = 0, other = 0; double first = -1; std::vector<float> db; } step[4]; std::string time; std::vector<ci16> longest; double at = 0; };
inline Bound bound(const std::string &file, int threads, const std::vector<std::vector<cf>> &calls, double khz0, uint32_t me, uint32_t vtx) {
  struct Part { std::vector<ci16> x; double at = 0; std::vector<wlan::Sent> l; std::vector<Window> w; }; std::vector<Part> parts; Bound B;
  { IqpReader r(file); r.split = 60; parts.emplace_back(); uint64_t end = 0;
    for (;;) { Part &p = parts.back(); const bool more = r.next(p.x); if (more && r.parted) { p.at = (double(end) - double(p.x.size())) / 27e3; parts.emplace_back(); end = r.clock; continue; } if (!more) { p.at = (double(end) - double(p.x.size())) / 27e3; break; } end = r.clock; } }
  std::erase_if(parts, [](const Part &p) { return p.x.size() < 27 * 3; });
  auto one = [&](Part &p, int n) { const auto pk = wlan::packets(p.x, n); wlan::beacons(p.x, pk, calls[0], 2.5e6, &p.l, &calls, true); p.w = look(p.x, p.l, khz0, n); };
  { std::atomic<size_t> next{0}; auto work = [&] { for (size_t i; (i = next++) < parts.size();) if (parts[i].x.size() < 27000000) one(parts[i], 1); }; std::vector<std::thread> pool; for (int i = 1; i < threads; i++) pool.emplace_back(work); work(); for (auto &t : pool) t.join(); for (auto &p : parts) if (p.x.size() >= 27000000) one(p, threads); }
  int now = 0; double last = -1; int ln = -1, ls = -1; std::map<std::pair<uint32_t, uint32_t>, int> who; size_t big = 0; std::string pic(120, ' '); const double all = parts.empty() ? 1 : std::max(1., parts.back().at + double(parts.back().x.size()) / 27e3);
  for (size_t q = 0; q < parts.size(); q++) { Part &p = parts[q]; if (p.x.size() > parts[big].x.size()) big = q; size_t k = 0;
    for (auto &c : p.l) { B.calls++; B.right += c.hit; if (!c.hit) continue; const int st = c.number / 32, n = c.number % 32; const double t = p.at + c.at; if (st > now) now = st; if (last >= 0) { const double d = (t - last) / PERIOD; if (ls == st || std::abs(d - std::round(d)) < .02) { B.pairs++; B.order += std::abs(d - std::round(d)) < .02 && (ln + int(std::llround(d))) % 32 == n; } } last = t; ln = n; ls = st; Bound::Step &s = B.step[st]; s.calls++; if (s.from < 0) s.from = t; s.to = t; }
    for (auto &o : p.w) { while (k + 1 < p.l.size() && p.l[k + 1].at <= o.at + .01) k++; int st = now; if (k < p.l.size() && p.l[k].hit) st = p.l[k].number / 32; Bound::Step &s = B.step[st]; s.places++; s.loud += o.db > 3; s.sync += o.sync; if (o.db > 3) s.db.push_back(o.db); char c = o.sync ? '+' : o.db > 3 ? '-' : '.';
      if (o.any) { who[{o.vtx, o.goggles}]++; if (o.vtx != vtx) s.other++, c = 'x'; else if (o.goggles == me) { s.mine++; c = '#'; if (s.first < 0) s.first = p.at + o.at; } else { s.any++; c = 'o'; } }
      char &z = pic[std::min<size_t>(119, size_t((p.at + o.at) / all * 120))]; static const std::string rank = " .-+xo#"; if (rank.find(c) > rank.find(z)) z = c; } }
  std::printf("recording       %zu pieces over %.1f s, the longest %.1f s\nour calls       %d heard, %d right, numbers in order %d of %d\n", parts.size(), all / 1e3, parts.empty() ? 0 : double(parts[big].x.size()) / 27e6, B.calls, B.right, B.order, B.pairs);
  static const char *what[4] = {"any VTX in bind mode?", "belong to me", "are you back?", "connected"}; for (int i = 0; i < 4; i++) { auto &s = B.step[i]; float mid = 0; if (!s.db.empty()) { std::nth_element(s.db.begin(), s.db.begin() + long(s.db.size() / 2), s.db.end()); mid = s.db[s.db.size() / 2]; } std::printf("step %d          %5.1f to %5.1f s, %-22s %d calls; in %d places %d loud (%.0f dB), %d of a VTX's kind; read: %d naming any or other goggles, %d naming ours, %d of another VTX\n", i + 1, s.from / 1e3, s.to / 1e3, what[i], s.calls, s.places, s.loud, mid, s.sync, s.any, s.mine, s.other); if (s.first >= 0) std::printf("                first names ours at %.1f s\n", s.first / 1e3); }
  std::printf("time            [%s]\n                . nothing, - loud, + a VTX's kind, o names others, # names our goggles, x another VTX\n", pic.c_str()); for (auto &[k, n] : who) std::printf("answer          VTX %08x to goggles %08x, %d times\n", k.first, k.second, n);
  B.time = pic; if (!parts.empty()) { B.at = parts[big].at; B.longest = std::move(parts[big].x); } return B;
}
}  // namespace answer
