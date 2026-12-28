// SPDX-License-Identifier: GPL-2.0-only
// Is the craft armed? Three can say so: the flight controller's own status, which the VTX passes on (MSP 101 or 150, the first mode flag is ARM); the VTX's status; and the words on the flight controller's screen.
// Any of them can begin it. The flight controller's word ends it, and so do DISARMED or the statistics on its screen. When nothing has come for half a minute, the craft counts as not armed.
#pragma once
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
class Armed {
  std::vector<uint8_t> b; uint64_t any = 0; bool msp = false, vtx = false, osd = false, msp_ever = false, vtx_ever = false, osd_ever = false; std::map<int, unsigned> seen; const char *who_ = ""; uint32_t flags = 0, stops = 0; int told = 0;
  static uint8_t crc(uint8_t c, uint8_t x) { c ^= x; for (int i = 0; i < 8; i++) c = uint8_t(c & 128 ? c << 1 ^ 0xd5 : c << 1); return c; }
  // Why it would not arm: Betaflight's list, for the log
  static std::string why(uint32_t v) { static const char *const N[] = {"no gyro", "failsafe", "no radio link", "switch was on", "failsafe switch", "runaway", "crash", "throttle up", "not level", "just started", "no prearm", "load", "calibrating", "command line", "OSD menu", "bst", "configurator connected", "paralyze", "no GPS", "rescue switch", "dshot telemetry", "restart needed", "dshot", "accelerometer not calibrated", "motor protocol", "arm switch is on"};
    std::string o; for (int i = 0; i < 32; i++) if (v >> i & 1) { if (!o.empty()) o += ", "; o += i < int(sizeof N / sizeof *N) ? N[i] : "other"; } return o; }
  void state(const uint8_t *p, size_t n) {
    const uint32_t f = uint32_t(p[6] | p[7] << 8 | p[8] << 16) | uint32_t(p[9]) << 24; uint32_t s = 0; if (n > 16) { const size_t k = 16 + (p[15] & 15); if (k + 4 < n) s = uint32_t(p[k + 1] | p[k + 2] << 8 | p[k + 3] << 16) | uint32_t(p[k + 4]) << 24; }
    if (msp && !(f & 1)) osd = false; msp = f & 1; if ((!msp_ever || f != flags || s != stops) && told < 60) { told++; std::printf("the flight controller: %s, modes %08x%s%s\n", msp ? "armed" : "not armed", f, s ? ", would not arm: " : "", why(s).c_str()); } msp_ever = true; flags = f; stops = s; }
public:
  // The bytes that the VTX passes on from the flight controller: frames cut anywhere. now: us
  void bytes(const uint8_t *d, size_t n, uint64_t now) {
    any = now; b.insert(b.end(), d, d + n); size_t i = 0; while (i < b.size()) { const uint8_t *q = &b[i]; const size_t e = b.size() - i; if (q[0] != '$') { i++; continue; } if (e < 3) break;
      const bool v2 = q[1] == 'X'; if ((!v2 && q[1] != 'M') || (q[2] != '>' && q[2] != '<')) { i++; continue; } const size_t h = v2 ? 8 : 5; if (e < h) break; const size_t len = v2 ? size_t(q[6] | q[7] << 8) : q[3]; if (len > 4096) { i++; continue; } if (e < h + len + 1) break;
      uint8_t c = 0; for (size_t k = 3; k < h + len; k++) c = v2 ? crc(c, q[k]) : uint8_t(c ^ q[k]); if (c != q[h + len]) { i++; continue; }
      const int id = v2 ? q[4] | q[5] << 8 : q[4]; if (seen.size() < 64 || seen.count(id)) seen[id]++; if ((id == 101 || id == 150) && q[2] == '>' && len >= 10) state(q + h, len); i += h + len + 1; }
    b.erase(b.begin(), b.begin() + long(i)); if (b.size() > 8192) b.clear(); }
  void status(bool on, uint64_t now) { any = now; vtx = on; vtx_ever |= on; }
  // As avrx::Osd::screen() gives it: version, columns, rows, cells
  void screen(const std::vector<uint16_t> &v, uint64_t now) {
    if (v.size() < 3) return;
    any = now; const size_t w = v[1]; if (!w) return;
    for (size_t r = 0; 3 + (r + 1) * w <= v.size(); r++) { std::string t; for (size_t k = 0; k < w; k++) { const unsigned c = v[3 + r * w + k] & 0xff; t += c >= 'A' && c <= 'Z' ? char(c) : ' '; }
      for (size_t at = t.find("ARMED"); at != std::string::npos; at = t.find("ARMED", at + 5)) { const char a = at ? t[at - 1] : ' ', z = at + 5 < t.size() ? t[at + 5] : ' '; if (z != ' ') continue; if (a == ' ') { osd = osd_ever = true; } else if (at >= 3 && !t.compare(at - 3, 3, "DIS")) osd = false; } if (t.find(" STATS ") != std::string::npos) osd = false; } }
  bool now(uint64_t t) {
    if (!any || t - any > 30000000) { osd = msp = vtx = false; who_ = "nothing heard"; return false; }
    const bool on = msp || vtx || osd; if (on) who_ = msp ? "flight controller" : vtx ? "VTX" : "OSD"; return on; }
  const char *who() const { return who_; }
  void say() const { std::printf("armed           told by:%s%s%s%s; the flight controller's messages:", msp_ever ? flags & 1 ? " flight controller (armed at the end)" : " flight controller" : "", vtx_ever ? " VTX" : "", osd_ever ? " OSD" : "", msp_ever || vtx_ever || osd_ever ? "" : " nobody"); for (auto &[k, n] : seen) std::printf(" %d x%u", k, n); std::puts(""); }
};
