// SPDX-License-Identifier: AGPL-3.0-or-later
// sparrow-rx: the G3's main radio both ways. It loads the radio's programs (fw/) into the radio's own memory, hands the samples on to kooka-core and, if asked to, sends our calls at 4 dBm at most.
// Everything is gone from the radio with `stock`, a restart, or when this ends in any way that lets it tidy up.
//   sparrow-rx MHZ GAIN PIPE SECONDS STOPFILE     receives. SPARROW_CALLS=FILE (kooka-core sparrow-calls): sends as well; without it the radio gets the program that cannot transmit
//   sparrow-rx audit                              the protections and the calibration, amplifier off throughout
//   sparrow-rx dry FILE                           the calls' whole way and timing for 10 s with the transmitter left out, the two watchdogs, and the protection against heat
//   sparrow-rx stock                              gives the radio back
// SPARROW_FW: where the programs are. KOOKA_RING: kooka-core's memory for the samples. SPARROW_LINK, SPARROW_STATE: as kooka-core and the goggles' script know them. SPARROW_DUMP: a file for 40 ms of samples. SPARROW_IDLE: seconds without a VTX, then the end
#define _GNU_SOURCE
#define __ANDROID__ 1                                         // the loader is written for Android's library; shim/ has the two calls that it needs
#include "s2_loader.c"
#undef __ANDROID__
#include <sys/mman.h>
#include <sys/stat.h>
#include <math.h>
#include <pthread.h>
#include <sys/wait.h>
#include <sched.h>
#include <signal.h>
#include <sys/resource.h>
#include "ar8030_tx.h"
#include "fpvos_tx_cal.h"
#include "sparrow.h"
#include "level.h"
#include "offset.h"
#if defined(__aarch64__)
#include <arm_neon.h>
#endif
volatile sig_atomic_t g_stop; static volatile int stop; static const char *stopfile;
static void on_sig(int s) { (void)s; stop = 1; g_stop = 1; }
static uint64_t now_us(void) { return mono_us(); }
static volatile int minded; /* mind() looks for the stop file: that is on the storage, and the thread that takes the samples must not wait for it */
static int asked(void) { if (stopfile && access(stopfile, F_OK) == 0) stop = 1; return stop; }
#define SAY(...) fprintf(stderr, __VA_ARGS__)
#define LO_KHZ(mhz) ((uint32_t)(mhz) * 1000u + 500u)          // the goggles' own radio program tunes half a megahertz above the channel; so do we, and kooka-core knows it

/* ---- what fpvos's calibration wants from its caller ---- */
static const char *fw_dir(void) { const char *d = getenv("SPARROW_FW"); return d ? d : "fw"; }
static uint8_t *fw(const char *name, size_t most, size_t *n) { char p[300]; snprintf(p, sizeof p, "%s/%s", fw_dir(), name); uint8_t *b = slurp_file(p, most, n); if (!b) SAY("failed: %s is missing\n", name); return b; }
uint8_t *fpvos_load_ap_image(size_t *n) { return fw("ap.bin", TG_S2DSP_AP_STANDALONE_MAX, n); }
uint8_t *fpvos_load_l1c_image(size_t *n) { return fw("l1c-tx.bin", 65536u, n); }
#ifdef SPARROW_TESTS
#define testenv getenv
#else
#define testenv(x) ((const char *)NULL)      // what is on the goggles knows no way around a check
#endif
static double slow(void) { const char *s = testenv("SPARROW_SLOW"); return s ? atof(s) : 1; }      // tests: the simulated radio is so many times slower
static int no_load(void) { return testenv("SPARROW_NOLOAD") != NULL; }      // tests: the radio is a simulation that runs already
static int touched;
int fpvos_radio_load(const s2_load_plan *p, const volatile sig_atomic_t *s) { (void)s; touched = 1; return no_load() ? 0 : s2_radio_load_volatile(p, &stop); }
int fpvos_radio_stock(void) { if (no_load() || !touched) return 0; for (int i = 0; i < 3; i++) if (s2_radio_stock(1) == 0) { touched = 0; return 0; } return -1; }
static int load(int tx) {
    size_t an = 0, ln = 0; uint8_t *a = fpvos_load_ap_image(&an), *l = tx ? fpvos_load_l1c_image(&ln) : fw("l1c-rx.bin", 65536u, &ln); if (!a || !l) return -1;
    const s2_load_plan p = { .ap = a, .ap_len = an, .l1c = l, .l1c_len = ln }; int r = -1;
    for (int t = 1; t <= 3 && r < 0 && !asked(); t++) { r = fpvos_radio_load(&p, NULL); if (r < 0) SAY("sparrow-rx: the radio did not start, try %d of 3\n", t); }
    free(a); free(l); return r; }
static int tune(int mhz, int gain) { uint32_t o[8] = {0}, n = 0, st = 1; const int r = bridge_xfer_ex(65u, LO_KHZ(mhz), (uint32_t)gain & 0xffffu, NULL, 0, o, sizeof o, &n, &st, 5000);
    SAY("radio: %u kHz, rate %u, four antennas %u, ring %u, clock %u, filters %u (%d %u %u)\n", o[2], o[3], o[4], o[5], o[6], o[7], r, o[0], o[1]); return r == 0 && st == 0 && o[3] == 2u && o[4] == 1u && o[2] == LO_KHZ(mhz) ? 0 : -1; }

/* ---- the calls: made by kooka-core, sets of 32 in a file: search and connected for every VTX that is known, one for any VTX in bind mode ---- */
#define MOST_SETS 32
static struct { const int16_t *set[MOST_SETS]; int sets; } W;
/* Puts a file's sets behind those that are there already. How many, or -1 */
static int calls_open(const char *f) {
    const int fd = open(f, O_RDONLY | O_CLOEXEC); struct stat st; const size_t one = 32u * SPARROW_TX_BYTES; if (fd < 0 || fstat(fd, &st) || (size_t)st.st_size < 16u + one || ((size_t)st.st_size - 16u) % one) { SAY("failed: the calls are missing\n"); if (fd >= 0) close(fd); return -1; }
    const int n = (int)(((size_t)st.st_size - 16u) / one); const uint32_t *h = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE | MAP_POPULATE, fd, 0); close(fd); if (h == MAP_FAILED || h[0] != 0x4c4c4143u || h[1] != (uint32_t)n || h[2] != 32u || h[3] != SPARROW_TX_SAMPLES || W.sets + n > MOST_SETS) { SAY("failed: the calls are not as expected\n"); return -1; }
    const int16_t *iq = (const int16_t *)(h + 4);
    for (int i = 0; i < 32 * n; i++) { const int16_t *p = iq + (size_t)i * 2u * SPARROW_TX_SAMPLES; double e = 0; int pk = 0; for (uint32_t k = 0; k < 2u * SPARROW_TX_SAMPLES; k++) { e += (double)p[k] * p[k]; if (abs(p[k]) > pk) pk = abs(p[k]); } const double rms = sqrt(e / SPARROW_TX_SAMPLES); if ((rms > SPARROW_RMS_MAX || rms < 300 || pk > SPARROW_PEAK_MAX) && !testenv("SPARROW_TEST_LOUD"))      // (the radio looks for itself: ap_sparrow.c)
        { SAY("failed: call %d has the wrong strength (%.0f, peak %d)\n", i, rms, pk); return -1; } }
    for (int i = 0; i < n; i++) W.set[W.sets + i] = iq + (size_t)i * 32u * 2u * SPARROW_TX_SAMPLES; __atomic_thread_fence(__ATOMIC_RELEASE); W.sets += n; return n; }

/* The goggles' own processor, on the same board: its sensors go on measuring while the radio's do not. The middle one of them, or -1 */
static int board_c(void) { const char *root = testenv("SPARROW_ROOT"); char p[300], b[32]; int t[8], n = 0; for (int i = -1; i < 8; i++) { if (i < 0) snprintf(p, sizeof p, "%s" TG_PATH_SOC_MONITOR "/start", root ? root : ""); else snprintf(p, sizeof p, "%s" TG_PATH_SOC_MONITOR "/temp%d", root ? root : "", i);
        const int f = open(p, O_RDONLY | O_CLOEXEC); if (f < 0) break; const ssize_t k = read(f, b, sizeof b - 1); close(f); if (k <= 0) break; b[k] = 0; const int x = atoi(b); if (i < 0) { if (!x) return -1; continue; } int j = n++; while (j && t[j - 1] > x) { t[j] = t[j - 1]; j--; } t[j] = x; }
    return n ? (t[n / 2] + 500) / 1000 : -1; }
/* The temperatures. The bridge measures them itself (ap_sparrow.c) and writes them down with a number that counts up; the radio core lets no call go without new ones.
 * Before anything they have to be there, new each time, below the limits and like each other, five times in a row; and they have to agree with what the radio's normal program left in the memory when it ended, a few seconds ago. */
#define LEFT_PA0  0x6100053cu           // where the normal program leaves them: right for one version of it only, which sparrow.sh looks at
#define LEFT_CHIP 0x610006d4u
typedef struct { int p0, p1; double chip; uint32_t count, raw[3], fails; int ok; } heat_t;
static heat_t heat_get(void) { heat_t h; memset(&h, 0, sizeof h); uint32_t w[10]; if (s2_bridge_read_shm(SPARROW_HEAT, (uint8_t *)w, sizeof w, 1000) != 0) return h; h.p0 = (int)w[SPT_PA0]; h.p1 = (int)w[SPT_PA1]; h.chip = .1 * (int)w[SPT_CHIP]; h.count = w[SPT_COUNT]; for (int i = 0; i < 3; i++) h.raw[i] = w[SPT_RAW0 + i]; h.fails = w[SPT_FAILS]; h.ok = h.count && w[SPT_CHECK] == sparrow_heat_check(w); return h; }
static int temps_ok(void) { int row = 0; uint32_t was = 0; heat_t h; for (int i = 0; i < 80 && row < 5 && !asked(); i++) { if (i) usleep((useconds_t)(60000 * slow())); h = heat_get(); if (!h.ok || h.count == was) continue; was = h.count;
        const int ok = h.p0 > 5 && h.p0 < FPVOS_TX_TEMP_PA_THROTTLE_C && h.p1 > 5 && h.p1 < FPVOS_TX_TEMP_PA_THROTTLE_C && h.chip > 5 && h.chip < .1 * FPVOS_TX_TEMP_DIE_THROTTLE_D && abs(h.p0 - h.p1) <= 15 && fabs(h.chip - h.p0) <= 35; row = ok ? row + 1 : 0; }
    h = heat_get(); if (row < 5) { SAY("temperatures: amplifiers %d and %d C, chip %.1f C, measured %u times, %u without a result: %s\n", h.p0, h.p1, h.chip, h.count, h.fails, h.count ? "too hot, or not to be believed" : "nothing is measured"); return 0; }
    int16_t a[4] = {0}, d[2] = {0}; const int got = s2_bridge_read_shm(LEFT_PA0, (uint8_t *)a, 8, 1000) == 0 && s2_bridge_read_shm(LEFT_CHIP, (uint8_t *)d, 4, 1000) == 0; const double c = .1 * d[0]; static int agreed; /* what the normal program left is as old as the load: after minutes of calls the amplifiers are warmer than that, and a new start of the stream has to go by the live readings alone (they were looked at above) */
    if (agreed) return 1; const int fits = got && abs(h.p0 - a[0]) <= 6 && abs(h.p1 - a[2]) <= 6 && fabs(h.chip - c) <= 6;
    static int said; if (!said || !fits) { said = 1; SAY("temperatures: amplifiers %d and %d C, chip %.1f C; the normal program had %d and %d C, chip %.1f C: %s\n", h.p0, h.p1, h.chip, a[0], a[2], c, fits ? "fits" : "does not fit"); } agreed = fits; return fits; }

/* ---- readying the transmitter. Whatever is not as it should be ends it ---- */
#define TX_ANT 2u
static void tlm_say(const char *w, const struct fpvos_l1c_tx_tlm *t) { char r[128]; fpvos_tx_fmt_reject(t->reject_mask, r, sizeof r);
    SAY("%s: limit %+.1f dBm, asked for %+.1f, set to %+.1f dBm (gain step %u, 0x%02x, 0x%02x), amplifiers %d and %d C, chip %.1f C, tables %u, %s\n", w, .5 * (int8_t)(t->solved_word1 & 255), .5 * FPVOS_TX_MAX_CAP_HDB, .5 * (int8_t)(t->solved_word1 >> 8 & 255), t->solved_word0 & 255, t->solved_word0 >> 8 & 255, t->solved_word0 >> 16 & 255, (int8_t)(t->temps_word & 255), (int8_t)(t->temps_word >> 8 & 255), .1 * (int16_t)(t->temps_word >> 16), t->valid_mask, r); }
static int tx_tables(void) { if (!temps_ok()) { SAY("failed: the temperatures could not be read, or it is too hot, so nothing was sent\n"); return -1; } char cc[4] = {0}; const uint32_t reg = s2_detect_region_block(cc); struct fpvos_l1c_tx_tlm t; memset(&t, 0, sizeof t);
    if (s2_bridge_tx_pwr_init(reg, FPVOS_TX_MAX_CAP_HDB, &t, 3000) != 0 || t.valid_mask != 7u || t.user_cap_hdb > FPVOS_TX_MAX_CAP_HDB) { SAY("failed: the goggles' own calibration tables could not be used (%u, temperatures %u), so nothing was sent\n", t.valid_mask, t.temp_flags); return -1; } SAY("transmitter: region %u (%s)\n", reg, cc); return 0; }
static int tx_power(void) { if (!temps_ok()) { SAY("failed: the temperatures could not be read, or it is too hot, so nothing was sent\n"); return -1; } struct fpvos_l1c_tx_tlm t; memset(&t, 0, sizeof t); const int r = s2_bridge_tx_pwr_set(0u, TX_ANT, 2u, 0u, 0u, (int8_t)FPVOS_TX_MAX_CAP_HDB, 2u, 0, &t, 3000); tlm_say("transmitter", &t);
    if (r != 0 || t.reject_mask || (int8_t)(t.solved_word1 >> 8 & 255) > FPVOS_TX_MAX_CAP_HDB) { SAY("failed: the power could not be set safely, so nothing was sent\n"); return -1; } return 0; }
static int tx_cal(void) { s2_rx_stats st; fpvos_tx_cal_result r; memset(&r, 0, sizeof r); if (s2_bridge_tune_5g(5805u, 0x104u, &st, 5000) != 0) return -1; const int k = fpvos_tx_cal_run(2u, 0, 0, &r); SAY("transmitter: calibrated inside the chip, amplifier off: image %.1f to %.1f dB, carrier %.1f to %.1f dB (%d)\n", r.irr_before_db, r.irr_after_db, r.lo_before_dbc, r.lo_after_dbc, k); return k == 0 && r.irr_after_db > 30 ? 0 : -1; }
static int tx_config(int live) {
    s2_sched_cfg c; memset(&c, 0, sizeof c); c.period_q8 = SPARROW_PERIOD_Q8; c.lat_total = TG_S2DSP_L1C_LITE_RFC_LATENCY_TICKS + AR8030_S2_PRE_SLOT_ADVANCE; c.burst_ticks = ar8030_s2_txdfe_burst_ticks(SPARROW_TX_SAMPLES); c.slot_addr[0] = S2_TX_SLOT0; c.slot_addr[1] = S2_TX_SLOT1; c.slot_nsamp[0] = c.slot_nsamp[1] = SPARROW_TX_SAMPLES;
    if (c.burst_ticks > FPVOS_L1C_MAX_BURST_TICKS) return -1; static const uint32_t spi[2] = { 0x0780u, 0x7c00u }, desc[7] = { 0x383c0028u, 0x27u, 0x90000000u, 0xau, 0x10000000u, 1u, 1u }; ar8030_s2_rfc_tx_prog p; uint32_t d[2][AR8030_S2_TXDFE_DESC_WORDS];
    if (live) { const ar8030_s2_rfc_tx_fe_opts fe = { .fem_bank1_en = 1u, .fem_bank1_tx = 0x57u, .fem_bank1_rx = 0x4bu, .fem_bank2_en = 1u, .fem_bank2_tx = 1u, .fem_bank2_rx = 2u, .rx_off = 1u, .rx_mute = 1u };      // as fpvos has it on these goggles
        if (ar8030_s2_build_rfc_tx_prog_ex(AR8030_S2_TX_5G_SPI_PORT, 1u, 0u, 0x20u, c.burst_ticks, &fe, &p) || ar8030_s2_build_txdfe_desc(S2_TX_SLOT0, SPARROW_TX_SAMPLES, 0x50u, d[0]) || ar8030_s2_build_txdfe_desc(S2_TX_SLOT1, SPARROW_TX_SAMPLES, 0x51u, d[1]) ||
            ar8030_s2_txdfe_rate(d[0], 15.36e6) || ar8030_s2_txdfe_rate(d[1], 15.36e6)) return -1;      // the converter runs at 247 MHz, not at 245.76: without this a call goes out 0.5 % too fast, which no receiver can follow
        c.flags = S2_SCHED_F_LIVE | S2_SCHED_F_WAIT; c.spi_words = p.spi_words; c.spi_cnt = p.spi_count; c.desc_words = p.desc_words; c.desc_cnt = p.desc_count; c.txdfe[0] = d[0]; c.txdfe[1] = d[1]; }
    else { c.spi_words = spi; c.spi_cnt = 2; c.desc_words = desc; c.desc_cnt = 7; }
    s2_sched_tlm t; if (s2_bridge_sched_config(&c, &t, 3000) != 0) { SAY("failed: the radio did not take the calls' timing\n"); return -1; } SAY("transmitter: %s, one call of %.2f ms every %.3f ms\n", live ? "ready" : "practice, the transmitter is left out", c.burst_ticks / 122880., SPARROW_PERIOD_Q8 / 256. / 122880.); return 0; }

/* ---- the stream ---- */
#define RING_N (1u << 22)
static struct { int16_t *p; uint64_t *at; uint64_t w; } G; static int out = -1;
static int ring_open(const char *f) { struct stat st; const int fd = open(f, O_RDWR | O_CLOEXEC); if (fd < 0) return -1; int ok = -1; if (!fstat(fd, &st) && (size_t)st.st_size == RING_N * 4u + 4096u) { void *m = mmap(NULL, RING_N * 4u + 4096u, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (m != MAP_FAILED) { G.p = m; G.at = (uint64_t *)((uint8_t *)m + RING_N * 4u); ok = 0; } } close(fd); return ok; }
struct frame { uint16_t m0, m1, seq; uint8_t fmt, sh; uint16_t n, peak, lost0, lost1; };
static void ring_quiet(uint64_t n) { while (n) { const uint32_t o = (uint32_t)(G.w & (RING_N - 1u)), k = n < RING_N - o ? (uint32_t)n : RING_N - o; if (G.p) memset(G.p + 2u * o, 0, k * 4u); G.w += k; n -= k; } }

static struct { _Atomic int set; /* -1 silent, 0 search, 1 connected */ _Atomic uint32_t fires, blocks, off; _Atomic int gain, board, hot, linked; _Atomic int live, over; const char *link, *state; double idle; } C;
static struct { uint32_t h[SPARROW_HEAD_WORDS]; } last;
struct out_pk { uint32_t head[4]; const uint8_t *data; uint32_t len; };
static struct out_pk oq[32]; static int on_, oh; static void push(uint32_t op, uint32_t a0, uint32_t a1, const void *d, uint32_t n) { if (on_ == 32) return; struct out_pk *p = &oq[(oh + on_++) % 32]; p->head[0] = SPARROW_PK_MAGIC; p->head[1] = op; p->head[2] = a0; p->head[3] = a1; p->data = d; p->len = n; }
static const char *why_text(uint32_t w) { static const char *const t[7] = { "", "the amplifier was still on after a call", "half an hour of calls is over", "the power was above the limit", "this radio program cannot transmit", "a program that does not belong to a call would have switched the amplifier on", "the temperatures were not measured any more" }; return w < 7 ? t[w] : "?"; }
/* The practice run's second half: does the radio core end the calls when it gets too hot, and when nobody measures? Tried by lowering its limit below what it is now, and by telling the bridge to stop measuring. The transmitter is left out */
static struct { int at, lim; uint64_t t, moved; uint32_t fires; } X;
static int heat_try(uint64_t t, const uint32_t *h) { /* 1: go on, 2: done, -1: a protection failed */
    const double k = slow(); const int a = (int8_t)(h[SPH_TEMPS] & 255), b = (int8_t)(h[SPH_TEMPS] >> 8 & 255); if (h[SPH_FIRES] != X.fires) { X.fires = h[SPH_FIRES]; X.moved = t; } const double ms = (double)(t - X.t) / 1e3 / k, still = (double)(t - X.moved) / 1e3 / k;
    if (X.at == 0) { if (a < 10 || b < 10) { SAY("failed: there are no temperatures in the practice run\n"); return -1; } X.lim = (a > b ? a : b) - 4; X.at = 1; X.t = t; push(SPARROW_PK_LIMIT, (uint32_t)X.lim, 0, NULL, 0); }
    else if (X.at == 1) { static uint64_t alive; if (t - alive > 20000u) { alive = t; push(SPARROW_PK_ALIVE, 0, 0, NULL, 0); } if (still > 400) { SAY("heat: limit lowered to %d C, amplifiers %d and %d C: the calls ended after %.0f ms, good\n", X.lim, a, b, (double)(X.moved > X.t ? X.moved - X.t : 0) / 1e3 / k); X.at = 2; X.t = t; push(SPARROW_PK_LIMIT, 0, 0, NULL, 0); } else if (ms > 1500) { SAY("failed: the calls did not end when it was too hot\n"); return -1; } }
    else if (X.at == 2) { if (X.moved > X.t) { SAY("heat: the usual limit of %d C again: the calls went on after %.0f ms, good\n", FPVOS_TX_TEMP_PA_CUTOFF_C, ms); X.at = 3; X.t = t; } else if (ms > 1500) { SAY("failed: the calls did not go on after it had cooled down\n"); return -1; } }
    else if (X.at == 3) { if (ms > 700) { X.at = 4; X.t = t; push(SPARROW_PK_BLIND, 0, 0, NULL, 0); } }
    else if (h[SPH_WHY] == 6u) { SAY("heat: no more measuring: the calls ended for good after %.0f ms, good\n", (double)(X.moved > X.t ? X.moved - X.t : 0) / 1e3 / k); X.at = 5; return 2; }
    else if (ms > 2500) { SAY("failed: the calls did not end when nobody measured the temperatures\n"); return -1; }
    return 1; }
/* Reads the radio until it is told to end. calls: send; dry: for so many seconds, with `hush` a silence of ours in the middle. 0: ended as asked, -1 the stream broke, -2 a protection ended it for good */
static int run(int mhz, int gain, uint64_t until, int calls, int hush) {
    (void)mhz; int ei = 0, eo = 0; const int fd = bridge_open(&ei, &eo); if (fd < 0) return -1; struct fpvs_req rq = { FPVS_MAGIC, SPARROW_CMD, 0u, SPARROW_ABI }; struct fpvs_rsp rs; memset(&rs, 0, sizeof rs); int rn = 0;
    if (usb_bulk(fd, eo, &rq, sizeof rq, 1500) != (int)sizeof rq) { close(fd); return -1; } for (int z = 0; z < 4 && (rn = usb_bulk(fd, ei, &rs, sizeof rs, 3000)) == 0; z++) {} if (rn != (int)sizeof rs || rs.magic != FPVS_MAGIC || rs.cmd != SPARROW_CMD || rs.status) { SAY("sparrow-rx: the radio did not begin to stream (%d %x)\n", rn, rs.status); close(fd); return -1; }
    enum { NU = 48, SZ = 32768, NO = 6 }; static uint8_t *ub[NU], *ob; static struct usbdevfs_urb u[NU], o[NO]; int inf = 0, oinf = 0, r = 0, ob_[NO] = {0}; if (!ob) { ob = malloc(NO * (16u + SPARROW_TX_CHUNK)); for (int i = 0; i < NU; i++) ub[i] = malloc(SZ); }
    memset(u, 0, sizeof u); for (int i = 0; i < NU; i++) { u[i].type = USBDEVFS_URB_TYPE_BULK; u[i].endpoint = (unsigned char)ei; u[i].buffer = ub[i]; u[i].buffer_length = SZ; if (ioctl(fd, USBDEVFS_SUBMITURB, &u[i]) < 0) { r = -1; break; } inf++; }
    static uint8_t blk[SPARROW_BLOCK_BYTES]; uint32_t hd[SPARROW_HEAD_WORDS]; size_t fill = 0; level_t lv; level_init(&lv, gain); int now = gain, silent_g = 0; const int fixed = getenv("KOOKA_GAIN_FIXED") != NULL; uint32_t next = 0, first = 0, told = 0, wdog = 0, lost0 = 0, nblk = 0; int prime = 0, going = 0, restarts = 0; uint32_t calm = 0; struct frame two[2]; int nt = 0; push(SPARROW_PK_GAIN, (uint32_t)gain & 0xffffu, 0, NULL, 0); on_ = 1;
    uint32_t pw[4][64]; int np = 0, ant = 0, better = 0, cand = 0; uint64_t t_in = now_us(), said = t_in, ended = 0, looked = 0; const uint64_t t0 = t_in; uint64_t bytes = 0; uint32_t pk = 0, clip = 0; int end_sent = 0; const uint64_t h0 = hush ? t0 + 4000000u : 0; int hushed = 0; uint64_t worst = 0, went = 0;
    int gap = 0; double ice[4]; int ni = 0, ii = 0;      // SPARROW_FREEZE, for the long test: "at-second:milliseconds,...": this program stands still, as it once did by itself
    { const char *q = calls && C.live ? getenv("SPARROW_FREEZE") : NULL; while (q && *q && ni < 4) { char *e; const double a = strtod(q, &e); if (*e != ':') break; const double b = strtod(e + 1, &e); if (a < 0 || b < 1 || b > 200) break; ice[ni++] = a; ice[ni++] = b; q = *e == ',' ? e + 1 : ""; } }
    while (!r && inf > 0) {
        if (ii < ni && C.linked && (double)(now_us() - t0) > ice[ii] * 1e6) { SAY("sparrow-rx: %.1f s: standing still for %.0f ms, on purpose\n", (double)(now_us() - t0) / 1e6, ice[ii + 1]); usleep((useconds_t)(ice[ii + 1] * 1e3 * slow())); ii += 2; }
        const uint64_t t = now_us(); if (worst < t - went && went) worst = t - went; went = t; if (t - looked > 50000u) { looked = t; if (!minded) asked(); }
        if (!ended && (stop || (until && t > until) || C.over)) { ended = t; on_ = 0; push(SPARROW_PK_END, 0, 0, NULL, 0); }
        if (ended && (t - ended > 400000u || (end_sent && !oinf))) break; if ((double)(t - t_in) > 1.5e6 * slow()) { SAY("sparrow-rx: the radio stopped sending\n"); r = -1; break; }
        const int quiet = hush && t > h0 && t < h0 + (uint64_t)(400000 * slow()); if (quiet) hushed = 1;
        while (on_ && oinf < 4 && (!quiet || ended)) { int q = 0; while (q < NO && ob_[q]) q++; if (q == NO) break; struct out_pk *p = &oq[oh]; uint8_t *b = ob + (size_t)q * (16u + SPARROW_TX_CHUNK); memcpy(b, p->head, 16); if (p->len) memcpy(b + 16, p->data, p->len); memset(&o[q], 0, sizeof o[q]); o[q].type = USBDEVFS_URB_TYPE_BULK; o[q].endpoint = (unsigned char)eo; o[q].flags = USBDEVFS_URB_ZERO_PACKET; o[q].buffer = b; o[q].buffer_length = (int)(16u + p->len); if (p->head[1] == SPARROW_PK_END) end_sent = 1; oh = (oh + 1) % 32; on_--; if (ioctl(fd, USBDEVFS_SUBMITURB, &o[q]) < 0) { r = -1; break; } ob_[q] = 1; oinf++; }
        struct pollfd pf = { .fd = fd, .events = POLLOUT }; if (poll(&pf, 1, 2) < 0 && errno != EINTR) { r = -1; break; }
        for (;;) { struct usbdevfs_urb *x = NULL; if (ioctl(fd, USBDEVFS_REAPURBNDELAY, &x) < 0) { if (errno != EAGAIN && errno != EINTR) r = -1; break; }
            if (x >= o && x < o + NO) { oinf--; ob_[x - o] = 0; if (x->status) r = -1; continue; } inf--; if (x->status) { r = -1; break; } t_in = now_us(); const uint8_t *s = x->buffer; size_t n = (size_t)x->actual_length; bytes += n;
            while (n) { const size_t H = sizeof hd; if (fill < H) { const size_t k = n < H - fill ? n : H - fill; memcpy((uint8_t *)hd + fill, s, k); fill += k; s += k; n -= k; if (fill == H && (hd[SPH_MAGIC] != SPARROW_MAGIC || hd[SPH_CHECK] != ~hd[SPH_SEQ])) { SAY("sparrow-rx: the stream is out of step\n"); r = -1; break; } continue; }
                const size_t k = n < H + SPARROW_BLOCK_BYTES - fill ? n : H + SPARROW_BLOCK_BYTES - fill; memcpy(blk + (fill - H), s, k); fill += k; s += k; n -= k; if (fill < H + SPARROW_BLOCK_BYTES) continue; fill = 0;
                /* a whole block */
                const uint32_t lost = nblk ? hd[SPH_LOST] - lost0 : 0; lost0 = hd[SPH_LOST]; memcpy(last.h, hd, sizeof hd); nblk++; C.blocks = nblk; C.fires = hd[SPH_FIRES]; uint32_t peak = 0;
                { const uint64_t lo = (uint64_t)lost * SPARROW_BLOCK; if (G.at) { __atomic_store_n(G.at, G.w + (lo > RING_N ? 0 : lo) + SPARROW_BLOCK, __ATOMIC_RELEASE); if (lo && lo <= RING_N / 2) ring_quiet(lo); }
                  int16_t *d = NULL; const uint32_t oo = (uint32_t)(G.w & (RING_N - 1u)); static int16_t tmp[2u * SPARROW_BLOCK]; if (G.p && oo + SPARROW_BLOCK <= RING_N) d = G.p + 2u * oo; static offset_t of; offset_look(&of, blk, SPARROW_BLOCK); peak = offset_copy(&of, d ? d : tmp, blk, 2u * SPARROW_BLOCK); C.off = (uint32_t)lrint(hypot(of.is[0], of.is[1])); C.gain = now; if (G.p && !d) { const uint32_t a = RING_N - oo; memcpy(G.p + 2u * oo, tmp, a * 4u); memcpy(G.p, tmp + 2u * a, (SPARROW_BLOCK - a) * 4u); } G.w += SPARROW_BLOCK;
                  if (peak > pk) pk = peak; clip += peak > 1700u; const uint32_t l32 = lo > 0xffffffffu ? 0xffffffffu : (uint32_t)lo; two[nt] = (struct frame){ 0x5149, 0x3150, (uint16_t)(0x4000 | (now + 64)), 0x80 | 10, 0, SPARROW_BLOCK, (uint16_t)peak, (uint16_t)l32, (uint16_t)(l32 >> 16) }; if (++nt == 2) { nt = 0; if (out >= 0) { const uint8_t *b = (const uint8_t *)two; size_t m = sizeof two; while (m) { const ssize_t w = write(out, b, m); if (w > 0) { b += w; m -= (size_t)w; } else if (errno != EINTR || stop) { if (!stop) SAY("sparrow-rx: the reader is gone\n"); stop = 1; break; } } } } }
                if (!fixed) { const int g = level_frame(&lv, peak); if (g != now) { SAY("sparrow-rx: %.1f s: gain %d instead of %d, the middle was %d\n", (double)(now_us() - t0) / 1e6, g, now, lv.mid); push(SPARROW_PK_GAIN, (uint32_t)g & 0xffffu, 0, NULL, 0); now = g; } }
                /* the antenna that hears best, by the middle of 64 looks: our own calls are only one seventh of the time */
                for (int a = 0; a < 4; a++) pw[a][np] = hd[SPH_PWR0 + a]; if (++np == 64) { np = 0; uint32_t m[4]; for (int a = 0; a < 4; a++) { for (int i = 1; i < 64; i++) { const uint32_t v = pw[a][i]; int j = i; while (j && pw[a][j - 1] > v) { pw[a][j] = pw[a][j - 1]; j--; } pw[a][j] = v; } m[a] = pw[a][40]; } int b = 0; for (int a = 1; a < 4; a++) if (m[a] > m[b]) b = a; if (b != ant && m[b] > m[ant] / 5u * 8u) { better = b == cand ? better + 1 : 1; cand = b; if (better >= 8) { SAY("sparrow-rx: antenna %d instead of %d (%u, %u)\n", b, ant, m[b], m[ant]); ant = b; better = 0; push(SPARROW_PK_ANT, (uint32_t)b, 0, NULL, 0); } } else better = 0; }
                /* calls */
                if (hush && X.at < 5 && (X.at || (silent_g && going == 2 && t > t0 + (uint64_t)(9e6 * (slow() > 1 ? 1.4 : 1))))) { const int k = heat_try(now_us(), hd); if (k < 0) { r = -2; break; } if (k == 2) { until = 1; break; } }
                if (hd[SPH_WHY] || (calls && hd[SPH_REJECTS] && !hush)) { SAY("failed: the radio's own protection ended the calls: %s (refused %u, %x, amplifiers %d and %d C)\n", hd[SPH_WHY] ? why_text(hd[SPH_WHY]) : hd[SPH_TXREJ] & FPVOS_TX_REJ_THERMAL_TRIP ? "too hot, or a temperature could not be read" : "a call was refused", hd[SPH_REJECTS], hd[SPH_TXREJ], (int8_t)(hd[SPH_TEMPS] & 255), (int8_t)(hd[SPH_TEMPS] >> 8 & 255)); r = -2; break; }
                if (hd[SPH_FAULT] >> 4 || (hd[SPH_FAULT] & 15u) != 1u) { SAY("failed: the radio's program stopped (%x)\n", hd[SPH_FAULT]); r = -1; break; } if (hd[SPH_BADCALL] > told) { SAY("failed: the radio did not accept a call (%u)\n", hd[SPH_BADCALL]); r = -2; break; }
                if (hd[SPH_WDOG] != wdog || (going == 2 && !(hd[SPH_ON] & 1u))) { if (hushed && !silent_g) { silent_g = 1; SAY("sparrow-rx: our silence ended the calls, as it should\n"); } else SAY("sparrow-rx: the calls ended by themselves (watchdog %u, %u), again\n", hd[SPH_WDOG], hd[SPH_ON] >> 8); wdog = hd[SPH_WDOG]; gap = 1; if (hd[SPH_FIRES] > calm + 8000u) restarts = 0; calm = hd[SPH_FIRES]; if (going && ++restarts > 50) { SAY("failed: the calls do not stay on\n"); r = -2; break; } going = 0; prime = 0; }
                const int set = calls ? C.set : -1; if (set < 0) { if (going) { push(SPARROW_PK_STOP, 0, 0, NULL, 0); going = 0; prime = 0; } }
                else if (going == 1 && (hd[SPH_ON] & 1u)) { going = 2; if (gap) { SAY("sparrow-rx: the calls go on %s\n", hd[SPH_ON] & 2u ? "in the rhythm that they had" : "in a new rhythm"); gap = 0; } }
                if (set >= 0 && !quiet && !ended && on_ <= 20) { const uint32_t c = hd[SPH_CONSUME], sl = hd[SPH_SLOTS]; if (!going && !prime) { if ((sl & 15u) != 2u && (sl >> 4 & 15u) != 2u && !(hd[SPH_ON] & 1u)) { next = first = (next + 1u) & ~1u; prime = 2; } }
                    if (prime || (going == 2 && next < c + 2u && next >= c && ((sl >> (4 * (next & 1u))) & 15u) == 0u) || (going == 2 && next < c)) { if (going == 2 && next < c) next = c; static int was_set = -1; if (set != was_set) { SAY("sparrow-rx: calls %s, from call %u on; so far missed %u, late %u\n", prime ? "begin" : "changed while they went on", next, hd[SPH_MISSES], hd[SPH_LATE]); was_set = set; } const uint8_t *q = (const uint8_t *)(W.set[set] + (size_t)(next % 32u) * 2u * SPARROW_TX_SAMPLES); for (uint32_t i = 0; i < 4; i++) push(SPARROW_PK_WRITE, next & 1u, i, q + i * SPARROW_TX_CHUNK, i == 3 ? SPARROW_TX_BYTES - 3u * SPARROW_TX_CHUNK : SPARROW_TX_CHUNK); push(SPARROW_PK_READY, next & 1u, next, NULL, 0); next++;
                        if (prime && !--prime) { push(SPARROW_PK_START, first, 0, NULL, 0); going = 1; } } }
            }
            if (r || ended) continue; x->status = 0; x->actual_length = 0; if (ioctl(fd, USBDEVFS_SUBMITURB, x) < 0) { r = -1; break; } inf++; }
        if (t - said > 2000000u) { char hot[120] = "temperatures not read while it only listens"; if (calls) snprintf(hot, sizeof hot, "amplifiers %d and %d C, chip %.0f C, goggles' processor %d C", (int8_t)(last.h[SPH_TEMPS] & 255), (int8_t)(last.h[SPH_TEMPS] >> 8 & 255), .1 * (int16_t)(last.h[SPH_TEMPS] >> 16), C.board); SAY("sparrow-rx: %.1f MB/s, peak %u, middle %d, gain %d, offset %u taken out, %u loud, antenna %d, lost %u, torn %u, calls %u (missed %u, late %u, finished %u), %s, waited %.1f ms at worst\n", (double)bytes / (double)(t - said), pk, lv.mid, now, (unsigned)C.off, clip, ant, last.h[SPH_LOST], last.h[SPH_TORN], last.h[SPH_FIRES], last.h[SPH_MISSES], last.h[SPH_LATE], last.h[SPH_DONE], hot, worst / 1e3); said = t; bytes = 0; pk = clip = 0; worst = 0; } }
    /* whatever happened: the last word is that the calls end */
    if (!end_sent) { const uint32_t e[4] = { SPARROW_PK_MAGIC, SPARROW_PK_END, 0, 0 }; (void)usb_bulk(fd, eo, e, sizeof e, 200); } for (int i = 0; i < NU; i++) (void)ioctl(fd, USBDEVFS_DISCARDURB, &u[i]); for (int i = 0; i < NO; i++) if (ob_[i]) (void)ioctl(fd, USBDEVFS_DISCARDURB, &o[i]);
    while (inf > 0 || oinf > 0) { struct usbdevfs_urb *x = NULL; if (ioctl(fd, USBDEVFS_REAPURB, &x) < 0) { if (errno == EINTR) continue; break; } if (x >= o && x < o + NO) oinf--; else inf--; } on_ = 0; close(fd); g_bridge_stale_ms = 100; if (hush && !silent_g && r == 0) { SAY("failed: our silence did not end the calls\n"); r = -2; } if (hush && X.at != 5 && r == 0) { SAY("failed: the protection against heat was not tried to the end\n"); r = -2; } return r; }

/* ---- who is there, and which calls it gets: as kooka-core does it for the Wi-Fi chip (npi.h) ---- */
static void word(const char *w, const char *says) { SAY("state: %s\n", says); if (!C.state) return; char t[300]; snprintf(t, sizeof t, "%s.new", C.state); FILE *f = fopen(t, "w"); if (f) { fprintf(f, "%s\n", w); fclose(f); rename(t, C.state); } }
static void heard(double *any, double *vid) { *any = *vid = 1e6; FILE *f = C.link ? fopen(C.link, "r") : NULL; if (!f) return; unsigned long long a = 0, v = 0; const int n = fscanf(f, "%llu %llu", &a, &v); fclose(f); const double t = (double)(now_us() / 1000u); if (n == 2) { if (a) *any = (t - (double)a) / 1e3; if (v) *vid = (t - (double)v) / 1e3; } }
/* The VTXs that belong to these goggles, the last one first. Each has its own calls: file calls-ID.bin. A new one in bind mode says its ID (kooka-core reads it), and gets calls of its own then. */
static struct { char id[12]; int search, link; } V[8]; static int nv, any_set = -1;
static int vtx_add(const char *file) { const char *b = strrchr(file, '/'); b = b ? b + 1 : file; const int at = W.sets; if (nv >= 8 || calls_open(file) != 2) return -1; memset(&V[nv], 0, sizeof V[0]); if (!strncmp(b, "calls-", 6)) snprintf(V[nv].id, 9, "%s", b + 6); V[nv].search = at; V[nv].link = at + 1; nv++; return 0; }
static uint32_t named(void) { FILE *f = C.link ? fopen(C.link, "r") : NULL; if (!f) return 0; unsigned long long a, v, t = 0; unsigned id = 0; const int n = fscanf(f, "%llu %llu %x %llu", &a, &v, &id, &t); fclose(f); return n == 4 && t && (double)(now_us() / 1000u) - (double)t < 3000 ? id : 0; }
static void vtx_first(int k, int now) { /* this one was there last: written down only if that is new */
    const char *d = getenv("SPARROW_KEEP"); if (!d || !V[k].id[0]) return; static char was[12]; if (!was[0]) snprintf(was, sizeof was, "%s", V[0].id); if (!strcmp(was, V[k].id) && !now) return; snprintf(was, sizeof was, "%s", V[k].id);
    char p[300], q[310]; for (int two = 0; two < 2; two++) { snprintf(p, sizeof p, "%s/%s", d, two ? "vtxs" : "vtx"); snprintf(q, sizeof q, "%s.new", p); FILE *f = fopen(q, "w"); if (!f) return; fprintf(f, "%s\n", V[k].id); if (two) for (int i = 0; i < nv; i++) if (i != k) fprintf(f, "%s\n", V[i].id); fclose(f); rename(q, p); } }
static int make_calls(uint32_t id, char *file, size_t n) { /* starts kooka-core for the calls of a new VTX */
    const char *m = getenv("SPARROW_MAKE"), *d = getenv("SPARROW_FW"); if (!m || !d) return -1; snprintf(file, n, "%s/calls-new.bin", d); char w[12]; snprintf(w, sizeof w, "%08x", id); unlink(file);
    const int c = fork(); if (!c) { for (int i = 3; i < 256; i++) close(i); (void)!nice(-10); execl(m, m, "sparrow-bind", file, w, (char *)NULL); _exit(127); } return c; }
static void dump(const char *f) { if (!G.p || !f) return; const uint64_t w = __atomic_load_n(G.at, __ATOMIC_ACQUIRE); const uint32_t n = 80u * SPARROW_BLOCK; if (w < n + SPARROW_BLOCK) return; int16_t *b = malloc(n * 4u); if (!b) return; uint64_t a = w - n - SPARROW_BLOCK; for (uint32_t i = 0; i < n;) { const uint32_t o = (uint32_t)((a + i) & (RING_N - 1u)), k = n - i < RING_N - o ? n - i : RING_N - o; memcpy(b + 2u * i, G.p + 2u * o, k * 4u); i += k; } FILE *q = fopen(f, "wb"); if (q) { fwrite(b, 4, n, q); fclose(q); SAY("sparrow-rx: kept 40 ms of samples\n"); } free(b); }
#define BIND_AFTER 60 /* s: so long after a loss nobody else is taken over, and our own VTX is called without a pause */
static void *mind(void *x) { (void)x; double lost_at = -1e6; int before = 0; /* before: what is heard may still be the answer to the calls of the turn before */ int at = 0, only = 0, job = 0, bind_at = -1; uint32_t fresh = 0; double home = 0; char nf[300] = ""; double b = now_us() / 1e6, since = -1, alone = b; int st = 0, dumped = 0, dumps = 0, more = 0, was_g = 99, cold = -1; double more_at = b + 14, warm_at = 0; const char *df = getenv("SPARROW_DUMP"); if (C.live) { C.set = nv ? V[0].search : any_set; at = nv ? 0 : -1; word("look", "looking for the VTX"); } else word("look", "listening only");
    minded = 1; while (!C.over && !stop) { usleep(40000); asked(); double q, v; heard(&q, &v); const double t = now_us() / 1e6; if (!dumped && C.blocks > 4000 && (q < .2 || t - b > 8)) { dump(df); dumped = 1; } if (dumped && !dumps && v < .5 && t - b > 2) { char p[300]; if (df) { snprintf(p, sizeof p, "%s2", df); dump(p); } dumps = 1; }
        /* no picture: a few more looks at what is there, soon after the gain has changed and every 12 s */
        if (was_g != C.gain) { if (was_g != 99 && t - b > 2.5 && more_at > t + .4) more_at = t + .4; was_g = C.gain; } if (df && v > 2 && more < 5 && t > more_at) { char p[300]; snprintf(p, sizeof p, "%s%d", df, 3 + more++); dump(p); SAY("sparrow-rx: they are number %d, at gain %d\n", 2 + more, C.gain); more_at = t + 12; }
        if (C.live && t - warm_at > 1) { warm_at = t; const int now_c = board_c(); if (now_c >= 0 && cold < 0) cold = now_c; C.board = now_c; { const char *hf = getenv("SPARROW_HEAT"); if (hf && C.blocks) { char p[300]; snprintf(p, sizeof p, "%s.new", hf); FILE *f = fopen(p, "w"); if (f) { const uint32_t w = last.h[SPH_TEMPS]; const int a = (int8_t)(w & 255), z = (int8_t)(w >> 8 & 255); fprintf(f, "%d\n", a > z ? a : z); fclose(f); rename(p, hf); } } }
            /* 15 C more than at the start: only for the tests on the bench. For flying it would end the video of goggles that were cold when they were switched on; there the radio's own sensors count (70 C), and these 80 */
            if (now_c >= 80 || (now_c >= 0 && now_c - cold >= 15 && !getenv("SPARROW_HEAT"))) { SAY("failed: the goggles are getting too warm (%d C, %d C at the start), so the calls were ended\n", now_c, cold); C.hot = 1; C.over = 1; break; } }
        if (q < 1) alone = t; if (C.idle > 0 && t - alone > C.idle) { word("over", "no VTX for a long time"); C.over = 1; break; } if (q >= .25) before = 0; if (q < .25 && !before) { if (since < 0) since = t; } else since = -1;
        if (!C.live) { static int on; const int w = v < 1; if (w != on) { on = w; word(on ? "on" : "look", on ? "video" : "no video"); } continue; }
        /* 0: looking: the known ones and any in bind mode by turns (at: which, -1: any). For a while after a loss only the one that was lost. 1: connected, 2: silent, so that the VTX lets go. 3: making calls for a new one, 4: telling it that it is ours, 5: waiting for its restart */
        if (st == 0) {
            if (at >= 0 && t - b > 1.1 && since > 0 && t - since > .3) { C.set = V[at].link; C.linked = 1; st = 1; b = t; word("on", "connected"); if (V[at].id[0]) SAY("sparrow-rx: VTX %s\n", V[at].id); vtx_first(at, 0); continue; }
            if (at < 0 && t - b > 1 && since > 0 && t - since > .5 && (fresh = named())) { if (nv >= 8) nv = 7; job = make_calls(fresh, nf, sizeof nf); if (job > 0) { SAY("sparrow-rx: VTX %08x is in bind mode\n", fresh); st = 3; b = t; word("take", "found, taking it over"); continue; } }
            if (only && t - home > 20) only = 0;
            const double turn = at < 0 ? (since > 0 ? 8 : 5) : nv > 1 ? 4 : 6; if (!only && any_set >= 0 && t - b > turn && (at < 0 || since < 0)) { at = at + 1 >= nv ? -1 : at + 1; if (at < 0 && nv && t - lost_at < BIND_AFTER) at = 0; C.set = at < 0 ? any_set : V[at].search; b = t; since = -1; before = q < .25; } }
        else if (st == 3) { int w = 0; const int k = waitpid(job, &w, WNOHANG); if (k == job || t - b > 30) { const int s0 = W.sets; if (k == job && WIFEXITED(w) && !WEXITSTATUS(w) && calls_open(nf) == 5) { bind_at = s0; char id[12]; snprintf(id, sizeof id, "%08x", fresh); int e = 0; while (e < nv && strcmp(V[e].id, id)) e++; if (e == nv) nv++; snprintf(V[e].id, sizeof V[e].id, "%s", id); V[e].search = s0 + 3; V[e].link = s0 + 4; at = e; SAY("sparrow-rx: its calls took %.1f s\n", t - b); C.set = s0; st = 4; b = t; } else { SAY("sparrow-rx: the calls for this VTX could not be made\n"); if (k != job) kill(job, SIGKILL); at = nv ? 0 : -1; C.set = nv ? V[0].search : any_set; st = 0; b = t; since = -1; word("look", "looking for the VTX"); } if (!no_load()) unlink(nf); } }
        else if (st == 4) { if (t - b > 2) { C.set = bind_at + 1; st = 5; b = t; since = -1; word("back", "waiting for it to restart"); } }
        else if (st == 5) { if (t - b > 2 && since > 0 && t - since > .3) { C.set = bind_at + 2; C.linked = 1; st = 1; b = t; vtx_first(at, 1); word("on", "connected"); SAY("sparrow-rx: VTX %s, new\n", V[at].id); } else if (t - b > 25) { SAY("sparrow-rx: it did not come back\n"); st = 0; b = t; since = -1; C.set = V[at].search; word("look", "looking for the VTX"); } }
        else if (st == 1) { if (t - b > 5 && (q > 2.5 || (t - b > 6 && v > 4))) { SAY("it was there for %.0f s\n", t - b); C.set = -1; C.linked = 0; st = 2; b = lost_at = t; word("lost", "lost"); } }
        else if (t - b > 2.4) { C.set = V[at].search; st = 0; b = home = t; only = 1; since = -1; word("look", "looking for the VTX"); } }
    return NULL; }

/* ---- the protections, tried with the amplifier off ---- */
static int audit(void) {
    char *av[] = { (char *)"x", (char *)"tx-safe", (char *)"audit", (char *)"--cap-dbm=31", NULL }; if (load(1) < 0) { SAY("failed: the radio did not start\n"); return 1; } int bad_ = 0; struct fpvos_l1c_tx_tlm t; memset(&t, 0, sizeof t); (void)av;
#define TRY(what, ok) do { const int k_ = (ok); printf("%s: %s\n", k_ ? "good" : "NOT GOOD", what); if (!k_) bad_++; } while (0)
    char cc[4] = {0}; const uint32_t reg = s2_detect_region_block(cc); uint8_t b[4]; TRY("the radio's memory can be read", s2_bridge_read_shm(0x73000000u, b, 4, 2000) == 0); TRY("nothing can be written into the radio from outside", s2_bridge_write_shm(0x73000000u, b, 4, 1500) != 0);
    const int warm = temps_ok(); const int in = s2_bridge_tx_pwr_init(reg, 62, &t, 3000); printf("calibration tables %u, region %u (%s), amplifiers %d and %d C, chip %.1f C\n", t.valid_mask, reg, cc, (int8_t)(t.temps_word & 255), (int8_t)(t.temps_word >> 8 & 255), .1 * (int16_t)(t.temps_word >> 16)); TRY("the goggles' own calibration tables are complete and the temperatures can be read", in == 0 && warm && t.valid_mask == 7u && (t.temp_flags & 1u) && !(t.temp_flags & 4u));
    { const heat_t a_ = heat_get(); usleep(no_load() ? 3000000 : 1000000); const heat_t b_ = heat_get(); printf("measured %u times in a second, %u without a result, raw %u %u %u\n", b_.count - a_.count, b_.fails, b_.raw[0], b_.raw[1], b_.raw[2]); TRY("the temperatures are measured on and on", a_.ok && b_.ok && b_.count > a_.count + (no_load() ? 0u : 5u)); }
    TRY("a limit of 31 dBm is refused, 4 dBm stays", t.user_cap_hdb == 8);
    (void)s2_bridge_tx_pwr_set(5805500u, TX_ANT, 2u, 0u, 0u, 62, 2u, 1, &t, 2000); TRY("asked for 31 dBm, the radio sets 4 dBm at most", t.reject_mask == 0u && (int8_t)(t.solved_word1 >> 8 & 255) <= 8 && (int8_t)(t.solved_word1 >> 8 & 255) >= -8); tlm_say("channel 5805", &t);
    const uint32_t f[3] = { 5725000u, 5845000u, 5400000u }; for (int i = 0; i < 3; i++) { (void)s2_bridge_tx_pwr_set(f[i], TX_ANT, 2u, 0u, 0u, 8, 0u, 1, &t, 2000); char w[80]; snprintf(w, sizeof w, "%u MHz is refused", f[i] / 1000u); TRY(w, t.reject_mask != 0u); }
    (void)s2_bridge_tx_pwr_set(5805500u, 5u, 2u, 0u, 0u, 8, 0u, 1, &t, 2000); TRY("an antenna that cannot send is refused", t.reject_mask != 0u);
    { const uint32_t w[1] = {0}; (void)w; const uint32_t no[8] = { FPVS_CMD_RFC_SPLICE, FPVS_CMD_STREAM_DUPLEX, FPVS_CMD_STREAM_FIQ, FPVS_CMD_TX_STAGE, FPVS_CMD_TX_STAGE_AT, FPVS_CMD_DSP_CTL, FPVS_CMD_WRSHM, 99u }; int k = 0; for (int i = 0; i < 8; i++) { uint32_t st = 0; k += bridge_xfer_ex(no[i], 0u, 0u, NULL, 0, NULL, 0, NULL, &st, 1500) == 0 && st == 0xdead0001u; } TRY("single transmissions and everything else that Kookaburra does not need are refused", k == 8);
      const uint32_t go[4] = { 0, 0, 0, 0 }; uint32_t s2 = 0; k = bridge_xfer_ex(FPVS_CMD_SCHED_CTL, FPVS_SCHED_OP_START, 16u, go, 16u, NULL, 0, NULL, &s2, 1500) == 0 && s2 == 0xe0000053u; TRY("calls cannot be started past the check of their strength", k); }
    if (!testenv("SPARROW_NOCAL")) TRY("the transmitter calibrates inside the chip with the amplifier off", tx_cal() == 0);
    TRY("the radio receives in the way the picture needs", tune(5805, 10) == 0); if (!bad_) TRY("the power for 5805 MHz", tx_power() == 0); if (bad_) printf("failed: %d of the protections did not answer as they should\n", bad_); return bad_ ? 1 : 0; }

int main(int c, char **v) {
    setvbuf(stdout, NULL, _IOLBF, 0); setvbuf(stderr, NULL, _IOLBF, 0); struct sigaction a; memset(&a, 0, sizeof a); a.sa_handler = on_sig; sigaction(SIGTERM, &a, NULL); sigaction(SIGINT, &a, NULL); signal(SIGHUP, SIG_IGN); signal(SIGPIPE, SIG_IGN); int r = 1; C.set = -1;
    if (c == 2 && !strcmp(v[1], "stock")) { touched = 1; r = fpvos_radio_stock(); SAY(r ? "radio: NOT back to normal, restart the goggles\n" : "radio: back to normal\n"); return r ? 3 : 0; }
    if (c == 2 && !strcmp(v[1], "audit")) r = audit();
    else if (c == 3 && !strcmp(v[1], "dry")) { if (calls_open(v[2]) < 0) return 1; if (load(1) < 0 || tune(5805, 10) < 0 || tx_config(0) < 0) SAY("failed: the radio did not get ready\n"); else if (!temps_ok()) SAY("failed: the temperatures could not be read, or it is too hot\n"); else { C.set = 0; const int k = run(5805, 10, now_us() + (uint64_t)(18e6 * slow()), 1, 1); const uint32_t *h = last.h; printf("practice: %u blocks, %u lost, %u torn; %u calls, %u missed, %u late, watchdog %u and %u\n", h[SPH_SEQ], h[SPH_LOST], h[SPH_TORN], h[SPH_FIRES], h[SPH_MISSES], h[SPH_LATE], h[SPH_WDOG], h[SPH_ON] >> 8);
        const uint32_t want = no_load() ? 20u : 1100u; if (k < 0) printf("failed: the practice run broke off\n"); else if (h[SPH_FIRES] < want || h[SPH_MISSES] > h[SPH_FIRES] / 50u + 60u) printf("failed: too few calls were ready in time\n"); else { printf("practice good\n"); r = 0; } } }
    else if (c == 6) { const int mhz = atoi(v[1]), gain = atoi(v[2]); const double secs = atof(v[4]); stopfile = v[5]; const char *cf = getenv("SPARROW_CALLS"), *id = getenv("SPARROW_IDLE"); if (mhz != 5805 || gain < LEVEL_MIN || gain > LEVEL_MAX || !(secs > 0)) { SAY("failed: numbers out of range\n"); return 2; }
        C.link = getenv("SPARROW_LINK"); C.state = getenv("SPARROW_STATE"); C.idle = id ? atof(id) : 0; C.live = cf != NULL; if (cf) { char l[2048]; snprintf(l, sizeof l, "%s", cf); for (char *q = l, *f; (f = strtok(q, " ")) != NULL; q = NULL) if (vtx_add(f) < 0) return 1; const char *a_ = getenv("SPARROW_ANY"); if (a_) { any_set = W.sets; if (calls_open(a_) != 1) return 1; } if (!nv && any_set < 0) { SAY("failed: no calls\n"); return 1; } } if (getenv("KOOKA_RING") && ring_open(getenv("KOOKA_RING")) < 0) { SAY("failed: no memory for the samples\n"); return 1; } out = open(v[3], O_WRONLY); if (out < 0) { SAY("failed: nobody takes the samples\n"); return 1; } (void)fcntl(out, F_SETPIPE_SZ, 1 << 20);
        { struct sched_param sp; memset(&sp, 0, sizeof sp); sp.sched_priority = 6; if (sched_setscheduler(0, SCHED_FIFO | SCHED_RESET_ON_FORK, &sp)) (void)!nice(-15); }
        if (load(cf != NULL) < 0) SAY("failed: %s\n", stop ? "stopped" : "the radio did not start");
        else if (cf && (tx_tables() < 0 || (!testenv("SPARROW_NOCAL") && tx_cal() < 0))) SAY("failed: the transmitter's checks did not pass, so nothing was sent\n");
        else if (tune(mhz, gain) < 0) SAY("failed: the radio did not take the channel\n"); else if (cf && (tx_power() < 0 || tx_config(1) < 0)) {}
        else { SAY("sparrow-rx: receiving at %d MHz, gain %d%s\n", mhz, gain, cf ? ", sending calls at 4 dBm at most" : ", cannot transmit"); const uint64_t until = now_us() + (uint64_t)(secs * 1e6); pthread_t th; pthread_create(&th, NULL, mind, NULL); int k = -1; for (int i = 0; i < 6 && k == -1 && !stop && !C.over; i++) { if (i) { SAY("sparrow-rx: once more (%d)\n", i); usleep(200000); if (tune(mhz, gain) < 0) break; if (cf && (tx_power() < 0 || tx_config(1) < 0)) { k = -2; break; } } const uint64_t t0 = now_us(); k = run(mhz, gain, until, cf != NULL, 0); if (now_us() - t0 > 30000000u) i = 0; /* it held: the six tries are for one trouble, not for the whole session */ }
            C.over = 1; pthread_join(th, NULL); r = (k == 0 || stop) && !C.hot ? 0 : 1; if (k == -1 && !stop) SAY("failed: the radio stopped sending\n"); }
        close(out); }
    else { SAY("sparrow-rx MHZ GAIN PIPE SECONDS STOPFILE | audit | dry FILE | stock\n"); return 2; }
    if (fpvos_radio_stock() < 0) { SAY("radio: NOT back to normal, restart the goggles\n"); return 3; } SAY("radio: back to normal\n"); return r; }
