// SPDX-License-Identifier: GPL-2.0-only
// The menu over the picture: the joystick pressed opens it. While our picture is there the goggles' own menu gets no buttons (tinkerglass's core.display sees to that); we only read them. BACK is not ours: it ends the picture.
#pragma once
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <mutex>
#include <poll.h>
#include <string>
#include <sys/ioctl.h>
#include <thread>
#include <vector>
#include "osd.h"
class Menu {
public:
  static constexpr int LINES = 11; struct Item { const char *name; std::vector<std::string> show; std::vector<int> value; int at, set; };      // set: the one that counts now, -1 not known
private:
  enum { POWER, BYPASS, OURS, READOUT, OSD, REC, KEPT, DATA, CLOSE, COUNT }; std::vector<Item> it; std::mutex m; bool open = false, sure = false, usable = false, warm = false, low = false, armed = false; int row = 0; uint64_t touched = 0; std::string note, ask; int asked = 0, waiting = -1; uint64_t since = 0; std::string file, forget; std::thread th;      // forget: the file that says, delete what is saved when this session ends
  std::atomic<bool> end{false};
  static uint64_t ms() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec) * 1000 + uint64_t(t.tv_nsec) / 1000000; }
  static int device(const char *want) { for (int n = 0; n < 12; n++) { const int fd = ::open(("/dev/input/event" + std::to_string(n)).c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK); if (fd < 0) continue; char b[64] = ""; if (ioctl(fd, EVIOCGNAME(sizeof b), b) > 0) { b[63] = 0; if (!std::strcmp(b, want)) return fd; } ::close(fd); } return -1; }
  void keep() { if (file.empty()) return; if (FILE *f = std::fopen((file + ".new").c_str(), "w")) { std::fprintf(f, "goggles=%d\nreadout=%d\nosd=%d\nrec=%d\ntxp=%d\nbypass=%d\n", val(OURS), val(READOUT), val(OSD), val(REC) == 2 ? 2 : 0, val(POWER), val(BYPASS)); std::fclose(f); std::rename((file + ".new").c_str(), file.c_str()); } }
  int val(int i) const { return it[size_t(i)].set < 0 ? -1 : it[size_t(i)].value[size_t(it[size_t(i)].set)]; }
  void choose(int i, int v) { for (size_t k = 0; k < it[size_t(i)].value.size(); k++) if (it[size_t(i)].value[k] == v) it[size_t(i)].at = it[size_t(i)].set = int(k); }
  void ok() {      // under m
    Item &i = it[size_t(row)]; if (row == CLOSE) { open = false; return; } if (waiting >= 0) { note = "WAIT"; return; }
    const int v = i.value[size_t(i.at)]; const bool hot = (row == POWER && v > 10) || (row == BYPASS && v == 1);
    if ((row == POWER || row == BYPASS) && armed) { note = "NOT WHILE THE CRAFT IS ARMED"; return; }
    if (hot && warm) { note = "VTX TOO HOT NOW. LET IT COOL FIRST"; return; }
    if (row == DATA && v && !forget.empty() && !sure) { sure = true; note = "VTX, SETTINGS AND LOGS GO. OK AGAIN"; return; }
    if (hot && !sure) { sure = true; note = low ? "BATTERY LOW: VTX MAY RESTART. OK AGAIN" : "THE VTX GETS HOTTER. FAN ON? OK AGAIN"; return; } sure = false;
    if (row == KEPT) { note = "CHANGE THIS ON THE TINKERGLASS PAGE"; return; }
    if (row == DATA) { if (forget.empty()) { i.at = i.set; note = "USE STOP AND REMOVE IN THE HELPER"; return; } if (!v) { ::unlink(forget.c_str()); i.set = 0; note = "NOTHING IS DELETED"; return; }
      const int fd = ::open(forget.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600); if (fd < 0) { note = "THAT DID NOT WORK"; return; } ::close(fd); i.set = 1; std::printf("menu: the saved data goes at the end\n"); note = "DELETED WHEN YOU PRESS BACK"; return; }
    if (row == POWER || row == BYPASS) { ask = (row == POWER ? "txp:" : "bypass:") + std::to_string(v); asked++; waiting = row; since = ms(); note = "SENDING TO THE VTX"; return; }
    i.set = i.at; keep(); note = row == OURS ? "USED WHEN YOU OPEN KOOKABURRA NEXT" : row == REC && v == 2 ? "RECORDS EVERY TIME FROM NOW ON" : ""; }
public:
  // now: ms
  void key(int code) {      // the joystick reports both axes the other way round: pushed up it says KEY_DOWN
    std::lock_guard<std::mutex> l(m); const uint64_t t = ms(); touched = t; if (!open) { if (code == KEY_ENTER && usable) { open = true; sure = false; row = 0; note.clear(); } return; }
    Item &i = it[size_t(row)]; const int n = int(i.value.size()); if (code != KEY_ENTER) { sure = false; if (waiting < 0) note.clear(); }
    if (code == KEY_ENTER) ok(); else if (code == KEY_DOWN || code == KEY_UP) { i.at = std::max(0, i.set); row = (row + (code == KEY_DOWN ? COUNT - 1 : 1)) % COUNT; } else if (row == KEPT) return; else if (n && code == KEY_RIGHT) i.at = std::max(0, i.at - 1); else if (n && code == KEY_LEFT) i.at = std::min(n - 1, i.at + 1); }
  Menu(const char *f, bool readout, bool osd, int ours) : file(f ? f : "") {
    it = {{"VTX POWER", {"25 mW", "200 mW", "350 mW", "500 mW", "700 mW"}, {10, 19, 21, 23, 24}, 0, -1}, {"POWER BYPASS", {"OFF", "ON"}, {0, 1}, 0, -1}, {"GOGGLE POWER", {"5 LOW", "10", "15", "20 HIGH"}, {5, 10, 15, 20}, 0, 0}, {"SIGNAL READOUT", {"OFF", "ON"}, {0, 1}, 0, 0}, {"BETAFLIGHT OSD", {"OFF", "ON"}, {0, 1}, 0, 0}, {"RECORD TO SD CARD", {"OFF", "ON", "ALWAYS"}, {0, 1, 2}, 0, 0}, {"KEPT AFTER RESTART", {"NO", "YES"}, {0, 1}, 0, -1}, {"SAVED DATA", {"KEEP", "DELETE ON EXIT"}, {0, 1}, 0, 0}, {"CLOSE", {}, {}, 0, 0}};
    if (const char *k = std::getenv("KOOKA_KEPT"); k && *k) choose(KEPT, *k == '1'); if (const char *k = std::getenv("KOOKA_FORGET")) forget = k;
    choose(READOUT, readout); choose(OSD, osd); choose(OURS, ours); if (FILE *q = file.empty() ? nullptr : std::fopen(file.c_str(), "r")) { char b[64]; int v; while (std::fgets(b, sizeof b, q)) { if (std::sscanf(b, "readout=%d", &v) == 1) choose(READOUT, v); else if (std::sscanf(b, "osd=%d", &v) == 1) choose(OSD, v); else if (std::sscanf(b, "rec=%d", &v) == 1) choose(REC, v == 2 ? 2 : 0); else if (std::sscanf(b, "txp=%d", &v) == 1) choose(POWER, v); else if (std::sscanf(b, "bypass=%d", &v) == 1) choose(BYPASS, v); } std::fclose(q); }
    if (file.empty()) return; const char *test = std::getenv("KOOKA_KEYS"); th = std::thread([this, test] { pthread_setname_np(pthread_self(), "menu keys"); pollfd p[2] = {{test ? ::open(test, O_RDWR | O_NONBLOCK) : device("gpio_keys"), POLLIN, 0}, {test ? -1 : device("omc_keys"), POLLIN, 0}};
      while (!end) { if (::poll(p, 2, 200) <= 0) continue; for (auto &q : p) if (q.fd >= 0 && (q.revents & POLLIN)) { input_event e; while (::read(q.fd, &e, sizeof e) == ssize_t(sizeof e)) if (e.type == EV_KEY && e.value == 1 && (e.code == KEY_ENTER || e.code == KEY_UP || e.code == KEY_DOWN || e.code == KEY_LEFT || e.code == KEY_RIGHT)) key(e.code); } else if (q.revents) { ::close(q.fd); q.fd = -1; } }
      for (auto &q : p) if (q.fd >= 0) ::close(q.fd); }); }
  ~Menu() { end = true; if (th.joinable()) th.join(); }
  Menu(const Menu &) = delete;
  bool readout() { std::lock_guard<std::mutex> l(m); return val(READOUT) != 0; } bool osd() { std::lock_guard<std::mutex> l(m); return val(OSD) != 0; }
  int record() { std::lock_guard<std::mutex> l(m); return val(REC); } void record_off(const char *why) { std::lock_guard<std::mutex> l(m); it[REC].set = it[REC].at = 0; note = why; }      // the card does not take it
  // A command that is wanted: its number (0 none yet) and name.
  int wanted(std::string &w) { std::lock_guard<std::mutex> l(m); w = ask; return waiting >= 0 ? asked : 0; }
  void answered() { std::lock_guard<std::mutex> l(m); if (waiting < 0) return; Item &i = it[size_t(waiting)]; i.set = i.at; for (size_t k = 0; k < i.value.size(); k++) if (ask.substr(ask.find(':') + 1) == std::to_string(i.value[k])) i.set = int(k); note = waiting == POWER ? "THE VTX TOOK " + i.show[size_t(i.set)] : std::string("POWER BYPASS IS ") + i.show[size_t(i.set)]; std::printf("menu: %s: the VTX answered after %.1f s\n", ask.c_str(), double(ms() - since) / 1e3); waiting = -1; keep(); }
  // can: is the picture there, and drawn by the add-on? Without it nobody would see what he does. linked: is there a VTX? hot: 80 degrees or more: then its power is not raised. weak: its battery is low; arm: the craft is armed: then its power is left alone
  void draw(Readout::Line *out, bool can, bool linked, bool hot, bool weak, bool arm) {
    std::lock_guard<std::mutex> l(m); const uint64_t t = ms(); usable = can; warm = hot; low = weak; armed = arm; if (!can || t - touched > 20000) open = false;
    if (waiting >= 0 && (t - since > 25000 || !linked)) { std::printf("menu: %s: no answer\n", ask.c_str()); note = linked ? "THE VTX DID NOT ANSWER" : "NO VTX. NOTHING CHANGED"; waiting = -1; }
    if (!open) return; out[0].set("KOOKABURRA", 0);
    for (int i = 0; i < COUNT; i++) { const Item &x = it[size_t(i)]; std::string s = x.name; if (!x.show.empty()) { const bool here = i == row && i != KEPT; const int k = here ? x.at : x.set; s += "  "; s += here ? "< " : ""; s += k < 0 ? "NOT KNOWN" : x.show[size_t(k)]; if (here && x.at != x.set) s += " ?"; if (here) s += " >"; } out[1 + i].set(s.c_str(), i == row ? 1 : 0); }
    out[1 + COUNT].set(note.c_str(), sure ? 2 : 0); }
};
