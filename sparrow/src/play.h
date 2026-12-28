// SPDX-License-Identifier: GPL-2.0-only
// The video as one clean stream: whole pictures only, lost rows copied from the picture before (hevc_fill.h), and a grey first picture,
// because the VTX refreshes its picture bit by bit and never sends one that a decoder can start with.
#pragma once
#include <atomic>
#include <functional>
#include "../third_party/hevc_fill.h"
namespace avrx {
// The VTX sends its VPS, SPS and PPS only when its stream starts. These are the WS V2 1S's for 1280x720 (from AVATAR-OPENRX's stream/assets/burst.tab).
inline constexpr uint8_t SETS[] = {0x00,0x00,0x00,0x01,0x40,0x01,0x0c,0x01,0xff,0xff,0x01,0x60,0x00,0x00,0x03,0x00,0x00,0x03,0x00,0x00,0x03,0x00,0x00,0x03,0x00,0x96,0xac,0x0c,0x00,0x00,0x03,0x00,0x04,0x00,0x00,0x03,0x00,0xf1,0xa0,0x00,0x00,0x00,0x01,0x42,0x01,0x01,0x01,0x60,0x00,0x00,0x03,0x00,0x00,0x03,0x00,0x00,0x03,0x00,0x00,0x03,0x00,0x96,0xa0,0x02,0x80,0x80,0x2d,0x16,0x5a,0xe4,0x93,0x26,0xb9,0x67,0x35,0x01,0x01,0x01,0x04,0x00,0x00,0x03,0x00,0x28,0x00,0x00,0x09,0x60,0x20,0x00,0x00,0x00,0x01,0x44,0x01,0xe0,0x7e,0xb0,0x26,0x40};
// A grey 1280x720 picture (CRA) with the number poc, for these parameter sets: the largest blocks, planar, no residual.
inline Bytes grey_picture(int poc) {
  BitW w; w.u(1, 1); w.u(0, 1); w.ue(0); w.ue(2); w.u(uint32_t(poc & 255), 8); w.u(0, 1); w.u(0, 1); w.ue(0); w.ue(0);        // first slice, I, POC, an empty reference set of its own
  w.u(0, 1); w.u(0, 2); w.ue(0); w.u(0, 1); w.u(1, 1); while (w.n & 7) w.u(0, 1);                                            // no temporal MVs, no SAO, QP 26, no filter across
  Cabac c(w); auto split = Cabac::init(139, 26), mpm = Cabac::init(184, 26), chroma = Cabac::init(63, 26), cb = Cabac::init(94, 26); decltype(split) luma[2] = {Cabac::init(111, 26), Cabac::init(141, 26)};
  auto cu = [&](bool big) { c.enc(split, 0); c.enc(mpm, 1); c.bypass(0); c.enc(chroma, 0); c.enc(cb, 0); c.enc(cb, 0); for (int k = 0; k < (big ? 4 : 1); k++) c.enc(luma[!big], 0); };
  for (int i = 0; i < 240; i++) { if (i < 220) cu(true); else for (int k = 0; k < 4; k++) cu(false); c.term(i == 239); }     // the last row is 16 lines high
  while (w.n & 7) w.u(0, 1);
  Bytes o{0, 0, 0, 1, 21 << 1, 1}; int z = 0; for (uint8_t b : w.b) { if (z >= 2 && b <= 3) { o.push_back(3); z = 0; } o.push_back(b); z = b ? 0 : z + 1; } return o;
}
inline int poc_of(const Bytes &a) {                                            // of an access unit's first slice, -1: none
  for (size_t i = 0; i + 8 < a.size(); i++) if (!a[i] && !a[i + 1] && a[i + 2] == 1) { const int t = a[i + 3] >> 1 & 63; if (t > 21) continue; BitR r{&a[i + 5], a.size() - i - 5}; if (!r.u(1)) return -1; if (t >= 16) r.u(1); r.ue(); r.ue(); const int p = int(r.u(8)); return r.bad ? -1 : p; } return -1;
}
// Records go in, in the order of their numbers; access units come out, the first one a key picture.
class CleanStream {
public:
  explicit CleanStream(std::function<void(const Bytes &, bool key)> o) : out_(std::move(o)) { fix_.out = [this](const Bytes &a) { unit(a); }; }
  CleanStream(const CleanStream &) = delete;
  void record(int seq, const Bytes &d) { if (!begun_) { begun_ = true; fix_.push(0, (seq + 255) & 255, Bytes(SETS, SETS + sizeof SETS)); } fix_.push(0, seq, d); }
  void restart() { again_ = true; }                     // something else was shown in between: the next picture has to be one to start with. From any thread
  void flush() { fix_.flush(); }
  const StreamFixer &stats() const { return fix_; }
private:
  static bool own_key(const Bytes &a) { for (size_t i = 0; i + 3 < a.size(); i++) if (!a[i] && !a[i + 1] && a[i + 2] == 1) { const int t = a[i + 3] >> 1 & 63; if (t < 32) return t == 19 || t == 20; } return false; }
  void unit(const Bytes &a) { if (again_.exchange(false)) started_ = false; if (own_key(a)) { started_ = true; out_(a, true); return; } if (!started_) { const int p = poc_of(a); if (p < 0) return; started_ = true; Bytes k(SETS, SETS + sizeof SETS); const Bytes g = grey_picture(p + 255); k.insert(k.end(), g.begin(), g.end()); out_(k, true); } out_(a, false); }
  StreamFixer fix_; std::function<void(const Bytes &, bool)> out_; bool begun_ = false, started_ = false; std::atomic<bool> again_{false};
};
} // namespace avrx
