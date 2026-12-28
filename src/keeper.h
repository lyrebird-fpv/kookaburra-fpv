// SPDX-License-Identifier: GPL-2.0-only
// The flight log: one short line a second, for the case that the goggles lose their power and everything in memory with it. Written to the storage every 10 seconds in one piece of less than a kilobyte,
// by a thread that only runs when nothing else wants to, and without asking for it to be there at once: so nobody waits for the storage.
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <fcntl.h>
#include <mutex>
#include <pthread.h>
#include <sched.h>
#include <string>
#include <thread>
#include <unistd.h>
class Keeper {
  std::string text; std::mutex m; std::condition_variable cv; bool end = false; std::thread th; size_t all = 0;
  static constexpr size_t MOST = 1u << 20, HELD = 1u << 16;
public:
  explicit Keeper(const char *file) { if (!file || !*file) return; const int fd = ::open(file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644); if (fd < 0) return;
    th = std::thread([this, fd] { pthread_setname_np(pthread_self(), "flight log"); sched_param sp{}; pthread_setschedparam(pthread_self(), SCHED_IDLE, &sp);
      for (bool last = false; !last;) { std::string t; { std::unique_lock<std::mutex> l(m); cv.wait_for(l, std::chrono::seconds(10), [&] { return end; }); last = end; t.swap(text); } if (!t.empty() && all < MOST) { const ssize_t k = ::write(fd, t.data(), t.size()); if (k > 0) all += size_t(k); } } ::close(fd); }); }
  ~Keeper() { { std::lock_guard<std::mutex> l(m); end = true; } cv.notify_all(); if (th.joinable()) th.join(); }
  Keeper(const Keeper &) = delete;
  void say(const std::string &s) { if (!th.joinable()) return; std::lock_guard<std::mutex> l(m); if (text.size() < HELD) text += s + "\n"; }
};
