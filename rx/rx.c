// SPDX-License-Identifier: AGPL-3.0-or-later
// kooka-rx: the samples of the G3's own radio, without a screen and without an end. A program of its own next to kooka-core: it uses OpenOFDM's radio code (open_ofdm/, unchanged, AGPL) and hands the
// frames on through a pipe. It only receives. The radio's receive hook is OpenOFDM's own file, as that mod installs it, and lives in the radio's RAM: `stock`, or a restart, brings the goggles' firmware back.
//   kooka-rx MHZ GAIN PIPE SECONDS STOPFILE      frames as in an .iqp file, until the time is over, the stop file is there, the reader is gone or SIGTERM
//   KOOKA_RING=FILE: the samples go straight into the reader's memory (live.h, Ring), and only the headers through the pipe. KOOKA_GAIN_FIXED=1: the sensitivity stays at GAIN.
//   kooka-rx stock                               gives the radio back
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include "load.h"
#include "radio.h"
#include "level.h"
static volatile int stop;
static void on_sig(int s) { (void)s; stop = 1; }
uint64_t now_us(void);
static const char *stopfile;
static void look(void) { if (stopfile && access(stopfile, F_OK) == 0) stop = 1; }
// Whole pieces only. A reader that is slow makes this wait; the radio's thread goes on filling its buffer meanwhile.
static int put(int fd, const uint8_t *p, size_t n) { while (n) { const ssize_t k = write(fd, p, n); if (k > 0) { p += k; n -= (size_t)k; } else if (k < 0 && errno == EINTR) { if (stop) return -1; } else return -1; } return 0; }

// The reader's ring: RING_N samples of 6 + 6 bits, two in three bytes, then a page with our place in it. The places are counted as the reader counts them.
#define RING_N (1u << 23)
#define RING_B (RING_N / 2 * 3)
static struct { uint8_t *p; uint64_t *at; uint64_t w; } G;
static void ring_open(const char *file) {
    struct stat st; const int fd = open(file, O_RDWR | O_CLOEXEC); if (fd < 0) return;
    if (!fstat(fd, &st) && st.st_size == RING_B + 4096) { void *m = mmap(NULL, RING_B + 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (m != MAP_FAILED) { G.p = m; G.at = (uint64_t *)(G.p + RING_B); } }
    close(fd); }
static void ring_put(const uint8_t *b, uint32_t samples) {      // even; NULL: silence
    const uint64_t end = G.w + samples; __atomic_store_n(G.at, end, __ATOMIC_RELEASE);      // first: from here on the oldest are being written over
    while (samples) { const uint32_t o = (uint32_t)(G.w & (RING_N - 1)), n = samples < RING_N - o ? samples : RING_N - o; if (b) { memcpy(G.p + o / 2 * 3, b, n / 2 * 3); b += n / 2 * 3; } else memset(G.p + o / 2 * 3, 0, n / 2 * 3); G.w += n; samples -= n; } }

int main(int c, char **v) {
    if (c == 2 && !strcmp(v[1], "stock")) return radio_stock(1) == 0 ? 0 : 1;
    if (c != 6) { fprintf(stderr, "kooka-rx MHZ GAIN PIPE SECONDS STOPFILE\n"); return 2; }
    const int mhz = atoi(v[1]), gain = atoi(v[2]); const uint64_t most = (uint64_t)(atof(v[4]) * 1e6); const char *hook = getenv("KOOKA_HOOK"); if (!hook) hook = "/vendor/tinkerglass/current/mods/open_ofdm/assets/radio_hook.bin"; stopfile = v[5];
    if (mhz < 5470 || mhz > 5969 || gain < RADIO_GAIN_MIN || gain > RADIO_GAIN_MAX || !most || most > 100000000000u) { fprintf(stderr, "kooka-rx: numbers out of range\n"); return 2; }
    struct sigaction a; memset(&a, 0, sizeof a); a.sa_handler = on_sig; sigaction(SIGTERM, &a, NULL); sigaction(SIGINT, &a, NULL); signal(SIGHUP, SIG_IGN); signal(SIGPIPE, SIG_IGN); setvbuf(stderr, NULL, _IOLBF, 0); { struct sched_param sp; memset(&sp, 0, sizeof sp); sp.sched_priority = 6; if (sched_setscheduler(0, SCHED_FIFO | SCHED_RESET_ON_FORK, &sp)) (void)!nice(-15); }      // below the radio's own thread, above every decoder
    if (access(hook, R_OK)) { fprintf(stderr, "failed: OpenOFDM's radio file is missing\n"); return 1; }
    const int out = open(v[3], O_WRONLY); if (out < 0) { fprintf(stderr, "failed: nobody takes the samples\n"); return 1; }
    (void)fcntl(out, F_SETPIPE_SZ, 1 << 20); int r = 1, loaded = -1; if (getenv("KOOKA_RING")) ring_open(getenv("KOOKA_RING"));
    for (int t = 1; t <= 3 && !stop && loaded < 0; t++) { look(); if (stop) break; loaded = radio_load(hook, &stop); if (loaded < 0) fprintf(stderr, "kooka-rx: the radio did not start, try %d of 3\n", t); }
    if (loaded < 0) { fprintf(stderr, "failed: %s\n", stop ? "stopped" : "the radio did not start"); goto back; }
    if (radio_park(8000, &stop) < 0 || radio_open() < 0) { fprintf(stderr, "failed: the radio did not answer\n"); goto back; }
    radio_gain(gain);
    if (radio_tune(mhz) < 0 || radio_start(RADIO_ALL, RADIO_FLAGS_OFDM27_CP | IQP_F_FOUR | IQP_F_ANT_SLOW) < 0) { fprintf(stderr, "failed: the radio did not take the channel\n"); radio_close(); goto back; }
    { radio_frame_t *f = NULL; radio_stats_t st, was; memset(&was, 0, sizeof was); for (int i = 0; i < 12 && !stop && !f; i++) { f = radio_next(250); look(); }
      if (!f) { fprintf(stderr, "failed: %s\n", stop ? "stopped" : "the radio sends nothing"); radio_close(); goto back; }
      if ((f->u.h.fmt & 15u) != 9u) G.p = NULL;
      fprintf(stderr, "kooka-rx: receiving at %d MHz, gain %d, format %u%s\n", mhz, gain, f->u.h.fmt & 15u, G.p ? ", straight into the reader's memory" : ""); level_t lv; level_init(&lv, gain); const int fixed = getenv("KOOKA_GAIN_FIXED") != NULL; struct iqp_frame_hdr two[2]; int nt = 0;
      const uint64_t t0 = now_us(); uint64_t said = t0, bytes = 0, looked = t0; int silent = 0, now = gain; uint32_t peak = 0, clip = 0, worst = 0, slow[3] = {0, 0, 0}; uint64_t u; r = 0;
#define TIMED(i, what) do { u = now_us(); what; u = now_us() - u; if (u > slow[i]) slow[i] = (uint32_t)u; } while (0)
      while (!stop) {
        if (f) { const uint32_t n = (uint32_t)sizeof(struct iqp_frame_hdr) + (uint32_t)iqp_payload_bytes(f->u.h.fmt, f->u.h.n), late = (uint32_t)(now_us() - f->t_us); silent = 0; if (late > worst) worst = late; if (f->u.h.peak > peak) peak = f->u.h.peak; clip += f->u.h.peak > 1700u;
          const int g = fixed ? gain : level_frame(&lv, f->u.h.peak); int bad;
          if (G.p) { const uint32_t lost = f->u.h.lost, k = lost + (lost & 1u); if (k && k <= RING_N / 2) ring_put(NULL, k); ring_put(f->u.bytes + sizeof(struct iqp_frame_hdr), f->u.h.n & ~1u); two[nt] = f->u.h; two[nt].fmt |= 0x80u; { const int gf = f->gain >= RADIO_GAIN_MIN && f->gain <= RADIO_GAIN_MAX ? f->gain : now; two[nt].seq = (uint16_t)(0x4000 | (gf + 64)); }      /* for the reader: the gain that this frame was received with */
            bad = 0; if (++nt == 2) { nt = 0; TIMED(0, bad = put(out, (const uint8_t *)two, sizeof two)); } }
          else bad = put(out, f->u.bytes, n);
          if (g != now) { TIMED(1, radio_gain(g)); now = g; }
          if (bad) { if (!stop) fprintf(stderr, "kooka-rx: the reader is gone\n"); break; } bytes += n; radio_done(); }
        else { radio_stats(&st); if (st.failed || ++silent > 20) { fprintf(stderr, "failed: the radio stopped sending\n"); r = 1; break; } }
        const uint64_t t = now_us(); if (t - looked > 100000u) { looked = t; look(); if (t - t0 > most) break; }
        if (t - said > 2000000u) { radio_stats(&st); fprintf(stderr, "kooka-rx: %.1f MB/s, peak %u, middle %d, gain %d, %u loud, overruns %u, restarts %u, lost in the radio %llu, waited %.1f ms at worst (pipe %.1f, gain %.1f, log %.1f)\n", (double)bytes / (double)(t - said), peak, lv.mid, now, clip, st.overruns - was.overruns, st.restarts, (unsigned long long)st.ring_lost, worst / 1e3, slow[0] / 1e3, slow[1] / 1e3, slow[2] / 1e3); slow[0] = slow[1] = slow[2] = 0; { const uint64_t e = now_us() - t; slow[2] = (uint32_t)e; } was = st; said = t; bytes = 0; peak = clip = worst = 0; }
        f = radio_next(100);
      }
      radio_close(); }
back:
    close(out);                                      // every way out gives the radio back
    if (radio_stock(1) < 0) { fprintf(stderr, "radio: NOT back to normal, restart the goggles\n"); return 3; }
    fprintf(stderr, "radio: back to normal\n"); return r;
}
