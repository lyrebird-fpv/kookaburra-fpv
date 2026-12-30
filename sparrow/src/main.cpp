// SPDX-License-Identifier: GPL-2.0-only
// kooka-core: does the picture of a WS VTX come out of what the system G3's own radio receives? Works on files only: it never opens the radio and never sends.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include "iqp.h"
#include "keep.h"
#include "play.h"
#include "show.h"
#include "live.h"
#include "resamp.h"
#include "command.h"
#include "synth.h"
#include <numeric>
#include "wlan.h"
#include "npi.h"
#include "answer.h"
#include "recipe.h"
using namespace avrx;
using Clock = std::chrono::steady_clock;
static double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }
static constexpr double PERIOD = 7163.055e-6 * 22.4e6;   // a burst every 7.163 ms, in 22.4 MS/s samples
static constexpr int WIN = 52 * L;                       // a burst is 50 symbols: one more on either side

static bool raw_video = false;   // -R 1: the records' bytes as they came, for tests with other video
struct Result { uint64_t pics = 0, lost = 0, rows = 0, got_rows = 0; uint64_t bursts = 0, hit = 0, blocks = 0, ok = 0, unique = 0, bytes = 0, slow = 0; int mod[7] = {}; double cpu = 0, dec = 0, follow = 0, air = 0, cfo = 0, evm = 0; int nevm = 0; std::vector<uint8_t> video; uint64_t holes = 0; bool found = false; Stages st; };

// How far the receiver was tuned beside the channel: OpenOFDM's was 0.5 MHz off on real goggles, and decoder.h looks only 0.2 MHz to each side.
// Tries a few whole captures with signal in them at steps of 0.3 MHz; the best pilot match wins. 0 = nothing found or close enough.
static void rotate(std::vector<ci16> &v, size_t a, size_t b, double hz) {
  std::complex<double> ph = std::polar(1., -2 * M_PI * std::fmod(hz * double(a) / 27e6, 1.)); const auto st = std::polar(1., -2 * M_PI * hz / 27e6);
  for (size_t i = a; i < std::min(b, v.size()); i++) { const auto q = std::complex<double>(v[i].re, v[i].im) * ph; v[i] = {int16_t(std::clamp(std::lround(q.real()), -32768L, 32767L)), int16_t(std::clamp(std::lround(q.imag()), -32768L, 32767L))}; ph *= st; if (!(i & 1023)) ph /= std::abs(ph); }
}
static double tuning(const Tables &T, const std::vector<ci16> &in, int threads) {
  static const Resamp rs; const int64_t total = int64_t(in.size()) * 112 / 135, w27 = int64_t(WIN) * 135 / 112 + 256; double off = 0; float top = 0; int seen = 0; std::mutex m;
  std::vector<int64_t> at; for (int64_t p = 256; p + WIN + 256 < total; p += WIN) at.push_back(p); std::atomic<size_t> next{0};
  auto work = [&] { std::vector<cf> buf(WIN); for (;;) { const size_t j = next++; { std::lock_guard<std::mutex> l(m); if (j >= at.size() || seen >= 12) return; }
    const int64_t a = at[j] * 135 / 112 - 128; const std::vector<ci16> cut(in.begin() + a, in.begin() + std::min<int64_t>(a + w27, int64_t(in.size()))); int zero = 0; for (size_t i = 0; i < cut.size(); i += 16) zero += !cut[i].re && !cut[i].im;
    if (zero * 64 > int(cut.size()) || cut.size() < size_t(w27)) continue;         // lost samples
    bool first = true;
    for (const double f : {0., .3e6, -.3e6, .6e6, -.6e6, .9e6, -.9e6, 1.2e6, -1.2e6}) {
      auto c = cut; if (f != 0) rotate(c, 0, c.size(), f);
      rs.run(c, 100, WIN, buf.data()); Decoder D(T); D.need = 13; const auto r = D.shot224(buf.data(), WIN); if (first && r.cp < .35f) break;   // need 13: no blocks, only where the pilots are
      std::lock_guard<std::mutex> l(m); seen += first; first = false; if (r.sync && r.score > top) { top = r.score; off = f + r.cfo; }
    } } };
  std::vector<std::thread> th; for (int i = 1; i < threads; i++) th.emplace_back(work); work(); for (auto &t : th) t.join();
  return top > .3f && std::abs(off) > 60e3 ? off : 0;
}

// Everything in the file: find a burst, then follow its period, a few bursts at a time, each worker taking the next one. exact: decoder.h alone (eq: its equaliser rounds).
static Result decode(const Tables &T, const std::vector<ci16> &in, int threads, int eq, bool quiet, bool exact = false, int first = 2) {
  static const Resamp rs; Result R; const int64_t total = int64_t(in.size()) * 112 / 135; R.air = double(in.size()) / 27e6;
  Decoder D(T); D.bits_hint = 2; D.EQ = eq; D.need = 10; std::vector<cf> buf(WIN); std::mutex dm; const FastTables FT(T, D); std::vector<std::unique_ptr<FastDecoder>> F; for (int i = 0; i < threads; i++) F.push_back(std::make_unique<FastDecoder>(FT));
  std::map<int64_t, std::vector<uint8_t>> got; /* by unwrapped number */ int64_t top = -1; const auto t0 = Clock::now(); double carrier = 0; std::atomic<int> hint{first};   // what the last good block had: kept from burst to burst, also inside a batch
  auto one = [&](int64_t at) { rs.run(in, at, WIN, buf.data()); return D.shot224(buf.data(), WIN); };
  auto slow = [&](int64_t at) { std::lock_guard<std::mutex> l(dm); R.slow++; if (!D.can_track()) return one(at); rs.run(in, at, WIN, buf.data()); return D.track224(buf.data(), WIN, L); };
  auto goodn = [](const ShotResult &r) { int n = 0; for (auto &b : r.blocks) n += b.ok; return n; };
  double pos = -1; int miss = 0; bool fresh = false; int64_t scan = 0, look0 = 0; std::vector<ShotResult> look; float bestcp = 0; const int batch = std::max(4, 2 * threads);
  while (true) {
    if (pos < 0) {                                                             // look: half-window steps
      if (scan + WIN > total) break;
      if (look.empty() || scan < look0 || scan >= look0 + int64_t(look.size()) * (WIN / 2)) {       // the next few places, one per core
        look0 = scan; int k = 0; while (k < threads && scan + k * int64_t(WIN / 2) + WIN <= total) k++; look.assign(size_t(k), ShotResult()); std::vector<std::thread> th;
        auto go = [&](int i) { Decoder E(T); E.bits_hint = D.bits_hint; E.EQ = eq; E.need = 10; std::vector<cf> b(WIN); rs.run(in, look0 + i * int64_t(WIN / 2), WIN, b.data()); look[size_t(i)] = E.shot224(b.data(), WIN); };
        for (int i = 1; i < k; i++) th.emplace_back(go, i); go(0); for (auto &t : th) t.join(); }
      auto r = look[size_t((scan - look0) / (WIN / 2))]; bestcp = std::max(bestcp, r.cp);
      if (r.sync && r.sym0 > -WIN && r.score > .1f) { pos = double(scan) + r.sym0; while (pos < 0) pos += PERIOD; D.lock_shift = r.shift; D.adopt(r.cfo, r.layout); carrier = r.cfo * N / 22.4e6; miss = 0; fresh = true; R.found = true; if (!quiet) std::fprintf(stderr, "burst at %.2f ms, carrier off by %.1f kHz\n", pos / 22.4e3, r.cfo / 1e3); } else scan += WIN / 2;
      continue;
    }
    const auto tb = Clock::now(); int n = 0; for (; n < batch && pos + (n + 1) * PERIOD < double(total); n++);
    if (!n) break;
    std::vector<ShotResult> S(n); std::vector<double> costs(n); std::atomic<int> next{0};
    auto work = [&](int w) { for (int i; (i = next++) < n;) { const auto a = Clock::now(); const int64_t at = std::llround(pos + i * PERIOD);
        if (exact || !F[w]->burst(in.data(), int64_t(in.size()), at, carrier, hint, S[i])) { S[i] = slow(at - L); S[i].sym0 += double(at - L); }
        for (auto &q : S[i].blocks) if (q.ok) hint = q.bits;
        costs[i] = since(a); } };
    std::vector<std::thread> th; for (int i = 1; i < std::min(threads, n); i++) th.emplace_back(work, i);
    work(0); for (auto &t : th) t.join();
    // A new lock that reads nothing is a wrong one (half a burst at the edge of a capture can look like a whole one), or the signal has ended: look on from there.
    if (fresh) { bool any = false; for (auto &r : S) { any |= goodn(r) > 0; if (r.sync) R.hit++; } fresh = false; if (!any) { R.found = false; pos = -1; D.lock_shift = 999; scan += WIN / 2; continue; } for (auto &r : S) if (r.sync) R.hit--; }
    double corr = 0; int nc = 0;
    for (int i = 0; i < n; i++) { auto &r = S[i]; R.bursts++; R.cpu += costs[i]; const int g = goodn(r); R.hit += r.sync; R.blocks += 4;
      if (g) { miss = 0; const double e = r.sym0 - (pos + i * PERIOD); if (std::abs(e) < L) { corr += e; nc++; } R.cfo = r.cfo; carrier = r.cfo * N / 22.4e6; D.lock_shift = r.shift; D.adopt(r.cfo, r.layout); } else miss++;
      for (auto &b : r.blocks) { if (b.nsym >= 10) { R.evm += b.evm; R.nevm++; } if (!b.ok) continue; R.ok++; R.mod[b.bits]++; hint = b.bits;
        const int64_t u = top < 0 ? 256 + b.rec.seq : top + int8_t(uint8_t(b.rec.seq - int(top & 255))); top = std::max(top, u); if (!got.count(u)) { R.unique++; R.bytes += b.rec.data.size(); got[u] = b.rec.data; } } }
    R.follow += since(tb); pos += n * PERIOD + (nc ? .5 * corr / nc : 0);
    if (miss >= 24) { scan = int64_t(pos); look.clear(); pos = -1; D.lock_shift = 999; }
  }
  for (auto &f : F) for (int i = 0; i < 6; i++) R.st.t[i] += f->st_.t[i];
  if (!R.found && !quiet) std::fprintf(stderr, "no WS burst found (best prefix match %.2f, a signal gives over 0.35)\n", bestcp);
  R.dec = since(t0); int64_t last = -1; for (auto &g : got) { if (last >= 0) R.holes += uint64_t(g.first - last - 1); last = g.first; }
  if (raw_video) for (auto &g : got) R.video.insert(R.video.end(), g.second.begin(), g.second.end());
  else { CleanStream c([&](const Bytes &a, bool) { R.video.insert(R.video.end(), a.begin(), a.end()); }); for (auto &g : got) c.record(int(g.first & 255), g.second); c.flush(); R.pics = c.stats().pics; R.lost = c.stats().lost_pics; R.rows = c.stats().rows; R.got_rows = c.stats().got_rows; }
  return R;
}
// from, len: seconds of it, len 0 = all.
static std::vector<ci16> load(const std::string &p, bool quiet, double from = 0, double len = 0) { IqpReader r(p); std::vector<ci16> v; if (len > 0) { const size_t want = size_t(len * 27e6); v.reserve(want + 65536); double at = 0; while (at < from * 27e6 && r.next(v)) { at += double(v.size()); v.clear(); } while (v.size() < want && r.next(v)) if (v.size() > want) v.resize(want); return v; } { FILE *q = std::fopen(p.c_str(), "rb"); if (q) { std::fseek(q, 0, SEEK_END); const long z = std::ftell(q); std::fclose(q); if (z > 0) v.reserve(size_t(z) / 3 * 2 + 65536); } } while (r.next(v)); if (!quiet) { const auto &i = r.info; std::printf("file            %llu frames, format %d, %.2f s, level %d of 2047, %.2f %% lost in %llu gaps\n", (unsigned long long)i.frames, i.fmt, double(v.size()) / 27e6, i.peak, v.empty() ? 0 : 100. * double(i.lost) / double(v.size()), (unsigned long long)i.gaps); } return v; }
// A third of a second of a real recording for the goggles' speed test: the first stretch where every block can be read, or the best one.
static int sample(const Tables &T, const std::string &in, const std::string &out, int threads) {
  double off = 0; { const auto x = load(in, true); off = tuning(T, x, threads); } double best = 0, at = 0; const double len = .3;
  for (double s = .5; s < 4; s += .23) { auto x = load(in, true, s, len); if (double(x.size()) < len * 26e6) break; if (off != 0) rotate(x, 0, x.size(), off); const auto r = decode(T, x, threads, 0, true); const double g = r.blocks ? double(r.ok) / double(r.blocks) : 0; if (g > best) { best = g; at = s; } if (g > .99) break; }
  if (best < .3) { std::puts("this recording has no stretch that can be read"); return 1; }
  FILE *f = std::fopen(in.c_str(), "rb"), *o = std::fopen(out.c_str(), "wb"); if (!f || !o) throw std::runtime_error("cannot copy the sample"); uint8_t h[16]; std::vector<uint8_t> b; double t = 0; bool ok = true;
  while (t < (at + len + .002) * 27e6 && std::fread(h, 1, 16, f) == 16) { auto u16 = [&](int i) { return h[i] | h[i + 1] << 8; }; const int fmt = h[6] & 15, n = u16(8); if (u16(0) != 0x5149 || u16(2) != 0x3150 || fmt < 7 || fmt > 9) { ok = false; break; }
    b.resize(fmt == 8 ? size_t(2) * n : fmt == 7 ? size_t(n) : size_t(n + 1) / 2 * 3); if (std::fread(b.data(), 1, b.size(), f) != b.size()) break; if (t >= at * 27e6) { std::fwrite(h, 1, 16, o); std::fwrite(b.data(), 1, b.size(), o); } t += n + double(uint32_t(u16(12)) | uint32_t(u16(14)) << 16); }
  std::fclose(f); if (std::fclose(o) || !ok) throw std::runtime_error("cannot copy the sample"); std::printf("SAMPLE %.1f kHz, %.0f %% of the blocks readable\n", off / 1e3, 100 * best); return 0;
}
// Does anything here come and go every 7.163 ms, as the VTX's bursts and the goggles' beacons do? Without pilots or carriers. A good recording gives 0.7, Wi-Fi alone 0.02.
static double rhythm(const std::vector<ci16> &x) {
  constexpr int n = 1350, B = 48; std::vector<float> e; for (size_t i = 0; i + n <= x.size(); i += n) { double s = 0, r = 0, m = 0; for (int k = 0; k < n; k++) { const double a = x[i + k].re, b = x[i + k].im; s += a * a + b * b; r += a; m += b; } e.push_back(float(s / n - (r * r + m * m) / n / n)); }
  std::vector<float> v; for (float q : e) if (q > 0) v.push_back(q); if (v.size() < 4000) return 0; std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end()); const float top = 8 * v[v.size() / 2]; double best = 0;
  for (double P = 7.160; P < 7.1665; P += .0005) { double s[B] = {}, c[B] = {}; for (size_t i = 0; i < e.size(); i++) if (e[i] > 0) { const double t = double(i) * n / 27e3 / P; const int k = int((t - std::floor(t)) * B) % B; s[k] += std::min(e[i], top); c[k]++; }
    double m = 0, d = 0; for (int k = 0; k < B; k++) { s[k] /= std::max(c[k], 1.); m += s[k] / B; } for (double q : s) d += (q - m) * (q - m) / B; if (m > 0) best = std::max(best, std::sqrt(d) / m); }
  return best;
}
static void stages(const Stages &s, uint64_t bursts) { std::printf("stages          ms per burst per core:"); for (int i = 0; i < 6; i++) std::printf(" %s %.2f", Stages::name(i), s.t[i] / double(std::max<uint64_t>(bursts, 1)) * 1e3); std::puts(""); }
// What else keeps the processor busy: its idle share over a while, and the busiest programs are the app's to ask for.
static double idle_now(double s) { auto rd = [](double &i, double &a) { FILE *f = std::fopen("/proc/stat", "r"); if (!f) return false; unsigned long long v[8] = {}; const int n = std::fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7); std::fclose(f); i = double(v[3] + v[4]); a = 0; for (auto x : v) a += double(x); return n == 8; };
  double i0, a0, i1, a1; if (!rd(i0, a0)) return -1; std::this_thread::sleep_for(std::chrono::duration<double>(s)); if (!rd(i1, a1) || a1 <= a0) return -1; return (i1 - i0) / (a1 - a0); }
static void report(const Result &r, int threads) {
  std::printf("signal          %.2f s, %llu bursts, %llu recognised, carrier %+.1f kHz\n", r.air, (unsigned long long)r.bursts, (unsigned long long)r.hit, r.cfo / 1e3);
  std::printf("blocks          %llu of %llu decoded (%.1f %%), QPSK %d, 16QAM %d, 64QAM %d, mean EVM %.1f dB\n", (unsigned long long)r.ok, (unsigned long long)r.blocks, r.blocks ? 100. * double(r.ok) / double(r.blocks) : 0, r.mod[2], r.mod[4], r.mod[6], r.nevm ? r.evm / r.nevm : 0);
  std::printf("video           %llu different blocks, %llu missing between them, %.2f Mbit/s\n", (unsigned long long)r.unique, (unsigned long long)r.holes, double(r.bytes) * 8 / r.air / 1e6);
  if (r.slow) std::printf("slow way        %llu bursts\n", (unsigned long long)r.slow);
  std::printf("speed           %.2f s for %.2f s of signal on %d threads; %.2f ms per burst per core (budget %.1f ms with 4 cores): %.2f x real time\n", r.dec, r.air, threads, r.bursts ? r.cpu / double(r.bursts) * 1e3 : 0, 4 * 7.163, r.follow > 0 ? double(r.bursts) * 7.163055e-3 / r.follow : 0);
  stages(r.st, r.bursts);
}

struct TestSignal { int M = 2, repeats = 1, lay = 0; double snr = 20, cfo = 31e3, drop = 0, cut = 0; int bursts = 40; std::vector<uint8_t> video; bool echo = true; };
// A signal as the goggles' hook would deliver it: 27 MS/s, 6+6 bits, in frames, written as an .iqp file.
static size_t make(const Tables &T, const TestSignal &c, const std::string &path) {
  auto s = std::make_unique<Synth>(T); s->lay = c.lay; std::mt19937 g(7); std::normal_distribution<float> nd(0, 1); const size_t room = size_t(Synth::room(c.M, 16)); size_t at = 0; int seq = 0;
  const int64_t n22 = int64_t((c.bursts + .6) * PERIOD); std::vector<cf> x(n22); std::vector<cf> bl[4]; const int nb = c.video.empty() ? 1 << 30 : int((c.video.size() + room - 1) / room); int sent = 0, rep = 0;
  for (int b = 0; b < c.bursts; b++) {
    if (!rep) { for (auto &q : bl) { std::vector<uint8_t> u(16, 0x20), d(room); if (c.video.empty()) for (auto &v : d) v = uint8_t(g()); else { const size_t k = std::min(room, c.video.size() - std::min(at, c.video.size())); d.assign(c.video.begin() + long(std::min(at, c.video.size())), c.video.begin() + long(std::min(at, c.video.size()) + k)); at += k; } q = s->block(c.M, seq++, u, d); sent++; } }
    rep = (rep + 1) % c.repeats; const auto w = s->burst(bl, g); const int64_t p = int64_t(.3 * PERIOD + b * PERIOD); for (size_t i = 0; i < w.size() && p + int64_t(i) < n22; i++) x[p + i] = w[i];
  }
  (void)nb; if (c.echo) { auto y = x; for (size_t i = 9; i < x.size(); i++) x[i] = y[i] + y[i - 3] * cf(.25f, .2f) + y[i - 9] * cf(-.1f, .12f); }
  // 22.4 -> 27 MS/s
  constexpr int TP = 32; const int64_t n = n22 * 135 / 112 - TP; std::vector<cf> o(n); std::vector<std::array<float, TP>> h(135); for (int p = 0; p < 135; p++) for (int k = 0; k < TP; k++) { const double t = k - (TP / 2 - 1) - p / 135.; h[p][k] = float((std::abs(t) < 1e-9 ? 1 : std::sin(M_PI * t) / (M_PI * t)) * std::pow(std::cos(M_PI * std::clamp(t / TP, -.5, .5)), 2)); }
  const float sg = float(std::sqrt(.5 * 27 / 22.4 * std::pow(10, -c.snr / 10))); std::complex<double> ph = 1; const auto st = std::polar(1., 2 * M_PI * c.cfo / 27e6);
  for (int64_t j = 0; j < n; j++) { const int64_t u = j * 112, i = u / 135; const auto &f = h[u % 135]; cf a = 0; for (int k = 0; k < TP; k++) { const int64_t q = i - (TP / 2 - 1) + k; if (q >= 0 && q < n22) a += x[q] * f[k]; } o[j] = a * cf(ph) + cf(nd(g), nd(g)) * sg; ph *= st; if (!(j & 1023)) ph /= std::abs(ph); }
  FILE *f = std::fopen(path.c_str(), "wb"); if (!f) throw std::runtime_error("cannot write " + path);
  const int F = 21824; uint32_t lost = 0; uint16_t fs = 0; const float G = 260; std::vector<uint8_t> b(F / 2 * 3);
  for (int64_t p = 0; p + F <= n; p += F) { if (p > 40 * F && c.drop > 0 && double(g() % 100000) / 1e5 < c.drop) { lost += F; continue; }
    float pk = 0; for (int i = 0; i < F; i++) pk = std::max({pk, std::abs(o[p + i].real()), std::abs(o[p + i].imag())}); int sh = 1; while (32 * (1 << sh) < pk * G && sh < 10) sh++;
    auto q = [&](float v) { return uint32_t(std::clamp(int(std::floor(v * G / float(1 << sh))), -32, 31)) & 63; };
    for (int i = 0; i < F; i += 2) { const uint32_t w = q(o[p + i].real()) | q(o[p + i].imag()) << 6 | q(o[p + i + 1].real()) << 12 | q(o[p + i + 1].imag()) << 18; b[i / 2 * 3] = uint8_t(w); b[i / 2 * 3 + 1] = uint8_t(w >> 8); b[i / 2 * 3 + 2] = uint8_t(w >> 16); }
    const int nn = c.cut > 0 && double(g() % 100000) / 1e5 < c.cut ? F / 2 : F;   // a frame that ends at a receiver pause: fewer samples, the same size
    const uint16_t pp = uint16_t(pk * G); uint8_t hd[16] = {0x49, 0x51, 0x50, 0x31, uint8_t(fs), uint8_t(fs >> 8), 9, uint8_t(sh), uint8_t(nn), uint8_t(nn >> 8), uint8_t(pp), uint8_t(pp >> 8), uint8_t(lost), uint8_t(lost >> 8), uint8_t(lost >> 16), uint8_t(lost >> 24)}; fs++; lost = uint32_t(F - nn); std::fwrite(hd, 1, 16, f); std::fwrite(b.data(), 1, b.size(), f); }
  if (std::fclose(f)) throw std::runtime_error("cannot write " + path); return size_t(sent);
}

// The beacon that says "I am your goggles", for channel 5805: as the packet that carries it on Wi-Fi channels 157 and 161 (centre 5795 MHz), and by itself.
// The calls of the first step of a binding: "goggles with this ID, looking for any VTX that is in bind mode". The G3's own number, made up, of the kind that GX goggles have.
#ifndef KOOKA_ME
#define KOOKA_ME 0x1900a3c0
#endif
static constexpr uint32_t kMe = KOOKA_ME;      // the ID that these goggles give to a VTX when they bind it
static std::vector<BeaconMessage> bind_calls() { BeaconPlan p; p.channel_mhz = 5805; p.beacon_off_hz = 12.5e6; p.goggles = kMe; p.pair = p.binding = true; std::vector<BeaconMessage> o; for (int i = 0; i < 32; i++) o.push_back(beacon_message(p, BeaconKind::Search, i)); return o; }
// The whole binding of a VTX whose ID is known from the VTX test, in the steps of AVATAR-OPENRF's bindflow.h, by the clock instead of by its answers:
// 1 looking for any VTX in bind mode; 2 "you, 1234abcd, belong to me now": it takes our ID and restarts; 3 looking for it alone, until it has found us again (2 to 11 s); 4 connected: it sends video, and saves.
static const std::vector<double> kBindSteps = {12, 2, 50, 17.5};   // the third ends as soon as the recording runs, after 11 s at the least
static std::vector<BeaconMessage> binding(uint32_t vtx) { std::vector<BeaconMessage> o; for (int step = 0; step < 4; step++) { BeaconPlan p; p.channel_mhz = 5805; p.beacon_off_hz = 12.5e6; p.goggles = kMe; p.binding = true; p.pair = step < 2; if (step) { p.vtx = vtx; p.search_known = true; } p.mcs = step == 1 ? 4 : 2;      // step 2 exactly as engine.cpp sends it, from its first call on; in step 4 QPSK, which the goggles can decode in time
    for (int i = 0; i < 32; i++) o.push_back(step == 1 || step == 3 ? beacon_message(p, BeaconKind::Connected, i, step == 1 ? 0 : 100) : beacon_message(p, BeaconKind::Search, i)); } return o; }
// For watching: the steps of a binding if it is asked for, then the search for a VTX that knows us, and the connected calls.
// The search carries the byte that it has in a binding (binding = true: 3, not 6). It says in which way the VTX has to answer: with 6 it is the two-antenna one, seen in all samples of it, and the connection that followed often broke before there was video; with 3 it is the way that it sends video in.
static std::vector<BeaconMessage> watching(uint32_t vtx, bool bind, bool both = false) { std::vector<BeaconMessage> o; if (bind) o = binding(vtx); BeaconPlan p; p.channel_mhz = 5805; p.beacon_off_hz = 12.5e6; p.goggles = kMe; p.vtx = vtx; p.search_known = true; p.mcs = 2; p.binding = true; for (int i = 0; i < 32; i++) o.push_back(beacon_message(p, BeaconKind::Search, i)); if (!bind || both) for (int i = 0; i < 32; i++) o.push_back(beacon_message(p, BeaconKind::Connected, i, 100)); return o; }
// The same six sets, but the connected calls carry a setting for the VTX.
static std::vector<BeaconMessage> setting(uint32_t vtx, const std::string &name) { auto o = watching(vtx, true, true); BeaconPlan p; p.channel_mhz = 5805; p.beacon_off_hz = 12.5e6; p.goggles = kMe; p.vtx = vtx; p.search_known = true; p.mcs = 2; const auto c = command::calls(p, name); if (c.size() != 32 || o.size() < 32) return {}; std::copy(c.begin(), c.end(), o.end() - 32); return o; }
static uint32_t vtx_id(const std::string &s) { const uint32_t v = uint32_t(std::strtoul(s.c_str(), nullptr, 16)); if (s.size() != 8 || !v || v == 0xffffffffu) throw std::runtime_error("the VTX's ID has 8 digits"); return v; }
static BeaconMessage goggles_beacon(int number) { BeaconPlan p; p.channel_mhz = 5805; p.beacon_off_hz = 12.5e6; p.mcs = 2; return beacon_message(p, BeaconKind::Connected, number, number - 150); }

// The calls for the radio's own transmitter: 15.36 MS/s, 1 ms each, 2 MHz above where the radio is tuned (5805.5 MHz), which is the 5807.5 MHz that a call belongs to. The strength is fixed: the radio's power is worked out for it, and the radio checks it.
static int sparrow_calls(const std::vector<BeaconMessage> &ms, const std::string &file) {
  constexpr int OUT = 15360, HALF = 24; constexpr double FI = 5.6e6, FO = 15.36e6, UP = 2.0e6, RMS = 500; if (ms.empty() || ms.size() % 32) return 1; FILE *f = std::fopen(file.c_str(), "wb"); if (!f) return 1; const uint32_t h[4] = {0x4c4c4143, uint32_t(ms.size() / 32), 32, OUT}; std::fwrite(h, 4, 4, f);
  auto bes = [](double x) { double s = 1, q = 1; for (int k = 1; k < 30; k++) { q *= (x / 2 / k) * (x / 2 / k); s += q; } return s; }; const double b0 = bes(8); double peak = 0;
  std::vector<std::vector<float>> tap(96, std::vector<float>(2 * HALF)); for (int p = 0; p < 96; p++) for (int k = 0; k < 2 * HALF; k++) { const double x = (k - HALF + 1) - p / 96., w = std::abs(x) < HALF ? bes(8 * std::sqrt(1 - x * x / HALF / HALF)) / b0 : 0; tap[size_t(p)][size_t(k)] = float((x ? std::sin(M_PI * x) / (M_PI * x) : 1) * w); }
  for (auto &m : ms) { const auto w = beacon_wave(m); const int n = int(w.size()); if (n > 5500) { std::fclose(f); return 1; } double e = 0; for (auto &x : w) e += std::norm(x); const double g = RMS / std::sqrt(e / n); std::vector<ci16> o(OUT);
    for (int i = 0; i < OUT; i++) { const int64_t q = int64_t(i - 96) * 35; const int64_t a = q >= 0 ? q / 96 : -((-q + 95) / 96); const int p = int(q - a * 96); std::complex<double> s = 0; for (int k = 0; k < 2 * HALF; k++) { const int64_t j = a + k - HALF + 1; if (j >= 0 && j < n) s += std::complex<double>(w[size_t(j)]) * double(tap[size_t(p)][size_t(k)]); }
      s *= g * std::polar(1., 2 * M_PI * std::fmod(UP / FO * i, 1.)); peak = std::max({peak, std::abs(s.real()), std::abs(s.imag())}); auto c = [](double x) { return int16_t(std::clamp(std::lround(x), -2030L, 2030L)); }; o[size_t(i)] = {c(s.real()), c(s.imag())}; }
    std::fwrite(o.data(), 4, OUT, f); }
  std::printf("%zu calls, %d samples of %d used, largest value %.0f of 2047\n", ms.size(), int(beacon_wave(ms[0]).size() * 96 / 35), OUT, peak); return std::fclose(f); }

int main(int c, char **v) {
  int threads = std::max(1u, std::thread::hardware_concurrency()), eq = 0, exact = 0, M = 2, n = 40, rep = 1, lay = 0; double cfo = 31e3, from = 0, len = 0, off = 0, fps = 100; int port = 5599; double snr = 20, drop = 0, cut = 0; std::string tab, out, vid; if (threads > 4) threads = 4;
  { std::string s = v[0]; const auto k = s.find_last_of("/\\"); tab = (k == std::string::npos ? std::string(".") : s.substr(0, k)) + "/kooka"; }
  std::string cmd, arg, arg2;
  for (int i = 1; i < c; i++) { const std::string a = v[i]; if (a.size() == 2 && a[0] == '-') { if (i + 1 >= c) { std::fprintf(stderr, "kooka-core: %s needs a value\n", a.c_str()); return 2; } const char *w = v[++i];
      switch (a[1]) { case 'o': out = w; break; case 'j': threads = std::clamp(std::atoi(w), 1, 16); break; case 'e': eq = std::clamp(std::atoi(w), 0, 4); break; case 'x': exact = std::atoi(w); break; case 'm': M = std::atoi(w); break; case 's': snr = std::atof(w); break; case 'n': n = std::clamp(std::atoi(w), 4, 2000); break; case 'd': drop = std::atof(w); break; case 'c': cut = std::atof(w); break; case 'r': rep = std::max(1, std::atoi(w)); break; case 'V': vid = w; break; case 'a': lay = std::atoi(w) == 2; break; case 'f': cfo = std::atof(w) * 1e3; break; case 'R': raw_video = std::atoi(w); break; case 'p': port = std::atoi(w); break; case 'F': fps = std::clamp(std::atof(w), 1., 240.); break; case 'S': from = std::max(0., std::atof(w)); break; case 'L': len = std::clamp(std::atof(w), 0., 5.); break; case 'O': off = std::atof(w) * 1e3; break; default: std::fprintf(stderr, "kooka-core: unknown option %s\n", a.c_str()); return 2; } }
    else if (cmd.empty()) cmd = a; else if (arg.empty()) arg = a; else if ((cmd == "keep" || cmd == "sample" || cmd == "sparrow-calls" || cmd == "sparrow-bind" || cmd == "sparrow-raw" || cmd == "wifi-send" || cmd == "wifi-bind" || cmd == "wifi-live" || cmd == "wifi-live-bind" || cmd == "wifi-live-both" || cmd == "wifi-calls" || cmd == "wifi-watch" || cmd == "wifi-bound") && arg2.empty()) arg2 = a; else if (cmd == "keep") n = std::atoi(a.c_str()); else { std::fprintf(stderr, "kooka-core: too many arguments\n"); return 2; } }
  try {
    if (cmd == "decode" && !arg.empty()) { const Tables T; auto x = load(arg, false); if (const double off = tuning(T, x, threads); off != 0) { std::printf("tuning          the receiver was %.0f kHz beside the channel; corrected\n", -off / 1e3); rotate(x, 0, x.size(), off); } auto r = decode(T, x, threads, eq, false, exact || eq); if (r.hit && !r.ok && !exact && !eq) { std::puts("nothing read the quick way; trying the exact way"); auto e = decode(T, x, 1, 2, true, true); if (e.ok || !r.hit) r = std::move(e); } report(r, threads); if (!out.empty() && !r.video.empty()) { FILE *f = std::fopen(out.c_str(), "wb"); if (!f) throw std::runtime_error("cannot write " + out); std::fwrite(r.video.data(), 1, r.video.size(), f); std::fclose(f); std::printf("wrote           %s\n", out.c_str()); }
      if (r.pics) std::printf("pictures        %llu, %llu of them lost; %.1f %% of the rows received\n", (unsigned long long)r.pics, (unsigned long long)r.lost, 100. * double(r.got_rows) / double(std::max<uint64_t>(r.rows, 1)));
      if (!r.ok) { const double y = rhythm(x); std::printf("rhythm          %s: %.2f (WS nearby gives over 0.10)\n", y > .1 ? "yes" : "no", y); }
      std::puts(r.ok ? "RESULT: WS video decoded" : r.hit ? "RESULT: WS signal seen, but no block could be read" : "RESULT: no WS signal in this file"); return r.ok ? 0 : 1; }
    if (cmd == "make" && !arg.empty() && (M == 2 || M == 4 || M == 6)) { const Tables T; TestSignal s; s.M = M; s.snr = snr; s.bursts = n; s.drop = drop; s.cut = cut; s.repeats = rep; s.lay = lay; s.cfo = cfo; if (!vid.empty()) { FILE *f = std::fopen(vid.c_str(), "rb"); if (!f) throw std::runtime_error("cannot open " + vid); uint8_t b[65536]; size_t k; while ((k = std::fread(b, 1, sizeof b, f)) > 0) s.video.insert(s.video.end(), b, b + k); std::fclose(f); } std::printf("%zu blocks written\n", make(T, s, arg)); return 0; }
#ifdef __linux__
    if (cmd == "wifi-send" && !arg.empty()) { const char *d = std::getenv("KOOKA_DIR"), *l = std::getenv("KOOKA_MEM"); return wifi_send(arg.c_str(), (std::string(l ? l : "/dev") + "/kooka-capture.log").c_str(), (std::string(d ? d : "/data/local/tmp") + "/kooka-stop").c_str(), arg2 == "40"); }
    if (cmd == "wifi-signal" && !arg.empty()) { const char *d = std::getenv("KOOKA_DIR"), *l = std::getenv("KOOKA_MEM"); return wifi_signal(BeaconMaker(12.5e6).packet(goggles_beacon(300)), arg.c_str(), (std::string(l ? l : "/dev") + "/kooka-capture.log").c_str(), (std::string(d ? d : "/data/local/tmp") + "/kooka-stop").c_str()); }
    if (cmd == "wifi-timing" && !arg.empty()) { const char *d = std::getenv("KOOKA_DIR"), *l = std::getenv("KOOKA_MEM"); return wifi_timing(BeaconMaker(12.5e6).packet(goggles_beacon(300)), arg.c_str(), (std::string(l ? l : "/dev") + "/kooka-capture.log").c_str(), (std::string(d ? d : "/data/local/tmp") + "/kooka-stop").c_str()); }
    if (cmd == "wifi-call") { const char *d = std::getenv("KOOKA_DIR"), *l = std::getenv("KOOKA_MEM"); return wifi_call(bind_calls(), {30}, 12.5e6, nullptr, 0, (std::string(l ? l : "/dev") + "/kooka-capture.log").c_str(), (std::string(d ? d : "/data/local/tmp") + "/kooka-stop").c_str()); }
    if (cmd == "wifi-bind" && !arg.empty() && !arg2.empty()) { const char *d = std::getenv("KOOKA_DIR"), *l = std::getenv("KOOKA_MEM"); auto st = kBindSteps; double least = 11; if (const char *q = std::getenv("KOOKA_STEPS")) { const double f = std::atof(q); st[0] *= f; st[1] *= f; st[3] *= f; least *= f; } return wifi_call(binding(vtx_id(arg2)), st, 12.5e6, arg.c_str(), least, (std::string(l ? l : "/dev") + "/kooka-capture.log").c_str(), (std::string(d ? d : "/data/local/tmp") + "/kooka-stop").c_str()); }
    if ((cmd == "wifi-live" || cmd == "wifi-live-bind" || cmd == "wifi-live-both") && !arg.empty() && !arg2.empty()) {   // LINKFILE VTX, KOOKA_LIVE seconds (300 at most), or without an end until no VTX was there for KOOKA_IDLE seconds
      const char *d = std::getenv("KOOKA_DIR"), *q = std::getenv("KOOKA_LIVE"); const bool both = cmd == "wifi-live-both", none = both && arg2 == "-"; const uint32_t id = none ? 0x19000001u : vtx_id(arg2);      /* "-": no VTX belongs to these goggles yet */ const char *idle = std::getenv("KOOKA_IDLE"); LiveCall l{idle ? 1e9 : std::clamp(q ? std::atof(q) : 300., 5., 300.), cmd != "wifi-live", arg.c_str(), both, std::getenv("KOOKA_STATE"), none ? 0u : id, [](uint32_t v) { return watching(v, true, true); }, std::getenv("KOOKA_VTX")}; if (idle) l.idle = std::clamp(std::atof(idle), 5., 3600.); l.ask = std::getenv("KOOKA_ASK"); l.set = setting; const auto m = watching(id, l.bind, both); return wifi_call(m, std::vector<double>(m.size() / 32, 1), 12.5e6, nullptr, 0, "/nonexistent", (std::string(d ? d : "/data/local/tmp") + "/kooka-stop").c_str(), &l); }
    if (cmd == "wifi-read" && !arg.empty()) { const char *d = std::getenv("KOOKA_DIR"); return wifi_read(arg.c_str(), (std::string(d ? d : "/data/local/tmp") + "/kooka-stop").c_str()); }
#endif
    if (cmd == "sparrow-calls" && !arg.empty() && !arg2.empty()) return sparrow_calls(arg2 == "any" ? [] { auto o = binding(0x19000001u); o.resize(32); return o; }() : watching(vtx_id(arg2), false), arg);      // FILE VTX: the calls for sparrow-rx: search, connected. "any": the one set that a VTX in bind mode answers, whoever it is
    if (cmd == "sparrow-bind" && !arg.empty() && !arg2.empty()) { auto o = binding(vtx_id(arg2)), w = watching(vtx_id(arg2), false); o.erase(o.begin(), o.begin() + 32); o.insert(o.end(), w.begin(), w.end()); return sparrow_calls(o, arg); }      // FILE VTX: it is ours now, the wait for its restart, connected after a binding; then search and connected as above
    if (cmd == "sparrow-raw" && !arg.empty() && !arg2.empty()) {      // IN.iqp OUT -c kHz -l seconds: a recording as this radio program would deliver it, for tests
      auto x = load(arg, true, 0, 2); if (cfo != 31e3) rotate(x, 0, x.size(), -cfo); static const Resamp rs; const int64_t total = int64_t(x.size()) * 112 / 135 - 4096; FILE *f = std::fopen(arg2.c_str(), "wb"); if (!f) return 1; std::vector<cf> b(4096); std::vector<ci16> o(4096);
      double top = 1; for (size_t i = 0; i < x.size(); i += 7) top = std::max(top, double(std::abs(int(x[i].re)))); const double g = std::min(1., 1500 / top); for (int64_t a = 256; a + 4096 < total; a += 4096) { rs.run(x, a, 4096, b.data()); for (int i = 0; i < 4096; i++) o[size_t(i)] = {int16_t(std::lround(b[size_t(i)].real() * g)), int16_t(std::lround(b[size_t(i)].imag() * g))}; std::fwrite(o.data(), 4, 4096, f); } std::printf("%.2f s, scale %.3f\n", double(total) / 22.4e6, g); return std::fclose(f); }
    if (cmd == "wifi-watch" && !arg.empty() && !arg2.empty()) { const recipe::Kitchen k(12.5e6); FILE *f = std::fopen(arg.c_str(), "wb"); if (!f) return 1; for (auto &b : n == 43 ? setting(vtx_id(arg2), "txp:19") : n == 44 ? setting(vtx_id(arg2), "bypass:1") : watching(vtx_id(arg2), n >= 41, n == 42)) { const auto w = k.original(b); std::fwrite(w.data(), 4, w.size(), f); } return std::fclose(f); }   // for the tests; -n 41: with the binding, 42: both, 43, 44: with a setting for the VTX
    if (cmd == "wifi-calls" && !arg.empty()) { const recipe::Kitchen k(12.5e6); FILE *f = std::fopen(arg.c_str(), "wb"); if (!f) return 1; for (auto &b : arg2.empty() ? bind_calls() : binding(vtx_id(arg2))) { const auto w = k.original(b); std::fwrite(w.data(), 4, w.size(), f); } return std::fclose(f); }   // for the tests
    if (cmd == "wifi-answer" && !arg.empty()) { std::vector<std::vector<std::complex<float>>> w; for (auto &b : bind_calls()) w.push_back(beacon_wave(b)); const auto x = load(arg, false); return answer::listen(x, threads, w, 501); }
    if (cmd == "wifi-bound" && !arg.empty() && !arg2.empty()) { const uint32_t id = vtx_id(arg2); std::vector<std::vector<std::complex<float>>> w; for (auto &b : binding(id)) w.push_back(beacon_wave(b)); auto B = answer::bound(arg, threads, w, 501, kMe, id); std::fflush(stdout);
      Result r; if (B.longest.size() > 270000) { const Tables T; rotate(B.longest, 0, B.longest.size(), 501e3); if (const double off = tuning(T, B.longest, threads); off != 0) rotate(B.longest, 0, B.longest.size(), off); if ((B.step[3].sync || B.step[3].loud) && B.at + double(B.longest.size()) / 27e3 > B.step[3].from) {
          // Without any picture the decoder takes a minute for a second of signal. So first three short pieces: is there anything it can read?
          bool any = false; const size_t cut = std::min<size_t>(B.longest.size() / 3, 27000 * 250); for (int q = 0; q < 3 && !any; q++) { const size_t a = size_t(q) * (B.longest.size() - cut) / 2; const std::vector<ci16> x(B.longest.begin() + long(a), B.longest.begin() + long(a + cut)); any = decode(T, x, threads, eq, true).ok > 0; }
          if (any) r = decode(T, B.longest, threads, eq, true); } report(r, threads); if (!out.empty() && !r.video.empty()) { FILE *f = std::fopen(out.c_str(), "wb"); if (!f) throw std::runtime_error("cannot write " + out); std::fwrite(r.video.data(), 1, r.video.size(), f); std::fclose(f); std::printf("wrote           %s\n", out.c_str()); }
        std::printf("pictures        %llu, %llu of them lost; %.1f %% of the rows received\n", (unsigned long long)r.pics, (unsigned long long)r.lost, 100. * double(r.got_rows) / double(std::max<uint64_t>(r.rows, 1))); }
      auto &s = B.step; std::printf("RESULT: bound calls %d right %d order %d of %d steps %d %d %d %d found %d silent %d mine %d %d linked %d of %d blocks %llu of %llu pictures %llu lost %llu\n", B.calls, B.right, B.order, B.pairs, s[0].calls, s[1].calls, s[2].calls, s[3].calls, s[0].any + s[1].any + s[2].any + s[3].any, s[2].places - s[2].sync, s[2].mine, s[3].mine, s[3].sync, s[3].places, (unsigned long long)r.ok, (unsigned long long)r.blocks, (unsigned long long)r.pics, (unsigned long long)r.lost); return 0; }
    if (cmd == "wifi-packet" && !arg.empty()) { const auto k = BeaconMaker(12.5e6).packet(goggles_beacon(300)); FILE *f = std::fopen(arg.c_str(), "wb"); if (!f || k.empty()) return 1; std::fwrite(k.data(), 1, k.size(), f); return std::fclose(f); }
    if (cmd == "wifi-hear" && !arg.empty()) { const auto x = load(arg, false); return wlan::beacons(x, wlan::packets(x, threads), beacon_wave(goggles_beacon(300)), 2.5e6); }
    if (cmd == "wifi-beat" && !arg.empty()) { const auto x = load(arg, false); return wlan::beat(x, wlan::packets(x, threads), beacon_wave(goggles_beacon(300)), 2.5e6); }
    if (cmd == "wifi-long" && !arg.empty()) return wlan::lengths(wlan::packets(load(arg, false), threads), n == 40);
    if (cmd == "wifi" && !arg.empty()) return wlan::report(wlan::packets(load(arg, false), threads), n);
    if (cmd == "keep" && !arg.empty() && !arg2.empty()) {
#ifdef _WIN32
      return 2;
#else
      return keep(arg.c_str(), arg2.c_str(), size_t(std::clamp(n, 1, 64)));
#endif
    }
    if (cmd == "show" && !arg.empty()) {
#ifdef _WIN32
      return 2;
#else
      return show(arg, port, fps, std::clamp(n, 1, 100));
#endif
    }
    if (cmd == "live" && !arg.empty()) {   // PIPE [-p port, 0: no display] [-o keep the video] [-j threads], KOOKA_LINK the file that says when a VTX was heard
#ifdef _WIN32
      return 2;
#else
      const Tables T; return live::run(T, arg.c_str(), port, std::getenv("KOOKA_LINK"), threads, out.empty() ? nullptr : out.c_str(), std::getenv("KOOKA_NOTES"), std::getenv("KOOKA_STATE"));
#endif
    }
    if (cmd == "note" && !arg.empty()) {   // WORD [-p port]: one message in the goggles for 8 seconds, or until BACK (KOOKA_NOTES)
#ifdef _WIN32
      return 2;
#else
      const Notes N(std::getenv("KOOKA_NOTES")); const auto *a = N.get(arg); if (!a) { std::puts("failed: there is no such message"); return 1; } Screen s; if (!s.open(port, 15)) { std::puts("failed: the goggles' PC Display did not answer"); return 1; }
      for (const uint64_t t0 = Screen::now(); double(Screen::now() - t0) < 8e6 && s.picture(*a, true);) usleep(500000); return 0;
#endif
    }
    if (cmd == "sample" && !arg.empty() && !arg2.empty()) { const Tables T; return sample(T, arg, arg2, threads); }
    if (cmd == "speed" && !arg.empty()) {   // the same short recording again and again: little memory. A first pass, not counted, finds the modulation.
      const Tables T; auto x = load(arg, true, from, len); if (off != 0) rotate(x, 0, x.size(), off); int first = 2; { const auto r = decode(T, x, threads, eq, true, exact || eq); for (int m : {2, 4, 6}) if (r.mod[m]) first = m; } int best = 0; double fol = 0; uint64_t nb = 0, ok = 0, all = 0, sl = 0; Stages S;
      for (int i = 0; i < rep; i++) { const auto r = decode(T, x, threads, eq, true, exact || eq, first); fol += r.follow; nb += r.bursts; ok += r.ok; all += r.blocks; sl += r.slow; for (int k = 0; k < 6; k++) S.t[k] += r.st.t[k]; for (int m : {2, 4, 6}) if (r.mod[m]) best = m; }
      if (!ok) { std::puts("the test signal could not be decoded"); return 1; }
      std::printf("%s: %llu of %llu blocks decoded, %.1f ms per burst with %d threads: %.2f x real time\n", best == 2 ? "QPSK" : best == 4 ? "16QAM" : "64QAM", (unsigned long long)ok, (unsigned long long)all, fol / double(nb) * 1e3, threads, double(nb) * 7.163055e-3 / fol); if (sl) std::printf("slow way        %llu bursts\n", (unsigned long long)sl); stages(S, nb); return 0; }
    if (cmd == "idle") { const double f = idle_now(1.5); if (f < 0) return 1; std::printf("idle %.0f %%\n", 100 * f); return 0; }
    if (cmd == "bench") { const Tables T; const std::string p = arg.empty() ? tab + "-bench.iqp" : arg; for (int m : {2, 4, 6}) { TestSignal s; s.M = m; s.snr = m == 2 ? 15 : m == 4 ? 22 : 30; s.bursts = n; make(T, s, p); const auto x = load(p, true); std::printf("--- %s\n", m == 2 ? "QPSK (normal mode)" : m == 4 ? "16QAM" : "64QAM"); report(decode(T, x, threads, eq, true, exact || eq), threads); std::fflush(stdout); } std::remove(p.c_str()); return 0; }
  } catch (const std::exception &e) { std::fprintf(stderr, "kooka-core: %s\n", e.what()); return 1; }
  std::fprintf(stderr, "kooka-core decode DUMP [-o video.hevc] [-j threads] [-e equaliser rounds, 0]\nkooka-core bench [SCRATCH FILE] [-n bursts]          how fast is this processor?\nkooka-core speed FILE.iqp [-r passes] [-j threads] [-S from second] [-L seconds] [-O kHz to take off]\nkooka-core keep PIPE FILE MB\nkooka-core show FILE.hevc [-p port] [-F pictures a second] [-n times]\nkooka-core sample FILE.iqp SHORT.iqp\nkooka-core make FILE.iqp [-m 2|4|6 bits] [-s SNR dB] [-n bursts] [-d share of frames lost] [-c share cut short] [-r repeats] [-a 1|2 antennas] [-f kHz beside the channel] [-V video.hevc]\n-t tables.bin: default next to the program\n"); return 2;
}
