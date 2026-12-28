// SPDX-License-Identifier: GPL-2.0-only
// When samples were missing or came late: what the goggles did in that moment. Counters of the kernel, once a second, and again when it happens.
#pragma once
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
class Stall {
  static constexpr const char *K[] = {"pgmajfault", "pgpgin", "pgpgout", "allocstall_normal", "allocstall_movable", "allocstall_dma32", "compact_stall", "kswapd_steal", "pgsteal_kswapd", "pgsteal_direct"}; static constexpr int N = 10;
  static constexpr const char *C[] = {"user", "nice", "system", "idle", "waiting for storage", "irq", "softirq"};
  struct Now { unsigned long long v[N] = {}, c[7] = {}; } a; int said = 0;
  static Now look() { Now n; if (FILE *f = std::fopen("/proc/vmstat", "r")) { char w[64]; unsigned long long x; while (std::fscanf(f, "%63s %llu", w, &x) == 2) for (int i = 0; i < N; i++) if (!std::strcmp(w, K[i])) n.v[i] = x; std::fclose(f); }
    if (FILE *f = std::fopen("/proc/stat", "r")) { if (std::fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu", n.c, n.c + 1, n.c + 2, n.c + 3, n.c + 4, n.c + 5, n.c + 6) != 7) n.c[0] = 0; std::fclose(f); } return n; }
public:
  void tick() { a = look(); }
  void say(double at, double pause, double lost) { if (++said > 40) return; const Now b = look(); std::printf("hiccup at %.1f s: ", at); if (pause > 0) std::printf("nothing came for %.0f ms", pause); else std::printf("%.0f ms of samples lost", lost);
    std::printf("; since the last second:"); for (int i = 0; i < 7; i++) if (b.c[i] > a.c[i]) std::printf(" %s %llu", C[i], b.c[i] - a.c[i]); for (int i = 0; i < N; i++) if (b.v[i] > a.v[i]) std::printf(" %s %llu", K[i], b.v[i] - a.v[i]); std::puts(""); }
};
