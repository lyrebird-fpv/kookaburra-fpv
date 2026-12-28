// SPDX-License-Identifier: GPL-2.0-only
// Keeps the pictures on the goggles' SD card, as they came, in .mp4 files (H.265). The live picture never waits for it: what comes goes into a buffer, a thread of low priority writes, and if the card does not keep up,
// pictures are left out of the file until the next whole one. The file is made of parts of about a second, each complete in itself, so a power cut costs the last second and not the recording.
#pragma once
#include <cerrno>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <pthread.h>
#include <string>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>
#include <vector>
class Recorder {
  using Bytes = std::vector<uint8_t>;
  // ---- MP4: boxes ----
  struct Box { Bytes b; void u8(uint32_t v) { b.push_back(uint8_t(v)); } void u16(uint32_t v) { u8(v >> 8); u8(v); } void u32(uint32_t v) { u16(v >> 16); u16(v); } void u64(uint64_t v) { u32(uint32_t(v >> 32)); u32(uint32_t(v)); } void z(int n) { b.insert(b.end(), size_t(n), 0); }
    void s(const char *t) { b.insert(b.end(), t, t + 4); } void add(const Bytes &x) { b.insert(b.end(), x.begin(), x.end()); }
    template <class F> void box(const char *t, F &&f) { const size_t at = b.size(); u32(0); s(t); f(); const uint32_t n = uint32_t(b.size() - at); for (int i = 0; i < 4; i++) b[at + size_t(i)] = uint8_t(n >> (24 - 8 * i)); }
    template <class F> void full(const char *t, uint32_t v, F &&f) { box(t, [&] { u32(v); f(); }); } };
  struct Nal { const uint8_t *p; size_t n; int type() const { return p[0] >> 1 & 63; } };
  static std::vector<Nal> nals(const Bytes &a) { std::vector<Nal> o; size_t i = 0, from = 0; bool in = false; const size_t n = a.size(); while (i + 3 <= n) { if (a[i + 2] > 1) { i += 3; continue; } if (!a[i] && !a[i + 1] && a[i + 2] == 1) { if (in) { size_t e = i; while (e > from && !a[e - 1]) e--; if (e > from + 1) o.push_back({&a[from], e - from}); } from = i + 3; in = true; i += 3; } else i++; } if (in && n > from + 1) o.push_back({&a[from], n - from}); return o; }
  // Picture size and what a player wants to know first, from the sequence parameters. false: not understood.
  struct Look { int w = 0, h = 0, chroma = 1, luma = 8, chr = 8; uint8_t profile[12] = {}; };
  static bool look(const Nal &sps, Look &o) { Bytes r; for (size_t i = 2, z = 0; i < sps.n; i++) { if (z >= 2 && sps.p[i] == 3) { z = 0; continue; } z = sps.p[i] ? 0 : z + 1; r.push_back(sps.p[i]); }
    size_t at = 0; bool bad = false; auto u = [&](int n) { uint32_t v = 0; while (n--) { if (at >= 8 * r.size()) { bad = true; return 0u; } v = v << 1 | (r[at / 8] >> (7 - at % 8) & 1); at++; } return v; }; auto ue = [&] { int z = 0; while (!bad && !u(1)) if (++z > 31) { bad = true; break; } return bad ? 0u : (1u << z) - 1 + u(z); };
    if (r.size() < 14) return false; u(4); const uint32_t sub = u(3); u(1); for (auto &x : o.profile) x = uint8_t(u(8)); if (sub) return false; ue(); o.chroma = int(ue()); if (o.chroma == 3) u(1); o.w = int(ue()); o.h = int(ue()); if (u(1)) { const int sx = o.chroma == 1 || o.chroma == 2 ? 2 : 1, sy = o.chroma == 1 ? 2 : 1; const int a = int(ue()), b = int(ue()), c = int(ue()), d = int(ue()); o.w -= sx * (a + b); o.h -= sy * (c + d); }
    o.luma = 8 + int(ue()); o.chr = 8 + int(ue()); return !bad && o.w >= 64 && o.h >= 64 && o.w <= 8192 && o.h <= 8192; }
  static constexpr uint32_t SCALE = 90000;
  static bool head(const Bytes &vps, const Bytes &sps, const Bytes &pps, Bytes &out) { Look k; if (!look({sps.data(), sps.size()}, k)) return false; Box o; auto matrix = [&] { for (uint32_t v : {0x10000u, 0u, 0u, 0u, 0x10000u, 0u, 0u, 0u, 0x40000000u}) o.u32(v); };
    o.box("ftyp", [&] { o.s("iso5"); o.u32(0x200); o.s("iso5"); o.s("iso6"); o.s("mp41"); });
    o.box("moov", [&] { o.full("mvhd", 0, [&] { o.z(8); o.u32(1000); o.u32(0); o.u32(0x10000); o.u16(0x100); o.z(10); matrix(); o.z(24); o.u32(2); });
      o.box("trak", [&] { o.full("tkhd", 3, [&] { o.z(8); o.u32(1); o.z(4); o.u32(0); o.z(8); o.z(8); matrix(); o.u32(uint32_t(k.w) << 16); o.u32(uint32_t(k.h) << 16); });
        o.box("mdia", [&] { o.full("mdhd", 0, [&] { o.z(8); o.u32(SCALE); o.u32(0); o.u16(0x55c4); o.u16(0); }); o.full("hdlr", 0, [&] { o.u32(0); o.s("vide"); o.z(12); o.s("vide"); o.u8(0); });
          o.box("minf", [&] { o.full("vmhd", 1, [&] { o.z(8); }); o.box("dinf", [&] { o.full("dref", 0, [&] { o.u32(1); o.full("url ", 1, [] {}); }); });
            o.box("stbl", [&] { o.full("stsd", 0, [&] { o.u32(1); o.box("hev1", [&] { o.z(6); o.u16(1); o.z(16); o.u16(uint32_t(k.w)); o.u16(uint32_t(k.h)); o.u32(0x480000); o.u32(0x480000); o.u32(0); o.u16(1); o.z(32); o.u16(0x18); o.u16(0xffff);
                o.box("hvcC", [&] { o.u8(1); for (uint8_t x : k.profile) o.u8(x); o.u16(0xf000); o.u8(0xfc); o.u8(0xfcu | uint32_t(k.chroma)); o.u8(0xf8u | uint32_t(k.luma - 8)); o.u8(0xf8u | uint32_t(k.chr - 8)); o.u16(0); o.u8(0x0f); o.u8(3); for (auto *q : {&vps, &sps, &pps}) { o.u8(uint32_t(0x80 | ((*q)[0] >> 1 & 63))); o.u16(1); o.u16(uint32_t(q->size())); o.add(*q); } }); }); });
              o.full("stts", 0, [&] { o.u32(0); }); o.full("stsc", 0, [&] { o.u32(0); }); o.full("stsz", 0, [&] { o.z(8); }); o.full("stco", 0, [&] { o.u32(0); }); }); }); }); });
      o.box("mvex", [&] { o.full("trex", 0, [&] { o.u32(1); o.u32(1); o.z(12); }); }); }); out = std::move(o.b); return true; }
  struct Pic { Bytes a; bool key; uint64_t at; };
  struct Sample { uint32_t size, len; bool key; };
  static Bytes part(uint32_t no, uint64_t when, const std::vector<Sample> &v, size_t data) { Box o; size_t off = 0; o.box("moof", [&] { o.full("mfhd", 0, [&] { o.u32(no); }); o.box("traf", [&] { o.full("tfhd", 0x20000, [&] { o.u32(1); }); o.full("tfdt", 0x1000000, [&] { o.u64(when); });
        o.full("trun", 0x701, [&] { o.u32(uint32_t(v.size())); off = o.b.size(); o.u32(0); for (auto &s : v) { o.u32(s.len); o.u32(s.size); o.u32(s.key ? 0x2000000u : 0x1010000u); } }); }); }); const uint32_t n = uint32_t(o.b.size() + 8); for (int i = 0; i < 4; i++) o.b[off + size_t(i)] = uint8_t(n >> (24 - 8 * i)); o.u32(uint32_t(data + 8)); o.s("mdat"); return std::move(o.b); }

  std::string dir, name; int told = 0; std::deque<Pic> q; size_t have = 0; std::mutex m; std::condition_variable cv; std::thread th; std::atomic<bool> busy{false}; bool on = false, end = false, wait_key = true; std::atomic<int> state{0}; std::atomic<uint64_t> bytes{0}, begun{0}, left_out{0}, pics{0};
  static constexpr size_t MOST = 6u << 20; static constexpr uint64_t FREE = 200ull << 20, FILE_MOST = 3500ull << 20;      // the card's file system takes files of 4 GB
  static uint64_t us() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec) * 1000000 + uint64_t(t.tv_nsec) / 1000; }
  // A card is there if something is mounted at its place: else we would write into the goggles' own memory.
  int fresh() { struct stat a, b; std::string up = dir.substr(0, dir.rfind('/')); if (!std::getenv("KOOKA_CARD_ANY") && (stat(dir.c_str(), &a) || stat(up.empty() ? "/" : up.c_str(), &b) || a.st_dev == b.st_dev)) return -2;
    const std::string d = dir + "/Kookaburra"; if (mkdir(d.c_str(), 0775) && errno != EEXIST) return -3; int no = 0; if (DIR *l = opendir(d.c_str())) { while (dirent *e = readdir(l)) { int k; if (std::sscanf(e->d_name, "KOOKA_%d.mp4", &k) == 1) no = std::max(no, k); } closedir(l); }
    char t[40]; std::snprintf(t, sizeof t, "/KOOKA_%04d.mp4", no + 1); name = d + t; return ::open(name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0664); }
  bool room() const { struct statvfs s; return statvfs(dir.c_str(), &s) || uint64_t(s.f_bavail) * s.f_frsize > FREE; }
  void work() {
    pthread_setname_np(pthread_self(), "recorder"); setpriority(PRIO_PROCESS, 0, 5); syscall(SYS_ioprio_set, 1, 0, 2 << 13 | 7);
    int fd = -1; uint32_t no = 0; uint64_t at = 0, zero = 0, when = 0, size = 0, flushed = 0; Bytes vps, sps, pps, data; std::vector<Sample> v; uint64_t first = 0, last = 0;
    auto put = [&](const Bytes &x) { for (size_t i = 0; i < x.size();) { const ssize_t k = ::write(fd, x.data() + i, std::min<size_t>(x.size() - i, 256 << 10)); if (k < 0 && errno == EINTR) continue; if (k <= 0) return false; i += size_t(k); size += uint64_t(k); }
      // Out of the memory again as soon as it is on the card: the goggles have little of it
      #ifdef SYNC_FILE_RANGE_WRITE
      if (flushed) sync_file_range(fd, off64_t(flushed - 1), off64_t(at - flushed + 1), SYNC_FILE_RANGE_WAIT_BEFORE | SYNC_FILE_RANGE_WRITE | SYNC_FILE_RANGE_WAIT_AFTER); posix_fadvise(fd, 0, off_t(at), POSIX_FADV_DONTNEED); sync_file_range(fd, off64_t(at), off64_t(size - at), SYNC_FILE_RANGE_WRITE); flushed = at + 1; at = size;
      #endif
      bytes = size; return true; };
    auto flush = [&](uint64_t next) { if (v.empty()) return true; const uint64_t d = next > last ? std::min<uint64_t>(next - last, 500000) : 10000; v.back().len = uint32_t(d * SCALE / 1000000); Bytes p = part(++no, when, v, data.size()); p.insert(p.end(), data.begin(), data.end()); for (auto &s : v) when += s.len; v.clear(); data.clear(); return put(p); };
    auto close_ = [&](uint64_t next) { if (fd < 0) return; flush(next); ::fsync(fd); ::close(fd); fd = -1; if (!no) ::unlink(name.c_str()); else std::printf("recording: %s, %.1f MB, %llu pictures left out\n", name.c_str(), double(size) / 1e6, (unsigned long long)left_out.load()); };
    for (;;) { Pic p; bool stop; { std::unique_lock<std::mutex> l(m); cv.wait(l, [&] { return end || !on || !q.empty(); }); stop = q.empty(); if (!stop) { p = std::move(q.front()); q.pop_front(); have -= p.a.size(); } }
      if (stop) { close_(last + 10000); if (state > 0) state = 0; return; }
      if (fd < 0) { if (!p.key) continue; vps.clear(); sps.clear(); pps.clear(); for (auto &n : nals(p.a)) { if (n.type() == 32) vps.assign(n.p, n.p + n.n); if (n.type() == 33) sps.assign(n.p, n.p + n.n); if (n.type() == 34) pps.assign(n.p, n.p + n.n); } Bytes h; if (vps.empty() || sps.empty() || pps.empty() || !head(vps, sps, pps, h)) continue;
        fd = room() ? fresh() : -4; if (fd < 0) { const int e = fd == -1 ? -3 : fd; if (e != told) { told = e; std::printf("recording: failed: %s\n", e == -2 ? plugged() ? "no SD card: a PC has it while the USB cable is plugged in" : "no SD card" : e == -4 ? "the SD card is full" : std::strerror(errno)); if (e == -2) places(); } std::lock_guard<std::mutex> l(m); on = false; q.clear(); have = 0; state = e; return; }
        no = 0; at = size = flushed = when = 0; zero = p.at; first = p.at; if (!put(h)) goto broken; begun = us(); told = 0; state = 1; std::printf("recording: %s\n", name.c_str()); }
      { if (!v.empty()) { const uint64_t d = p.at > last ? std::min<uint64_t>(p.at - last, 500000) : 1000; v.back().len = uint32_t(d * SCALE / 1000000); }
        if (!v.empty() && (p.at - first > 1000000 || data.size() > (1u << 20))) { if (!flush(p.at)) goto broken; first = p.at; if (size > FILE_MOST && p.key) { close_(p.at); std::lock_guard<std::mutex> l(m); have += p.a.size(); q.push_front(std::move(p)); continue; } if (no % 16 == 0 && !room()) { close_(p.at); std::puts("recording: the SD card is full"); std::lock_guard<std::mutex> l(m); on = false; q.clear(); have = 0; state = -4; return; } }
        const size_t was = data.size(); for (auto &n : nals(p.a)) { for (int i = 0; i < 4; i++) data.push_back(uint8_t(n.n >> (24 - 8 * i))); data.insert(data.end(), n.p, n.p + n.n); } v.push_back({uint32_t(data.size() - was), 900, p.key}); last = p.at; pics++; (void)zero; continue; }
     broken: std::printf("recording: failed: %s\n", std::strerror(errno)); ::close(fd); std::lock_guard<std::mutex> l(m); on = false; q.clear(); have = 0; state = -3; return; }
  }
  static void places() { for (const char *f : {"/proc/self/mounts", "/proc/1/mounts"}) if (FILE *q = std::fopen(f, "r")) { char l[400]; int n = 0; while (std::fgets(l, sizeof l, q)) if (std::strstr(l, "media_rw") || std::strstr(l, "sdcard")) { std::printf("recording: %s: %s", f, l); n++; } if (!n) std::printf("recording: %s: no card\n", f); std::fclose(q); } }
public:
  // Is a PC at the USB socket? The goggles hand their SD card to it then, as they do without us.
  static bool plugged() { bool on = false; if (DIR *d = opendir("/sys/class/udc")) { while (dirent *e = readdir(d)) if (e->d_name[0] != '.') if (FILE *f = std::fopen((std::string("/sys/class/udc/") + e->d_name + "/state").c_str(), "r")) { char t[32] = ""; if (std::fgets(t, sizeof t, f) && !std::strncmp(t, "configured", 10)) on = true; std::fclose(f); } closedir(d); } return on; }
  explicit Recorder(const char *card) : dir(card ? card : "") {}
  ~Recorder() { stop(); }
  Recorder(const Recorder &) = delete;
  // state: 1 it records, 2 it waits for a whole picture, 0 off, -2 no card, -3 the card does not take it, -4 full
  int now() const { return state; } double seconds() const { return state == 1 ? double(us() - begun) / 1e6 : 0; }
  // Neither of these two waits for the card. start: false while the recording before is still being finished.
  bool start() { if (busy) return false; if (th.joinable()) th.join(); if (dir.empty()) { state = -2; return true; } std::lock_guard<std::mutex> l(m); on = true; end = false; wait_key = true; left_out = 0; pics = 0; state = 2; busy = true; th = std::thread([this] { work(); busy = false; }); return true; }
  void off() { { std::lock_guard<std::mutex> l(m); on = false; end = true; } cv.notify_all(); }
  void stop() { off(); if (th.joinable()) th.join(); if (state > 0) state = 0; }
  // From the thread that has the pictures. Never waits: whoever has the lock only moves a buffer.
  void picture(const Bytes &a, bool key) { if (state <= 0) return; std::lock_guard<std::mutex> l(m); if (!on) return; if (wait_key && !key) { left_out += state == 1; return; } if (have + a.size() > MOST) { wait_key = true; left_out++; return; } wait_key = false; have += a.size(); q.push_back({a, key, us()}); cv.notify_one(); }
};
