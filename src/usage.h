// SPDX-License-Identifier: GPL-2.0-only
// Who used the processor between two moments: every program, and our own threads. Only reads /proc, twice.
#pragma once
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>
class Usage {
  struct One { std::string name; unsigned long long t, s; }; std::map<std::string, One> a; unsigned long long total = 0, idle = 0;
  static bool stat_of(const std::string &f, One &o) { FILE *p = std::fopen(f.c_str(), "r"); if (!p) return false; char b[1024]; const size_t n = std::fread(b, 1, sizeof b - 1, p); std::fclose(p); b[n] = 0; char *l = std::strchr(b, '('), *r = std::strrchr(b, ')'); unsigned long long u, s; if (!l || !r || std::sscanf(r + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &u, &s) != 2) return false; o = {std::string(l + 1, r), u + s, s}; return true; }
  static void each(const char *dir, const std::string &tag, std::map<std::string, One> &m) { DIR *d = opendir(dir); if (!d) return; while (dirent *e = readdir(d)) { if (e->d_name[0] < '0' || e->d_name[0] > '9') continue; One o; if (stat_of(std::string(dir) + "/" + e->d_name + "/stat", o)) m[tag + e->d_name] = o; } closedir(d); }
  static void all_(unsigned long long &t, unsigned long long &i) { t = i = 0; FILE *f = std::fopen("/proc/stat", "r"); if (!f) return; unsigned long long v[8] = {}; if (std::fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7) == 8) { for (auto x : v) t += x; i = v[3] + v[4]; } std::fclose(f); }
  static std::map<std::string, One> look() { std::map<std::string, One> m; each("/proc", "", m); each("/proc/self/task", "our thread ", m); for (auto &x : std::map<std::string, One>(m)) if (x.second.name == "kooka-rx") each(("/proc/" + x.first + "/task").c_str(), "rx thread ", m); return m; }
  static std::string word(const char *f) { char w[64] = ""; if (FILE *p = std::fopen(f, "r")) { if (std::fscanf(p, "%63s", w) != 1) w[0] = 0; std::fclose(p); } return w; }
public:
  bool begun = false;
  void begin() { a = look(); all_(total, idle); begun = true; }
  void say(double secs) { if (!begun) return; const auto b = look(); unsigned long long t, i; all_(t, i); if (t <= total) return; const double one = double(t - total) / std::max(1L, sysconf(_SC_NPROCESSORS_ONLN));      // ticks a core had
    std::vector<std::pair<double, std::string>> v; for (auto &x : b) { const auto o = a.find(x.first); const double k = double(x.second.t - (o == a.end() ? 0 : std::min(o->second.t, x.second.t))) / one * 100; if (k >= .5) v.push_back({k, !x.first.rfind("rx t", 0) ? "  thread of kooka-rx, " + std::to_string(int(100 * double(x.second.s - (o == a.end() ? 0 : std::min(o->second.s, x.second.s))) / std::max(1., double(x.second.t - (o == a.end() ? 0 : o->second.t))))) + " % of it in the kernel" : x.first.rfind("our", 0) ? x.second.name : "  thread of kooka-core live: " + (x.second.name == "kooka-core" ? "takes the samples" : x.second.name)}); }
    std::sort(v.rbegin(), v.rend()); std::printf("processor       over %.0f s, 100 is one of its cores: idle %.0f\n", secs, double(i - idle) / one * 100); for (size_t k = 0; k < v.size() && k < 26; k++) std::printf("                %5.1f %s\n", v[k].first, v[k].second.c_str());
    for (int c = 0; c < 8; c++) { const std::string d = "/sys/devices/system/cpu/cpu" + std::to_string(c) + "/cpufreq/"; const auto n = word((d + "scaling_cur_freq").c_str()); if (!n.empty()) std::printf("clock           core %d: %s kHz now, %s allowed, %s possible, %s\n", c, n.c_str(), word((d + "scaling_max_freq").c_str()).c_str(), word((d + "cpuinfo_max_freq").c_str()).c_str(), word((d + "scaling_governor").c_str()).c_str()); }
    for (int z = 0; z < 12; z++) { const std::string d = "/sys/class/thermal/thermal_zone" + std::to_string(z) + "/"; const auto t_ = word((d + "temp").c_str()); if (!t_.empty()) std::printf("temperature     %s: %s\n", word((d + "type").c_str()).c_str(), t_.c_str()); } }
};
