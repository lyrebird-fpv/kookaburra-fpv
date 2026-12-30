// SPDX-License-Identifier: GPL-2.0-only
// When samples were missing or came late: what the goggles did in that moment. Counters of the kernel, once a second, and again when it happens.
#pragma once
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <dirent.h>
#include <map>
#include <thread>
#include <vector>
// Who writes to the storage: every freeze that nobody asked for came together with waiting for it. All programs' counters every 5 s, and right after a freeze: what each has written meanwhile.
class Writers {
  struct Had { unsigned long long w = 0; std::string name; }; std::map<int, Had> had; std::atomic<bool> end{false}, ask{false}; std::atomic<double> at{0}; std::thread th;
  void look(bool say) { std::map<int, Had> now; std::vector<std::pair<unsigned long long, std::string>> top; DIR *d = opendir("/proc"); if (!d) return;
    while (dirent *e = readdir(d)) { const int p = std::atoi(e->d_name); if (p <= 0) continue; const std::string b = "/proc/" + std::to_string(p) + "/"; Had h; if (FILE *f = std::fopen((b + "io").c_str(), "r")) { char l[96]; while (std::fgets(l, sizeof l, f)) if (std::sscanf(l, "write_bytes: %llu", &h.w) == 1) break; std::fclose(f); } if (!h.w) continue;
      const auto i = had.find(p); if (i != had.end()) h.name = i->second.name; if (h.name.empty()) if (FILE *f = std::fopen((b + "comm").c_str(), "r")) { char n[32] = ""; if (std::fscanf(f, "%31[^\n]", n) == 1) h.name = n; std::fclose(f); }
      const unsigned long long was = i == had.end() ? 0 : i->second.w; if (h.w > was) top.push_back({h.w - was, h.name}); now[p] = h; }
    closedir(d); if (say && !had.empty()) { std::sort(top.rbegin(), top.rend()); std::string s; for (size_t i = 0; i < top.size() && i < 6; i++) s += (i ? ", " : "") + top[i].second + " " + std::to_string(top[i].first / 1024) + " KB"; std::printf("hiccup at %.1f s: written to the storage in the 5 s around it: %s\n", at.load(), s.empty() ? "nothing" : s.c_str()); } had = std::move(now); }
public:
  Writers() { if (std::getenv("KOOKA_HEAT")) th = std::thread([this] { look(false); int n = 0; while (!end) { std::this_thread::sleep_for(std::chrono::milliseconds(100)); if (ask.exchange(false)) { look(true); n = 0; } else if (++n >= 50) { look(false); n = 0; } } }); }
  ~Writers() { end = true; if (th.joinable()) th.join(); }
  void say(double t) { at = t; ask = true; }
};
class Stall {
  Writers who;
  static constexpr const char *K[] = {"pgmajfault", "pgpgin", "pgpgout", "allocstall_normal", "allocstall_movable", "allocstall_dma32", "compact_stall", "kswapd_steal", "pgsteal_kswapd", "pgsteal_direct"}; static constexpr int N = 10;
  static constexpr const char *C[] = {"user", "nice", "system", "idle", "waiting for storage", "irq", "softirq"};
  struct Now { unsigned long long v[N] = {}, c[7] = {}; } a; int said = 0;
  static Now look() { Now n; if (FILE *f = std::fopen("/proc/vmstat", "r")) { char w[64]; unsigned long long x; while (std::fscanf(f, "%63s %llu", w, &x) == 2) for (int i = 0; i < N; i++) if (!std::strcmp(w, K[i])) n.v[i] = x; std::fclose(f); }
    if (FILE *f = std::fopen("/proc/stat", "r")) { if (std::fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu", n.c, n.c + 1, n.c + 2, n.c + 3, n.c + 4, n.c + 5, n.c + 6) != 7) n.c[0] = 0; std::fclose(f); } return n; }
public:
  void tick() { a = look(); }
  void say(double at, double pause, double lost) { if (++said > 40) return; who.say(at); const Now b = look(); std::printf("hiccup at %.1f s: ", at); if (pause > 0) std::printf("nothing came for %.0f ms", pause); else std::printf("%.0f ms of samples lost", lost);
    std::printf("; since the last second:"); for (int i = 0; i < 7; i++) if (b.c[i] > a.c[i]) std::printf(" %s %llu", C[i], b.c[i] - a.c[i]); for (int i = 0; i < N; i++) if (b.v[i] > a.v[i]) std::printf(" %s %llu", K[i], b.v[i] - a.v[i]); std::puts(""); }
};
