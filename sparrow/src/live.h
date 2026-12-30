// SPDX-License-Identifier: GPL-2.0-only
// The picture while it comes in: frames from the radio (kooka-rx) through a pipe, the bursts found by their rhythm, decoded on all cores, put in order, and given to the goggles' PC Display.
// Nothing goes onto the storage. What cannot be done in time is left out: the VTX sends a whole picture five times a second to goggles that it has just met, so a fault is short.
#pragma once
#ifndef _WIN32
#include <condition_variable>
#include <deque>
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include "sample.h"
#include "iqp.h"
#include "notes.h"
#include "osd.h"
#include "command.h"
#include "menu.h"
#include "armed.h"
#include "record.h"
#include "stall.h"
#include "show.h"
#include "synth.h"
#include "usage.h"
#include "answer.h"
#include "../third_party/fc_osd.h"
#include "../third_party/telemetry.h"
namespace live {
using namespace avrx;
using cf = std::complex<float>;
static constexpr double PER = 7163.055e-6 * 22.4e6;    // from burst to burst, in samples at 22.4 MS/s
static constexpr double SIGNAL_AT = -30;               // puts the strength near where dBm would be. Not measured against anything: only differences count
static constexpr int N = 2048, CP = 256, L = 2304, ROWS = 50;

// A ring that is there twice, one behind the other: every stretch of it can be read in one piece.
// The decoder takes them as they are (fast.h, Native).
// After it comes a page with the place up to which sparrow-rx has written: it writes into it directly (radio/host/sparrow_rx.c).
class Ring {
  uint8_t *p = nullptr; uint64_t *theirs = nullptr;
public:
  int file = -1;
  static constexpr size_t SIZE = 1u << 22;                                                  // samples: 187 ms, 16 MB
  Ring() { const size_t B = SIZE * 4; int fd = int(syscall(SYS_memfd_create, "kooka", 0u)); if (fd < 0) { fd = ::open("/dev/kooka-ring", O_RDWR | O_CREAT | O_TRUNC, 0600); ::unlink("/dev/kooka-ring"); } if (fd < 0 || ftruncate(fd, off_t(B + 4096))) throw std::runtime_error("no memory for the samples");
    void *m = mmap(nullptr, 2 * B, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (m == MAP_FAILED || mmap(m, B, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED | MAP_POPULATE, fd, 0) == MAP_FAILED || mmap(static_cast<char *>(m) + B, B, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED | MAP_POPULATE, fd, 0) == MAP_FAILED) throw std::runtime_error("no memory for the samples"); p = static_cast<uint8_t *>(m); file = fd; void *q = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, off_t(B)); if (q == MAP_FAILED) throw std::runtime_error("no memory for the samples"); theirs = static_cast<uint64_t *>(q); }
  int64_t written() const { return int64_t(__atomic_load_n(theirs, __ATOMIC_ACQUIRE)); }
  ci16 *at(int64_t i) const { return reinterpret_cast<ci16 *>(p) + (size_t(i) & (SIZE - 1)); }
};
// Where is a burst in x, m samples at 22.4 MS/s from a stretch of a little more than a period? Every symbol begins with its own end: that likeness, added up over the 50 symbols. Returns the place of symbol 0, and how alike.
inline int find(const std::vector<cf> &x, int period, float &like) {
  const int m = int(x.size()), k = m - N - CP; if (k < period + (ROWS - 1) * L) { like = 0; return -1; }
  // One place in eight is looked at: the prefix is 256 long, and locate() finds the exact one. The rolling sums go on at every sample.
  constexpr int EVERY = 8; static_assert(L % EVERY == 0);
  static thread_local std::vector<cf> c; static thread_local std::vector<float> e, v; c.resize(size_t(k + EVERY - 1) / EVERY); e.resize(c.size());
  // In whole numbers: rounded sums keep a remainder of our own loud call, and what is quiet after it is then anything, even more alike than 1.
  int64_t sr = 0, si = 0, q = 0; auto add = [&](int i, int g) { const int ar = int(x[size_t(i)].real()), ai = int(x[size_t(i)].imag()), br = int(x[size_t(i + N)].real()), bi = int(x[size_t(i + N)].imag()); sr += g * (int64_t(ar) * br + int64_t(ai) * bi); si += g * (int64_t(ai) * br - int64_t(ar) * bi); q += g * (int64_t(ar) * ar + int64_t(ai) * ai + int64_t(br) * br + int64_t(bi) * bi); };
  for (int i = 0; i < CP; i++) add(i, 1);
  for (int i = 0; i < k; i++) { if (i % EVERY == 0) { c[size_t(i) / EVERY] = cf(float(sr), float(si)); e[size_t(i) / EVERY] = .5f * float(q); } add(i + CP, 1); add(i, -1); }
  // The symbols one after the other, so that the memory is read in order: this is most of the work
  const size_t places = size_t(period + EVERY - 1) / EVERY; static thread_local std::vector<cf> A; static thread_local std::vector<float> B; A.assign(places, cf(0)); B.assign(places, 0.f); v.resize(places);
  for (int j = 0; j < ROWS; j++) { const cf *p = &c[size_t(j * L / EVERY)]; const float *r = &e[size_t(j * L / EVERY)]; for (size_t i = 0; i < places; i++) { A[i] += p[i]; B[i] += r[i]; } }
  float best = 0; for (size_t i = 0; i < places; i++) { v[i] = std::abs(A[i]) / std::max(B[i], 1.f); best = std::max(best, v[i]); }
  // Of a clear signal, places some symbols beside the right one are as alike: what is quiet there takes nothing away. The right one has the most of it.
  float most = 0; int at = -1; for (size_t i = 0; i < places; i++) if (v[i] > 0 && v[i] >= .97f * best) { const float w = std::abs(A[i]); if (w > most) { most = w; at = int(i) * EVERY; } }
  like = best;
  return at;
}
struct Counts { std::atomic<uint64_t> bursts{0}, hit{0}, ok{0}, all{0}, late{0}, holed{0}, units{0}, keys{0}, dropped{0}, lost{0}, holes{0}; std::atomic<int> mod{0}, level{0}, gain{99};      // gain: the receiver's, in dB; 99 not known
  std::atomic<int64_t> sig{0}, snr{0}; std::atomic<uint64_t> sigs{0}, snrs{0};      // sums, hundredths of a dB: how strong the VTX is at the antenna, and how far its blocks stand out from the noise
  std::atomic<uint64_t> lag_us{0}, lags{0}, work_us{0}; };

class Receiver {
  using Clock = std::chrono::steady_clock; static uint64_t us() { return Screen::now(); }
  const Tables &T; Decoder D; const FastTables F; Ring ring; std::atomic<int64_t> wr{0}; int64_t filled = 0;
  // A burst is looked for in its first symbols, while the rest is still coming in; then its four blocks are four jobs, each as soon as its samples are there.
  struct Burst { uint64_t id = 0; int64_t base = 0; int at = 0; double want = 0; FastDecoder::Place P; std::mutex m; int left = 4, good = 0; bool fine = true, sync = false, late = false, holed = false; float evm = 0; };
  struct Job { enum { SEARCH, LOCATE, BLOCK } what; std::shared_ptr<Burst> b; int g; int64_t base, need; uint64_t came; }; std::deque<Job> jobs; std::vector<Job> coming; std::atomic<float> sure{0}; std::mutex jm; std::condition_variable jc; bool ending = false; std::vector<std::thread> pool;
  // Following: only under fm
  std::mutex gm; std::deque<std::pair<int64_t, int64_t>> gaps;      // lost samples, the last ones
    std::atomic<int> fails{99}; std::atomic<size_t> behind{0};
  std::mutex fm; bool locked = false; double next = 0, carrier = 0; int miss = 0; bool ever = false; int tries = 0; static constexpr int PLACES[] = {-498000, 0, -498000, 501000, -498000, 1001000, -498000, -1001000};      // where the signal may lie beside the radio's own place: not known before it has been seen with this radio program
  std::atomic<bool> searching{false}; std::atomic<int> hint{2}; uint64_t given = 0; int64_t look_from = 0; uint64_t looked = 0; std::vector<double> known;
  // In order: the VTX sends the blocks one after the other. So each waits only for those that were in the air before it, and a lost one holds nothing up
  struct Slot { bool ok = false; Record rec; uint64_t came = 0; }; std::mutex om; std::map<uint64_t, Slot> slots; uint64_t turn = 0; int last = -1, olds = 0; uint64_t came = 0; avrx::CleanStream clean; public: Sample sample; private:
  std::function<void(const Bytes &, bool, uint64_t)> show; int threads;
public:
  Counts n; std::function<void(const Bytes &)> note;      // what a block brings besides the video
  std::atomic<uint64_t> heard{0}, video{0};      // when a VTX was last there, and when its video could last be read, ms of the monotonic clock
  std::atomic<uint32_t> vtx{0}; std::atomic<uint64_t> named{0};      // a VTX in bind mode has said its ID (twice the same), and when
  Receiver(const Tables &t, int th, std::function<void(const Bytes &, bool, uint64_t)> s) : T(t), D(t), F(t, D), clean([this](const Bytes &a, bool key) { n.units++; n.keys += key; show(a, key, came); }), show(std::move(s)), threads(th) { for (int i = 0; i < threads; i++) pool.emplace_back([this] { work(); }); }
  ~Receiver() { { std::lock_guard<std::mutex> l(jm); ending = true; } jc.notify_all(); for (auto &t : pool) t.join(); }
  Receiver(const Receiver &) = delete;
  void restart() { clean.restart(); }
  Stages stages() { std::lock_guard<std::mutex> l(sm); return st; }
  bool is_locked() { std::lock_guard<std::mutex> l(fm); return locked; }

  // One frame, whole: header and samples
  int ring_file() const { return ring.file; }
  void tell_search() { std::lock_guard<std::mutex> l(tm_); if (look_n) std::printf("search: %d looks, %.0f ms each, %.0f at most (%.0f of it to find a place), likeness %.2f, pilots %.2f at best\n", look_n, double(look_us) / look_n / 1e3, double(look_most) / 1e3, double(look_find) / 1e3, look_like, look_best); look_n = 0; look_us = look_most = look_find = 0; look_like = look_best = 0; }
  // b null: kooka-rx has put the samples, and silence for the lost ones, into the ring already.
  bool frame(const uint8_t *h, const uint8_t *b) {
    auto u16 = [&](int i) { return h[i] | h[i + 1] << 8; }; const int fmt = h[6] & 15, sh = h[7], len = u16(8); const uint32_t lost = uint32_t(u16(12)) | uint32_t(u16(14)) << 16; n.level = u16(10); if ((h[6] & 0x80) && (u16(4) & 0x4000)) n.gain = (u16(4) & 0xff) - 64; if (fmt != 10 || sh) return false;
    int64_t w = wr.load(std::memory_order_relaxed);      // always even
    if (lost) { n.lost += lost; const int64_t k = int64_t(lost) + (lost & 1); { std::lock_guard<std::mutex> l(gm); gaps.emplace_back(w, w + k); while (gaps.size() > 64) gaps.pop_front(); } if (k > int64_t(Ring::SIZE / 2)) { std::lock_guard<std::mutex> l(fm); locked = false; look_from = w; } else { if (b) std::memset(static_cast<void *>(ring.at(w)), 0, size_t(k) * 4); w += k; } }
    if (b) std::memcpy(static_cast<void *>(ring.at(w)), b, size_t(len & ~1) * 4); w += len & ~1; wr.store(w, std::memory_order_release); feed(w); return true;
  }

private:
  static constexpr int LEAD = 1350, SPAN = LEAD + (ROWS * L + 500) + 400, HEAD_NEED = LEAD + (FastDecoder::HEAD * L + 200) + 100;       // of a burst: room before it, and all that is read of it; what locate() reads
  static constexpr int need(int g) { return LEAD + ((14 + 12 * g) * L + 500) + 400; }                                // up to the end of block g
  void feed(int64_t w) {
    const uint64_t t = us(); { std::lock_guard<std::mutex> l(fm);
      if (!locked) { if (!searching && w - look_from > int64_t(PER + ROWS * L + 6000) && t - looked > 60000) { looked = t; searching = true; push({Job::SEARCH, nullptr, 0, (w - int64_t(PER + ROWS * L + 5000)) & ~int64_t(1), 0, t}); } }
      else while (next + HEAD_NEED - LEAD < double(w)) { auto b = std::make_shared<Burst>(); b->id = given++; b->base = (int64_t(next) - LEAD) & ~int64_t(1); b->at = int(std::lround((next - double(b->base)))); b->want = next; push({Job::LOCATE, b, 0, b->base, HEAD_NEED, t}); next += PER; } }
    std::lock_guard<std::mutex> l(jm); ready(w, t); }
  void ready(int64_t w, uint64_t t) {      // under jm: the blocks whose last sample has come
    for (size_t i = 0; i < coming.size();) if (coming[i].base + coming[i].need <= w) { coming[i].came = t; jobs.push_back(std::move(coming[i])); coming.erase(coming.begin() + long(i)); jc.notify_one(); } else i++; behind = jobs.size(); }
  void push(Job j) {      // to find a burst goes first, or its blocks come late. Too much to do: the oldest go
    std::vector<Job> out; { std::lock_guard<std::mutex> l(jm); if (j.what == Job::LOCATE) { auto i = jobs.begin(); while (i != jobs.end() && i->what == Job::LOCATE) ++i; jobs.insert(i, std::move(j)); } else jobs.push_back(std::move(j)); while (jobs.size() > 80) { out.push_back(std::move(jobs.front())); jobs.pop_front(); } behind = jobs.size(); jc.notify_one(); }
    for (auto &o : out) { if (o.what == Job::SEARCH) searching = false; else { { std::lock_guard<std::mutex> l(o.b->m); o.b->late = true; } if (o.what == Job::LOCATE) none(*o.b); else settle(*o.b, o.g, nullptr, false, 0, us()); } } }
  // A stretch of the ring as the decoder takes it.
  bool packed(int64_t base, int, Native &o) { o.p = ring.at(base); return true; }
  bool stale(int64_t base) const { return std::max(wr.load(std::memory_order_acquire), ring.written()) + 60000 - base > int64_t(Ring::SIZE); }

  void work() {
    pthread_setname_np(pthread_self(), "decoder");
    setpriority(PRIO_PROCESS, 0, std::getenv("KOOKA_HEAT") && *std::getenv("KOOKA_HEAT") ? -14 : -8); auto dec = std::make_unique<FastDecoder>(F); dec->hint_bpsk = true; ShotResult R;
    for (;;) { Job j; { std::unique_lock<std::mutex> l(jm); jc.wait(l, [&] { return ending || !jobs.empty(); }); if (ending) return; j = std::move(jobs.front()); jobs.pop_front(); behind = jobs.size(); }
      if (j.what == Job::SEARCH) { dec->only = false; dec->ITER = 25; search(j, *dec); continue; }
      Burst &b = *j.b; const uint64_t a = us(); auto spent = [&] { n.work_us += us() - a; std::lock_guard<std::mutex> l(sm); for (int i = 0; i < 6; i++) st.t[i] += dec->st_.t[i]; dec->st_ = Stages(); }; Native in;
      auto late = [&] { std::lock_guard<std::mutex> l(b.m); b.late = true; }; auto holed = [&] { std::lock_guard<std::mutex> l(b.m); b.holed = true; };
      if (j.what == Job::LOCATE) {
        if (stale(b.base)) { late(); none(b); continue; } if (!packed(b.base, HEAD_NEED + 64, in)) { holed(); none(b); continue; }
        double c; { std::lock_guard<std::mutex> l(fm); c = carrier; } FastDecoder::Place P; const int f = dec->locate(in, b.at, c, sure > .85f && fails < 24, true, P); spent(); if (stale(b.base)) { late(); none(b); continue; }
        if (f <= 0) { sure = 0; { std::lock_guard<std::mutex> l(b.m); b.fine = !f; } none(b); continue; }
        b.P = P; std::lock_guard<std::mutex> l(jm); for (int g = 0; g < 4; g++) coming.push_back({Job::BLOCK, j.b, g, b.base, need(g) + 64, 0}); ready(wr.load(std::memory_order_acquire), us()); continue; }
      // What cannot be read must not cost more than what can, or one hiccup leads to the next: no decoding across lost samples, no trying of other modulations while the known one worked a moment ago, fewer rounds when there is a queue.
      if (stale(b.base)) { late(); settle(b, j.g, nullptr, false, 0, j.came); continue; }
      { const int64_t f = b.base + LEAD + (2 + 12 * j.g) * int64_t(L), t = f + 12 * int64_t(L); int64_t miss_ = 0; { std::lock_guard<std::mutex> l(gm); for (auto &g : gaps) miss_ += std::max<int64_t>(0, std::min(g.second, t) - std::max(g.first, f)); } if (miss_ * 3 > t - f || !packed(b.base, j.need, in)) { holed(); settle(b, j.g, nullptr, false, 0, j.came); continue; } }
      dec->only = fails < 24; dec->ITER = behind > 12 ? 10 : 25; dec->robust = false; BlockResult B; float score; bool sync; const int k = dec->block(in, b.P, j.g, hint, B, score, sync); spent();
      if (stale(b.base)) { late(); settle(b, j.g, nullptr, sync, 0, j.came); continue; } if (k < 0) { std::lock_guard<std::mutex> l(b.m); b.fine = false; }
      settle(b, j.g, k > 0 && B.ok ? &B : nullptr, sync, B.evm, j.came); }
  }
  void none(Burst &b) { for (int g = 0; g < 4; g++) settle(b, g, nullptr, false, 0, us()); }
  // No video in it: is it a VTX in bind mode, and which one? Ten times a second at most, one thread at a time (answer.h).
  std::mutex tm_; int look_n = 0; uint64_t look_us = 0, look_most = 0, look_find = 0; float look_like = 0, look_best = 0;      // what the search did since it was last told
  std::mutex sm; Stages st;
  std::mutex wm; uint64_t asked = 0; uint32_t said_ = 0; std::unique_ptr<avrx::ReplyDecoder> rd;
  // 22.4 MS/s -> 20 MS/s around f Hz, as answer::cut does it from 27.
  static std::vector<cf> cut224(const ci16 *in, int64_t size, int64_t at, int n, double f) {
    constexpr int UP = 25, DN = 28, T = 96; static const auto H = [] { std::vector<float> h(size_t(UP * T)); auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= x * x / (4. * k * k); s += t; } return s; };
      for (int p = 0; p < UP; p++) for (int k = 0; k < T; k++) { const double x = k - (T / 2 - 1) - double(p) / UP, y = x / (T / 2.), a = M_PI * x * UP / DN; h[size_t(p * T + k)] = float((std::abs(a) < 1e-9 ? 1 : std::sin(a) / a) * (std::abs(y) < 1 ? i0(6 * std::sqrt(1 - y * y)) / i0(6) : 0) * UP / DN); } return h; }();
    const int64_t m = int64_t(n) * DN / UP + T + 2; std::vector<cf> x(static_cast<size_t>(m)), o(static_cast<size_t>(n)); for (int64_t i = 0; i < m; i++) { const int64_t q = at - (T / 2 - 1) + i; if (q < 0 || q >= size) continue; const double t = f / 22.4e6 * double(i), a = -2 * M_PI * (t - std::floor(t)); x[size_t(i)] = cf(in[q].re, in[q].im) * cf(float(std::cos(a)), float(std::sin(a))); }
    for (int j = 0; j < n; j++) { const int64_t u = int64_t(j) * DN, i = u / UP; const float *c = &H[size_t(u % UP) * T]; cf r = 0; for (int k = 0; k < T; k++) r += x[size_t(i + k)] * c[k]; o[size_t(j)] = r; }
    return o; }
  void who(const Burst &b) {      // the carrier is where this burst has it: with this radio program that is not known beforehand
    std::unique_lock<std::mutex> l(wm, std::try_to_lock); if (!l || us() - asked < 100000) return; asked = us(); if (us() / 1000 - video < 3000) return;
    constexpr int BEFORE = 3982, LEN = 128200; const int64_t from = b.base + LEAD - BEFORE; for (int i = 0; i < 20 && wr.load() < from + LEN; i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if (from < 0 || wr.load() < from + LEN) return; const auto x = cut224(ring.at(from), LEN, 60, int(5.65 * 20000), (b.P.cfo + b.P.b) * 22.4e6 / N); if (stale(from)) return;
    if (!rd) rd = std::make_unique<avrx::ReplyDecoder>(); const auto r = rd->decode(x.data(), nullptr, x.size(), 0); if (!r || r->goggles != 0xffffffffu || !r->vtx || r->vtx == 0xffffffffu) return;
    if (r->vtx == said_) { vtx = r->vtx; named = us() / 1000; } said_ = r->vtx; }
  // One block is done, read or not: it goes on in its turn. The last one of a burst closes that.
  void settle(Burst &b, int g, BlockResult *B, bool sync, float evm, uint64_t came_) {
    if (B) { hint = B->bits; n.mod = B->bits; n.snr -= int64_t(100 * evm); n.snrs++; }
    { std::lock_guard<std::mutex> o(om); Slot &q = slots[b.id * 4 + uint64_t(g)]; q.came = came_; if (B) { q.ok = true; q.rec = std::move(B->rec); }
      while (!slots.empty() && slots.begin()->first == turn) { Slot x = std::move(slots.begin()->second); slots.erase(slots.begin()); turn++; if (x.ok) give(x); } }
    { std::lock_guard<std::mutex> l(b.m); b.good += B != nullptr; b.sync |= sync; if (--b.left) return; }
    finish(b); }
  void give(Slot &x) {      // under om
    const int d = last < 0 ? 1 : int8_t(uint8_t(x.rec.seq - last)); if (d <= 0 && d > -60 && ++olds < 24) return;       // had that one
    olds = 0; if (d > 1) n.holes += uint64_t(d - 1); last = x.rec.seq; came = x.came; if (note && !x.rec.user.empty()) note(x.rec.user); sample.record(x.rec.seq, x.rec.data, avrx::SETS, sizeof avrx::SETS); clean.record(x.rec.seq, x.rec.data); }
  void finish(Burst &b) {
    n.late += b.late; n.holed += b.holed && !b.late && !b.good; if ((b.late || b.holed) && !b.good) return;
    const bool ok = b.good > 0; n.bursts++; n.all += 4; n.ok += uint64_t(b.good); n.hit += b.sync; if (b.sync || ok) heard = us() / 1000; if (ok) video = us() / 1000;
    if (b.sync && b.P.rms > 0 && n.gain != 99) { n.sig += int64_t(100 * (20 * std::log10(double(b.P.rms) / 2048) - n.gain + SIGNAL_AT)); n.sigs++; }
    { std::lock_guard<std::mutex> l(fm); if (locked) { if (ok) { fails = 0; sure = b.P.cp; } else { fails++; sure = 0; }
        if (ok) { miss = 0; carrier = b.P.cfo + b.P.b; const double e = double(b.base) + double(b.P.a0) - b.want; if (std::abs(e) < 3000) next += .2 * e; }
        else if (b.fine && b.sync) miss = std::max(0, miss - 1); else if (++miss >= 24) { locked = false; look_from = wr; } } }
    if (b.fine && b.sync && !ok) who(b); }

  void search(const Job &j, FastDecoder &dec) {
    const int len = int(PER + ROWS * L + 4500); struct Free { std::atomic<bool> &s; ~Free() { s = false; } } fr{searching}; if (stale(j.base)) return; static thread_local std::vector<cf> x; const int m = len - 64; const uint64_t t0 = us(); struct Took { Receiver &r; uint64_t t; ~Took() { const uint64_t d = us() - t; std::lock_guard<std::mutex> l(r.tm_); r.look_n++; r.look_us += d; r.look_most = std::max(r.look_most, d); } } took{*this, t0};
    // On a copy: this can take longer than the ring lasts, and what is written over meanwhile matches nothing.
    Native in; if (!packed(j.base, len + 64, in)) return; static thread_local std::vector<ci16> own; own.assign(in.p, in.p + len + 64); if (stale(j.base)) return; in.p = own.data(); x.resize(size_t(m));
    for (int i = 0; i < m; i++) x[size_t(i)] = cf(in.p[i].re, in.p[i].im);
    float like; const int at = find(x, int(PER), like); { std::lock_guard<std::mutex> l(tm_); look_find = std::max(look_find, us() - t0); look_like = std::max(look_like, like); } if (at < 0 || like < .2f) { std::lock_guard<std::mutex> l(fm); look_from = wr - int64_t(PER); return; }
    // The place is known to a symbol, the carrier to a step. The pilots say which.
    const double c0 = [&] { std::lock_guard<std::mutex> l(fm); return ever && tries % 3 != 2 ? carrier : double(PLACES[(ever ? tries / 3 : tries) % std::size(PLACES)]) * N / 22.4e6; }(); ShotResult R, B; int bs = 0; float best = 0;
    dec.skim = true; struct Whole { bool &b; ~Whole() { b = false; } } wh{dec.skim}; for (int s : {1, 0, 2, -1, -2, 3}) {      /* a burst has more symbols than the 50 that are looked at, all with a prefix: find() may take the wrong ones of them */ int p = at + s * L; if (p < 220) p += int(PER);      /* before this stretch: then the next one is in it */ if (p < 220 || (int64_t(p) + ROWS * L + 200) + 64 > len) continue; for (int k = 0; k < 13; k++) { const double c = c0 + (k & 1 ? (k + 1) / 2 : -k / 2); if (!dec.burst(in, int64_t(len) + 64, p, c, hint, R) || !R.sync) continue; int g = 0; for (auto &b : R.blocks) g += b.ok; const float v = R.score + float(g); if (v > best) { best = v; B = R; bs = s; } if (g >= 2 || R.score > .6f) { k = 99; } } if (best > .6f) break; }
    (void)bs; const int64_t now = wr; std::lock_guard<std::mutex> l(fm); { std::lock_guard<std::mutex> t(tm_); look_best = std::max(look_best, best); static int kept = 0; const char *f = std::getenv("KOOKA_SAW"); if (f && kept < 4 && like > .8f && best < .25f && us() - t0 < 5000000) { char n_[300]; std::snprintf(n_, sizeof n_, "%s%d", f, ++kept); if (FILE *o = std::fopen(n_, "wb")) { std::fwrite(own.data(), 4, own.size(), o); std::fclose(o); std::printf("search: a clear signal (%.2f) that matches nothing, kept as number %d; place %d, looked at %.0f kHz\n", like, kept, at, c0 * 22.4e3 / N); } } } if (best < std::max(.25f, .6f * like - .15f)) {      /* a clear signal has to match the pilots clearly, or this is a place that only looks a little like the right one */ tries++; look_from = now - int64_t(PER); return; }
    if (!ever) { ever = true; std::printf("live: %.1f s: found, likeness %.2f\n", double(now) / 22.4e6, best); std::printf("live: the signal is %+.0f kHz from where the radio is tuned (try %d)\n", B.cfo / 1e3, tries + 1); }
    heard = us() / 1000; carrier = B.cfo * N / 22.4e6; next = double(j.base) + B.sym0; while (next - LEAD < double(now) - PER) next += PER; tries = 0; miss = 0; locked = true; std::lock_guard<std::mutex> o(om); last = -1;
  }
};

// PIPE: frames from kooka-rx. link: a small file (in memory) that says when a VTX was last heard, for the program that calls it. save: also keep the pictures (tests), or null.
// notes, state: messages for when there is no picture, and the file that says which one; or null.
inline int run(const Tables &T, const char *pipe, int port, const char *link, int threads, const char *save, const char *notes = nullptr, const char *state = nullptr) {
  signal(SIGPIPE, SIG_IGN); setvbuf(stdout, nullptr, _IOLBF, 0);
  // The display has a thread of its own: whoever waits for it is not a decoder. Three pictures behind: on to the next whole one.
  struct Pic { Bytes a; bool key; uint64_t came; }; std::deque<Pic> q; std::mutex m; std::condition_variable cv; bool end = false, skip = false; std::atomic<bool> gone{false}; Counts *cnt = nullptr; Receiver *rcv = nullptr; const Notes note(notes); uint64_t noted = 0; FILE *keep_ = save ? std::fopen(save, "wb") : nullptr; std::vector<uint32_t> lags;
  Screen s; bool shown = false; if (port) { if (!s.open(port, 20)) { std::printf("failed: the goggles' PC Display did not answer (%d)\n", s.ack.load()); return 1; } shown = true; std::puts("the display is ready"); }
  // No picture for 1.5 s: the message for what is going on, twice a second (a decoder may hold a picture back until the next one comes). The video begins afresh after it.
  uint64_t video = 0; bool since = false, gap = false; auto tell = [&] { if (!shown || note.empty() || Screen::now() - video < 1500000) return true; std::string w = word_in(state); if (w != "on") gap = false; else if (gap || since) { gap = true; w = "lost"; } since = false; const auto *a = note.get(w); if (!a) return true;
    { std::lock_guard<std::mutex> l(m); if (!q.empty()) return true; skip = true; if (rcv) rcv->restart(); } noted++; if (keep_) std::fwrite(a->data(), 1, a->size(), keep_); return s.picture(*a, true); };
  Recorder card(std::getenv("KOOKA_CARD"));
  std::thread sender([&] { pthread_setname_np(pthread_self(), "to-display"); for (;;) { Pic p; { std::unique_lock<std::mutex> l(m); while (!cv.wait_for(l, std::chrono::milliseconds(500), [&] { return end || !q.empty(); })) { l.unlock(); const bool fine = tell(); l.lock(); if (!fine) { gone = true; return; } } if (q.empty()) return; p = std::move(q.front()); q.pop_front(); } video = Screen::now(); since = true; if (keep_) std::fwrite(p.a.data(), 1, p.a.size(), keep_); card.picture(p.a, p.key); if (shown && !s.picture(p.a, p.key)) { gone = true; return; } const uint64_t d = Screen::now() - p.came; cnt->lag_us += d; cnt->lags++; std::lock_guard<std::mutex> l(m); if (lags.size() < 100000) lags.push_back(uint32_t(d)); } });
  int r = 0; {
    Receiver R(T, threads, [&](const Bytes &a, bool key, uint64_t came) { std::lock_guard<std::mutex> l(m); if (skip && !key) { cnt->dropped++; return; } if (!save && q.size() >= 6) { cnt->dropped += q.size() + 1; q.clear(); skip = !key; if (!key) return; } skip = false; q.push_back({a, key, came}); cv.notify_one(); }); { std::lock_guard<std::mutex> l(m); cnt = &R.n; rcv = &R; }
    // What the VTX tells besides the video: its own state, and the flight controller's screen
    struct Status { uint64_t at = 0; double volt = 0, temp = 0, snr = 0; int err = 0, standby = 0, armed = 0, agc = 0; } vs; std::mutex vm; avrx::Osd fc; const char *show_ = std::getenv("KOOKA_SHOW"); const char *testa = std::getenv("KOOKA_TEST_ARMED"), *gp = std::getenv("KOOKA_GOGGLES"); Menu menu(std::getenv("KOOKA_SET"), !show_ || std::strchr(show_, 'r'), !show_ || std::strchr(show_, 'o'), gp ? std::atoi(gp) : 0);
    std::array<Readout::Line, 4> full{}; uint64_t mt = 0, drew = 0, arm_t = 0, off_t_ = 0; uint32_t drawn = 0; Armed arm; Bytes state0; int states = 0, armv = 0, failed = 0; bool is_armed = false, rec = false, usb = false; uint64_t again = 0; uint64_t up = 0, fct = 0; int weak = 0, fcv = 0; std::vector<float> hears;
    R.note = [&](const Bytes &u) { user_messages(u, [&](const Bytes &p) { if (p.size() > 2 && p[0] == 0x20 && p[1] == 0x42) { fc.feed(&p[2], p.size() - 2, int64_t(Screen::now() / 1000)); std::lock_guard<std::mutex> k(vm); arm.bytes(&p[2], p.size() - 2, Screen::now()); return; }
      const std::string l = status_line(p); Status v; int g[4]; if (l.empty() || std::sscanf(l.c_str(), "volt %lf temp %lf snr %lf err %d agc %d,%d,%d,%d standby %d armed %d", &v.volt, &v.temp, &v.snr, &v.err, g, g + 1, g + 2, g + 3, &v.standby, &v.armed) != 10) return; v.agc = g[0]; v.at = Screen::now(); std::lock_guard<std::mutex> k(vm); vs = v; arm.status(v.armed != 0, v.at); { const Bytes b_(p.begin() + 15 + 11, p.begin() + 15 + 33); if (b_ != state0 && states < 40) { states++; state0 = b_; std::printf("the VTX's state: %s\n", hexs(b_).c_str()); } } if (hears.size() < 100000) hears.push_back(float(v.snr)); }); };
    { sched_param sp{}; sp.sched_priority = 5; if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp)) setpriority(PRIO_PROCESS, 0, -15); }      // only this thread: whoever takes the samples goes before the decoders
    std::printf("live: ring /proc/%d/fd/%d\n", int(getpid()), R.ring_file()); std::puts("live: ready for the radio"); const int in = ::open(pipe, O_RDONLY); if (in < 0) { std::printf("failed: %s: %s\n", pipe, std::strerror(errno)); r = 1; }
    std::vector<uint8_t> b(1 << 20); size_t have = 0; uint64_t t0 = 0, said = 0, wrote = 0, total = 0, junk = 0; struct { uint64_t bu, ok, all, un, la, dr, lag, lags, lost, wu; } was{}; std::string tl; bool on = false; Usage use; uint64_t use0 = 0; bool used = false; Readout osd(std::getenv("KOOKA_OSD")); struct { uint64_t t, sigs, snrs, ok, all; int64_t sig, snr; } ow{}; struct { uint64_t sigs, snrs; int64_t sig, snr; } lw{}; std::vector<float> sigv, snrv; Stall stall; uint64_t last = 0, lost0 = 0; double far = 0, reach = 0; int far_said = 0; uint64_t far_t = 0; const char *const hf_ = std::getenv("KOOKA_HEAT"), *const by = hf_ && *hf_ ? "MAIN" : "WIFI"; const char *heat_f = std::getenv("KOOKA_HEAT"); int heat_max = 0; const uint64_t ends = [] { const char *e = std::getenv("KOOKA_ENDS"); return uint64_t(e ? std::max(0, std::atoi(e)) : 0); }();
    double i0 = 0, a0 = 0; auto cpu = [](double &i, double &a) { FILE *f = std::fopen("/proc/stat", "r"); if (!f) return; unsigned long long v[8] = {}; if (std::fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7) == 8) { i = double(v[3] + v[4]); a = 0; for (auto x : v) a += double(x); } std::fclose(f); }; cpu(i0, a0);
    char hb[80]; auto heard_now = [&](Counts &c) -> const char * { const uint64_t a = c.sigs - lw.sigs, b = c.snrs - lw.snrs; hb[0] = 0; if (a) { const double x = double(c.sig - lw.sig) / double(a) / 100; sigv.push_back(float(x)); int n_ = std::snprintf(hb, sizeof hb, ", signal %.0f dB", x); if (b) { const double y = double(c.snr - lw.snr) / double(b) / 100; snrv.push_back(float(y)); std::snprintf(hb + n_, sizeof hb - size_t(n_), ", SNR %.1f dB", y); } } lw = {c.sigs, c.snrs, c.sig, c.snr}; return hb; };
    while (!r && !gone) { const ssize_t k = ::read(in, b.data() + have, b.size() - have); if (k < 0 && errno == EINTR) continue; if (k <= 0) break; have += size_t(k); total += uint64_t(k); size_t p = 0; const uint64_t now = Screen::now(); if (last && now - last > 60000) stall.say(double(now - t0) / 1e6, double(now - last) / 1e3, 0); last = now; if (!t0) { t0 = said = now; std::puts("live: the radio sends"); }
      while (have - p >= 16) { const uint8_t *h = &b[p]; auto u16 = [&](int i) { return h[i] | h[i + 1] << 8; }; if (u16(0) != 0x5149 || u16(2) != 0x3150 || !u16(8)) { p++; junk++; continue; } if (h[6] & 0x80) { R.frame(h, nullptr); p += 16; continue; } const size_t body = size_t(u16(8) + 1) / 2 * 3; if ((h[6] & 15) != 9) { p += 16; junk += 16; continue; } if (have - p < 16 + body) break; R.frame(h, h + 16); p += 16 + body; }
      if (p) { std::memmove(b.data(), &b[p], have - p); have -= p; }
      if (R.n.lost - lost0 > 448000) stall.say(double(now - t0) / 1e6, 0, double(R.n.lost - lost0) / 22.4e3); lost0 = R.n.lost;
      if (now - ow.t > 400000) { Counts &c = R.n; const uint64_t a = c.sigs - ow.sigs, b = c.snrs - ow.snrs, ok = c.ok - ow.ok, al = c.all - ow.all; char t[52]; Readout::Line l[Readout::LINES]; const bool show_r = menu.readout();      // what is written into the picture
        if (a && al) { const int q = int(100 * ok / al), db = b ? int(std::lround(double(c.snr - ow.snr) / double(b) / 100)) : 0; const uint32_t col = q < 80 || (b && db < 7) ? 2 : q < 97 || db < 10 ? 1 : 0; if (ok && !up) up = now; weak = ok && col == 2 ? weak + 1 : 0;
          if (show_r) { std::snprintf(t, sizeof t, "RSSI %.0f dB  SNR %s dB  LINK %d%%  %s", double(c.sig - ow.sig) / double(a) / 100, b ? std::to_string(db).c_str() : "-", q, by); l[0].set(t, col);
            Status v; { std::lock_guard<std::mutex> g(vm); v = vs; } int k = 0; t[0] = 0; if (v.at && now - v.at < 5000000) k = std::snprintf(t, sizeof t, "VTX %.2f V  %.0f C  HEARS %.0f dB  ", v.volt, v.temp, v.snr); if (up) { const int s_ = int((now - up) / 1000000); std::snprintf(t + k, sizeof t - size_t(k), "%d:%02d", s_ / 60, s_ % 60); } { const size_t e_ = std::strlen(t); const int r_ = int(card.seconds()); if (rec && card.now() == 1) std::snprintf(t + e_, sizeof t - e_, "  REC %d:%02d", r_ / 60, r_ % 60); else if (failed) std::snprintf(t + e_, sizeof t - e_, failed == -2 ? usb ? "  UNPLUG USB" : "  NO SD CARD" : failed == -4 ? "  SD CARD FULL" : "  SD CARD ERROR"); } l[1].set(t, k && v.snr < 5 ? 1 : 0); }
          if (weak >= 2) l[2].set("LOW SIGNAL", 2); Status v; { std::lock_guard<std::mutex> g(vm); v = vs; }
          // How far: the picture stays good until a second before it is gone, so LINK does not warn. Seen on the way out: -44 dB and gain 50 near by, -70 and 90 for half a minute, gone at -78 and 98
          { const double r_ = double(c.sig - ow.sig) / double(a) / 100; far = far == 0 ? r_ : far + .25 * (r_ - far); const bool vq = v.at && now - v.at < 5000000; reach = vq ? reach + .25 * (v.agc - reach) : 0; const int f_ = far <= -71 || (far <= -60 && reach >= 95) ? 2 : far <= -64 || (far <= -60 && reach >= 88) ? 1 : 0; if (f_) l[2].set(f_ == 2 ? "TURN BACK  VIDEO ENDS SOON" : "SIGNAL FADING", uint32_t(f_)); if (f_ != far_said && now - far_t > 1000000) { far_said = f_; far_t = now; std::printf("live: %.1f s: told how far it is: %s (%.0f dB, gain %.0f)\n", double(now - t0) / 1e6, f_ == 2 ? "turn back" : f_ ? "fading" : "fine", far, reach); } } if (v.at && now - v.at < 5000000 && v.temp >= 80) { std::snprintf(t, sizeof t, v.temp >= 90 ? "VTX TOO HOT %.0f C" : "VTX HOT %.0f C", v.temp); l[3].set(t, v.temp >= 90 ? 2 : 1); }
          // What ends the video soon is said before it happens: a warm transmitter in the goggles, and the end of the time that the radio transmits at most (30 minutes of calls)
          if (heat_f) { int c_ = 0; if (FILE *f = std::fopen(heat_f, "r")) { if (std::fscanf(f, "%d", &c_) != 1) c_ = 0; std::fclose(f); } if (c_ >= 62) { std::snprintf(t, sizeof t, "GOGGLES HOT %d C  LAND NOW", c_); l[2].set(t, 2); if (c_ > heat_max) std::printf("live: %.1f s: said that the goggles are hot, %d C\n", double(now - t0) / 1e6, c_); heat_max = std::max(heat_max, c_); } }
          if (ends && now - t0 > (ends - 300) * 1000000ull) { const int64_t s_ = int64_t(ends) - int64_t((now - t0) / 1000000); std::snprintf(t, sizeof t, "LAND  VIDEO ENDS IN %d:%02d", int(std::max<int64_t>(s_, 0) / 60), int(std::max<int64_t>(s_, 0) % 60)); l[2].set(t, 2); } } else { up = 0; weak = 0; far = 0; }
        full = {}; std::copy(std::begin(l), std::begin(l) + 4, full.begin()); ow = {now, c.sigs, c.snrs, c.ok, c.all, c.sig, c.snr}; }
      // The menu answers at once, the figures twice a second
      if (now - mt > 60000) { mt = now; const uint32_t dr = osd.drawn(); if (dr != drawn) { drawn = dr; drew = now; } Readout::Line l[Readout::LINES]; std::copy(full.begin(), full.end(), l); menu.draw(l + 4, drew && now - drew < 1200000); osd.lines(l);
        // Recording: always, or while the craft is armed and for 3 s after it
        if (now - arm_t > 100000) { arm_t = now; const auto v = fc.screen(armv); if (!v.empty()) armv = v[0]; std::lock_guard<std::mutex> g(vm); if (!v.empty()) arm.screen(v, now); bool a = arm.now(now); if (testa) { double x = 0, y = 0; if (std::sscanf(testa, "%lf-%lf", &x, &y) == 2) a = now - t0 >= uint64_t(1e6 * x) && now - t0 < uint64_t(1e6 * y); } if (a != is_armed) { is_armed = a; std::printf("live: %.1f s: %s (%s)\n", double(now - t0) / 1e6, a ? "armed" : "not armed", arm.who()); } }
        // A card that is not there is asked for again every 5 s: the goggles take theirs back from a PC when the cable goes
        { const int how = menu.record(); const bool want = how == 2 || (how == 1 && is_armed); if (want) off_t_ = 0; else { failed = 0; again = 0; if (!off_t_) off_t_ = now; } if (want && !rec && now >= again) rec = card.start(); if (rec && card.now() == 1) failed = 0; if (rec && !want && (!how || now - off_t_ > 3000000)) { rec = false; card.off(); } if (rec && card.now() < 0) { rec = false; failed = card.now(); usb = failed == -2 && Recorder::plugged(); again = now + 5000000; } } }
      const bool show_o = menu.osd(); if (!show_o && fcv) { fcv = 0; osd.screen({0, 0, 0}); }
      if (show_o && now - fct > 100000) { fct = now; const auto v = fc.screen(fcv); if (!v.empty()) { fcv = v[0]; osd.screen(v); } }
      if (link && now - wrote > 50000) { wrote = now; char t[256]; std::snprintf(t, sizeof t, "%s.new", link); if (FILE *f = std::fopen(t, "w")) { std::fprintf(f, "%llu %llu %08x %llu %d\n", (unsigned long long)R.heard.load(), (unsigned long long)R.video.load(), R.vtx.load(), (unsigned long long)R.named.load(), 0); std::fclose(f); std::rename(t, link); } }
      if (now - said > 1000000u) { const double d = double(now - said) / 1e6; Counts &c = R.n; double i1 = i0, a1 = a0; cpu(i1, a1); const uint64_t lg = c.lags - was.lags; const bool lk = R.is_locked(); if (lk != on) { on = lk; std::printf(lk ? "live: the VTX's signal is there\n" : "live: the VTX's signal is gone\n"); }
        std::printf("live %5.1f s: %s, level %d, %.0f bursts, blocks %.0f %%, %s, %.0f pictures a second, %llu bursts late, %llu pictures dropped, %llu samples lost, %.0f ms from radio to display, %.1f ms a burst, processor idle %.0f %%%s\n", double(now - t0) / 1e6, lk ? "locked" : "looking", c.level.load(), double(c.bursts - was.bu) / d, c.all > was.all ? 100. * double(c.ok - was.ok) / double(c.all - was.all) : 0, c.mod == 2 ? "QPSK" : c.mod == 4 ? "16QAM" : c.mod == 6 ? "64QAM" : "-", double(c.units - was.un) / d, (unsigned long long)(c.late + c.holed - was.la), (unsigned long long)(c.dropped - was.dr), (unsigned long long)(c.lost - was.lost), lg ? double(c.lag_us - was.lag) / double(lg) / 1e3 : 0, c.bursts > was.bu ? double(c.work_us - was.wu) / double(c.bursts - was.bu) / 1e3 : 0, a1 > a0 ? 100 * (i1 - i0) / (a1 - a0) : 0, heard_now(c)); { std::lock_guard<std::mutex> g(vm); if (vs.at && now - vs.at < 5000000) std::printf("vtx  %5.1f s: %.2f V, %.0f C, hears us with %.1f dB, %d errors, gain %d, %s, %s\n", double(now - t0) / 1e6, vs.volt, vs.temp, vs.snr, vs.err, vs.agc, vs.standby ? "standby" : "full power", is_armed ? "armed" : "not armed"); } { static int nth = 0; if (++nth % 4 == 0) R.tell_search(); } stall.tick();
        if (lk && c.ok > was.ok + 300 && !use.begun) { use.begin(); use0 = now; } else if (use.begun && !used && (!lk || now - use0 > 20000000)) { used = true; if (now - use0 > 3000000) use.say(double(now - use0) / 1e6); else use.begun = used = false; }      /* while it is really at work, 20 s at most */
        if (tl.size() < 3600) tl += c.ok - was.ok > (c.all - was.all) * 9 / 10 && c.ok > was.ok ? '#' : c.ok > was.ok ? '+' : lk ? '-' : '.'; i0 = i1; a0 = a1; was = {c.bursts, c.ok, c.all, c.units, c.late + c.holed, c.dropped, c.lag_us, c.lags, c.lost, c.work_us}; said = now; } }
    if (use.begun && !used && Screen::now() - use0 > 3000000) use.say(double(Screen::now() - use0) / 1e6);
    if (in >= 0) ::close(in); std::this_thread::sleep_for(std::chrono::milliseconds(150)); Counts &c = R.n; const double sec = t0 ? double(Screen::now() - t0) / 1e6 : 0; { std::lock_guard<std::mutex> l(m); end = true; rcv = nullptr; } cv.notify_all(); sender.join(); card.stop(); arm.say(); R.sample.end(std::getenv("KOOKA_SAMPLE"), c.units, shown ? uint64_t(s.shown) : uint64_t(c.units));
    std::sort(lags.begin(), lags.end()); auto pc = [&](double q) { return lags.empty() ? 0. : lags[size_t(double(lags.size() - 1) * q)] / 1e3; };
    if (shown) { std::this_thread::sleep_for(std::chrono::milliseconds(200)); s.close(); const double q = double(std::max<uint64_t>(s.shown, 1)); std::printf("the display     %llu of %llu pictures, %llu dropped, decoder %.1f ms, from sent to shown %.1f ms\n", (unsigned long long)s.shown.load(), (unsigned long long)s.sent, (unsigned long long)s.dropped.load(), double(s.decode_us) / q / 1e3, double(s.wait_us) / q / 1e3); if (noted) std::printf("messages        %llu shown while there was no picture\n", (unsigned long long)noted); }
    if (!sigv.empty() && !snrv.empty()) { std::sort(sigv.begin(), sigv.end()); std::sort(snrv.begin(), snrv.end()); std::printf("signal          %.0f dB in the middle, %.0f to %.0f; SNR %.1f dB, %.1f at the least (seconds; dB from a zero of our own, not dBm)\n", sigv[sigv.size() / 2], sigv[0], sigv.back(), snrv[snrv.size() / 2], snrv[0]); }
    if (!hears.empty()) { std::sort(hears.begin(), hears.end()); std::printf("the VTX         hears us with %.1f dB in the middle, %.1f at the least; flight controller screens: %d good, %d damaged\n", hears[hears.size() / 2], hears[0], fc.frames(), fc.bad()); }
    { const Stages t = R.stages(); if (c.bursts) { std::printf("decoder         ms per burst:"); for (int i = 0; i < 6; i++) std::printf(" %s %.1f", Stages::name(i), t.t[i] * 1e3 / double(c.bursts)); std::puts(""); } }
    std::printf("time            [%s]\n                a second each: . nothing, - signal, + some of it read, # nearly all\nradio to display %.1f ms in the middle, %.1f ms for 95 of 100\n", tl.c_str(), pc(.5), pc(.95));
    std::printf("RESULT: live %.1f s bursts %llu blocks %llu of %llu pictures %llu keys %llu late %llu dropped %llu lost %llu shown %llu lag %.1f junk %llu\n", sec, (unsigned long long)c.bursts, (unsigned long long)c.ok, (unsigned long long)c.all, (unsigned long long)c.units, (unsigned long long)c.keys, (unsigned long long)(c.late + c.holed), (unsigned long long)c.dropped, (unsigned long long)c.lost, (unsigned long long)(shown ? s.shown.load() : 0), pc(.5), (unsigned long long)junk); (void)total; }
  if (keep_) std::fclose(keep_); return r;
}
}  // namespace live
#endif
