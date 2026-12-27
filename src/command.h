// SPDX-License-Identifier: GPL-2.0-only
// Settings of the VTX, as AVATAR-OPENRF's engine.cpp sends them (docs/PORTING.md, part 6): a command is cut into pieces of 10 bytes, each an element of one of our calls, in every third place of the 32, over and over until the VTX answers.
// The VTX keeps a setting for good and does not check it. So only what is on this list goes out.
#pragma once
#include <string>
#include <vector>
#include "../third_party/beacongen.h"
namespace command {
using Bytes = std::vector<uint8_t>;
struct Cmd { Bytes body, answer; };      // answer: is part of the message that comes back
inline Bytes inner(int type, const Bytes &pl) { Bytes p{0xff, 0x5a, 0, uint8_t(type), 0, 0, uint8_t(pl.size()), 0, 0, 0}; unsigned h = 0, s = 0; for (uint8_t b : p) h += b; for (uint8_t b : pl) s += b; p.push_back(uint8_t(h)); p.push_back(uint8_t(s)); p.push_back(uint8_t(s >> 8)); p.insert(p.end(), pl.begin(), pl.end()); return p; }
// txp:N, power, N + 4 = dBm; bypass:1 full power before arming as well, bypass:0 low power until then ("standby")
inline bool make(const std::string &name, Cmd &c) {
  Bytes req, ans; for (int v : {10, 19, 21, 23, 24}) if (name == "txp:" + std::to_string(v)) { req = inner(4, {0x35, uint8_t(v), 0}); ans = inner(4, {0x35, 0}); }
  for (int v : {0, 1}) if (name == "bypass:" + std::to_string(v)) { req = inner(4, {0x61, uint8_t(v)}); ans = inner(4, {0x61, 0}); }
  if (req.empty()) return false; c.body = {0x20, 13}; c.body.insert(c.body.end(), req.begin(), req.end()); c.answer = ans; return true; }
// The 32 calls of a connected link, p, with the command in them. Empty: no such command.
inline std::vector<avrx::BeaconMessage> calls(const avrx::BeaconPlan &p, const std::string &name) {
  Cmd c; if (!make(name, c)) return {}; const size_t n = c.body.size(); Bytes u{0xff, 0x5a, 0x0f, uint8_t(n), uint8_t(n >> 8)}; unsigned h = 0, s = 0; for (uint8_t x : u) h += x; u.push_back(uint8_t(h)); for (uint8_t x : c.body) s += x; u.insert(u.end(), c.body.begin(), c.body.end()); u.push_back(uint8_t(s)); u.push_back(uint8_t(s >> 8));
  std::vector<avrx::BeaconMessage> o; for (int i = 0; i < 32; i++) { Bytes e; const size_t q = size_t(i / 3) * 10; if (i % 3 == 0 && q < u.size()) { const size_t m = std::min<size_t>(10, u.size() - q); e.push_back(uint8_t(m << 2)); e.insert(e.end(), u.begin() + long(q), u.begin() + long(q + m)); } o.push_back(avrx::beacon_message(p, avrx::BeaconKind::Connected, i, 100, e)); }
  return o; }
}  // namespace command
