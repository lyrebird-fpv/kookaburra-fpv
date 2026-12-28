// SPDX-License-Identifier: AGPL-3.0-or-later
/*
 * wide.so: the live picture on the whole panel. Loaded only into the display process that wifi.sh starts (LD_PRELOAD), which is tinkerglass's PC Display bridge as it is installed; nothing of it is changed.
 * The bridge finds the goggles' library functions with dlsym(). Five of them it gets from here instead: each decoded picture is stretched to 1920x1080 by the goggles' 2D unit (duss_hal_2d_*, as the goggles' own
 * compositor does it; the structures are OpenOFDM's, view/c2d.h) into a buffer of ours, and that one goes to the panel. If anything of that does not work, or takes too long, the bridge's own picture is shown as before, small.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include "c2d.h"
#include "osd.h"
extern void *dlopen(const char *, int);

#define PW 1920
#define PH 1080
#define STRIDE 2048
#define BUFS 5
#define VIDEO0 4
#define FRM_SIZE 0x330
#define U32(p, o) (*(uint32_t *)((uint8_t *)(p) + (o)))
#define U64(p, o) (*(uint64_t *)((uint8_t *)(p) + (o)))
#define PTR(p, o) (*(void **)((uint8_t *)(p) + (o)))
extern void *dlvsym(void *, const char *, const char *);
typedef int (*pop_cb_t)(void *, int8_t, void *, void *);
typedef struct __attribute__((packed)) { uint8_t enable, alpha_on, pre, pad0; uint32_t alpha; uint8_t alg, order, pad1[2]; uint32_t pos; int32_t x, y; } blend_t;

static struct {
    int (*push)(void *, int8_t, void *);
    int (*cycle)(void *, int8_t, pop_cb_t, void *);
    int (*blend)(void *, int8_t, void *);
    int (*alloc)(void *, void **, uint32_t, uint32_t, uint32_t, uint32_t);
    int (*open2d)(void *, void **);
    int (*create)(void *, const uint8_t *, void **);
    int (*draw)(void *, c2d_param_t *);
    int (*release)(void *, int8_t);
    int (*destroy)(void *);
    int (*close2d)(void *);
    int (*mfree)(void *);
    int (*map)(void *, void **);
} R;
enum { FREE, OURS, QUEUED };
static struct {
    pthread_mutex_t mu;
    void *hal, *ion, *dev2d, *inst, *disp, *user;
    pop_cb_t pop;
    int8_t plane;
    blend_t b;
    int have_blend, state;          /* 0 not begun, 1 on, -1 off for good */
    struct { uint8_t f[FRM_SIZE] __attribute__((aligned(16))); int state; uint32_t seq; } buf[BUFS];
    uint32_t seq;
    /* The thread takes the newest picture. The older ones that wait are given back unseen, but always in the order they came: the bridge takes every one before the one it gets back for free too. */
    pthread_cond_t go;
    void *wait[8]; int n, busy, quit, gone; uint64_t since;
    uint32_t done, skipped, us_sum, us_max;
    void *see[BUFS];                    /* our buffers as this program sees them, or NULL: no readout */
} S = { .mu = PTHREAD_MUTEX_INITIALIZER };

static void say(const char *f, ...) {
    char s[256]; va_list a; va_start(a, f); int n = vsnprintf(s, sizeof s, f, a); va_end(a);
    if (n > (int)sizeof s - 1) n = sizeof s - 1;
    int fd = open("/dev/kooka-wide.log", O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd >= 0) { if (write(fd, s, (size_t)n) < 0) { } close(fd); }
}
static uint64_t now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u; }
static void give_back(void *fb) { if (fb && S.pop) S.pop(NULL, S.plane, fb, S.user); }

/* The panel is done with one of our buffers. What was queued before it and never shown is free too. */
static int on_pop(void *inst, int8_t plane, void *fb, void *user) {
    pthread_mutex_lock(&S.mu);
    for (int i = 0; i < BUFS; i++) if (S.buf[i].f == fb) {
        const uint32_t q = S.buf[i].seq;
        for (int k = 0; k < BUFS; k++) if (S.buf[k].state == QUEUED && (int32_t)(S.buf[k].seq - q) <= 0) S.buf[k].state = FREE;
        pthread_mutex_unlock(&S.mu);
        return 0;
    }
    pthread_mutex_unlock(&S.mu);
    return S.pop ? S.pop(inst, plane, fb, user) : 0;          /* one of the bridge's own */
}
static void lines(uint8_t *p, size_t n, int back) {
#ifdef __aarch64__
    uint8_t *const e = p + n; for (p = (uint8_t *)((uintptr_t)p & ~(uintptr_t)63); p < e; p += 64) { if (back) __asm__ volatile("dc civac, %0" :: "r"(p)); else __asm__ volatile("dc cvac, %0" :: "r"(p)); }
#endif
}
static void settle(void) {
#ifdef __aarch64__
    __asm__ volatile("dsb sy");
#endif
}
/* What is written into the picture: kooka-core puts it into a page in memory (src/osd.h, the same layout), and it goes into our buffer after the stretching: lines of text, and the flight controller's screen of 53 x 20
 * characters. Only the letters and their edge are written; the picture around them is not touched and never read. */
#define LINES 15
struct osd_page { uint32_t magic, seq, drawn; struct { uint32_t colour; char text[52]; } line[LINES]; uint16_t cols, rows, cell[60 * 22]; };      /* seq: odd while it is being written. drawn: we count our pictures here. colour: 0 white, 1 yellow, 2 red */
#define OSD_WIDE 1000
#define FONT_ONE (54 * 36 + 27 * 36)
static const struct { int y, big; } PLACE[LINES] = { { 1000, 1 }, { 948, 1 }, { 172, 2 }, { 268, 2 }, { 376, 1 }, { 436, 1 }, { 484, 1 }, { 532, 1 }, { 580, 1 }, { 628, 1 }, { 676, 1 }, { 724, 1 }, { 772, 1 }, { 820, 1 }, { 880, 1 } };
struct span { uint32_t to; uint32_t n; const uint8_t *from; };
static struct { struct osd_page *page; const uint8_t *font; uint64_t looked; uint32_t seq, us; int n; struct osd_page was; uint8_t y[LINES][2 * OSD_H][OSD_WIDE], c[LINES][OSD_H][OSD_WIDE]; struct span s[90000]; } O;
extern char *getenv(const char *);
static void *shared(const char *f, size_t n, int write_) {
    if (!f) return NULL;
    const int fd = open(f, (write_ ? O_RDWR : O_RDONLY) | O_CLOEXEC); void *m = MAP_FAILED; char c;
    if (fd < 0) return NULL;
    if (pread(fd, &c, 1, (long)n - 1) == 1) m = mmap(NULL, n, PROT_READ | (write_ ? PROT_WRITE : 0), MAP_SHARED, fd, 0);
    close(fd); return m == MAP_FAILED ? NULL : m; }
static void spans(const uint8_t *p, int n, uint32_t to) {      /* the runs of bytes in p that are not 0 */
    for (int a = 0; a < n;) { while (a < n && !p[a]) a++; int e = a; while (e < n && p[e]) e++; if (e > a && O.n < (int)(sizeof O.s / sizeof *O.s)) O.s[O.n++] = (struct span){ to + (uint32_t)a, (uint32_t)(e - a), p + a }; a = e; } }
static void line_of(int l) {
    const int big = PLACE[l].big; const uint32_t col = O.was.line[l].colour; const uint8_t u = col == 1 ? 40 : col == 2 ? 100 : 128, v = col == 1 ? 150 : col == 2 ? 215 : 128, top = col == 1 ? 190 : 120; int x = 0;
    memset(O.y[l], 0, sizeof O.y[l]); memset(O.c[l], 0, sizeof O.c[l]);
    for (const char *p = O.was.line[l].text; *p; p++) { const char *k = strchr(OSD_CH, *p); if (!k) k = OSD_CH;
        const uint8_t *g = OSD_D; const int i = (int)(k - OSD_CH); for (int j = 0; j < i; j++) g += (OSD_W[j] + 16) * OSD_H;
        const int w = OSD_W[i] + 16; if ((x + w) * big > OSD_WIDE) break;
        for (int r = 0; r < OSD_H * big; r++) for (int c = 0; c < w * big; c++) { const uint8_t q = g[r / big * w + c / big]; uint8_t *d = &O.y[l][r][x * big + c]; if (q > *d) *d = q; }
        x += OSD_W[i]; }
    if (!x) return;
    const int w = ((x + 16) * big + 1) & ~1; const uint32_t x0 = (uint32_t)((PW - w) / 2) & ~1u;
    for (int r = 0; r < OSD_H * big / 2; r++) for (int c = 0; c < w; c += 2) { const uint8_t a = O.y[l][2 * r][c], b = O.y[l][2 * r + 1][c + 1], t = a > b ? a : b; if (t) { O.c[l][r][c] = t > 90 ? u : 128; O.c[l][r][c + 1] = t > 90 ? v : 128; } }
    if (col) for (int r = 0; r < OSD_H * big; r++) for (int c = 0; c < w; c++) if (O.y[l][r][c] > 170) O.y[l][r][c] = top;
    for (int r = 0; r < OSD_H * big; r++) spans(O.y[l][r], w, (uint32_t)(PLACE[l].y + r) * STRIDE + x0);
    for (int r = 0; r < OSD_H * big / 2; r++) spans(O.c[l][r], w, STRIDE * PH + (uint32_t)(PLACE[l].y / 2 + r) * STRIDE + x0); }
static void osd_build(void) {
    uint32_t q = __atomic_load_n(&O.page->seq, __ATOMIC_ACQUIRE); if (q == O.seq || (q & 1) || O.page->magic != 0x3353564fu) return;
    static struct osd_page now_; memcpy(&now_, (const void *)O.page, sizeof now_); __atomic_thread_fence(__ATOMIC_ACQUIRE); if (__atomic_load_n(&O.page->seq, __ATOMIC_RELAXED) != q) return;
    O.seq = q; O.was = now_; O.n = 0; for (int l = 0; l < LINES; l++) { O.was.line[l].text[51] = 0; line_of(l); }
    const int cols = O.was.cols > 60 ? 60 : O.was.cols, rows = O.was.rows > 22 ? 22 : O.was.rows, fit = cols > 53 ? 53 : cols, lay = rows > 20 ? 20 : rows; if (!O.font || !cols || !rows) return;
    const uint32_t x0 = (uint32_t)((PW - fit * 36) / 2) & ~1u, y0 = (uint32_t)((PH - lay * 54) / 2) & ~1u;
    for (int r = 0; r < lay; r++) for (int c = 0; c < fit; c++) { const int g = O.was.cell[r * cols + c] & 255; if (!g || g == 32 || (O.was.cell[r * cols + c] & 0x300)) continue; const uint8_t *f = O.font + g * FONT_ONE; const uint32_t x = x0 + (uint32_t)c * 36, y = y0 + (uint32_t)r * 54;
        for (int k = 0; k < 54; k++) spans(f + k * 36, 36, (y + (uint32_t)k) * STRIDE + x);
        for (int k = 0; k < 27; k++) spans(f + 54 * 36 + k * 36, 36, STRIDE * PH + (y / 2 + (uint32_t)k) * STRIDE + x); } }
static void osd_put(uint8_t *b) {
    if (!b) return;
    const uint64_t t = now(); if (!O.page) { if (O.looked && t - O.looked < 500000) return; O.looked = t; O.page = shared(getenv("KOOKA_OSD"), 4096, 1); if (!O.page) return; O.font = shared(getenv("KOOKA_FONT"), 256 * FONT_ONE, 0); }
    __atomic_fetch_add(&O.page->drawn, 1u, __ATOMIC_RELAXED); osd_build(); if (!O.n) return;
    for (int i = 0; i < O.n; i++) lines(b + O.s[i].to, O.s[i].n, 1);
    settle();      /* what the cache still had of the picture before */
    for (int i = 0; i < O.n; i++) memcpy(b + O.s[i].to, O.s[i].from, O.s[i].n);
    for (int i = 0; i < O.n; i++) lines(b + O.s[i].to, O.s[i].n, 0);
    settle(); O.us = (uint32_t)(now() - t); }
static int stretch(void *in, void *out) {
    c2d_param_t p;
    memset(&p, 0, sizeof p);
    p.enable[0] = 1;
    p.plane[0].cap = C2D_SCALE;
    p.plane[0].crop = (c2d_rect_t){ 0, 0, U32(in, 0x38), U32(in, 0x3c) };
    p.plane[0].frame = in;
    p.cap = C2D_DST_WIN;
    p.dst_win = (c2d_rect_t){ 0, 0, PW, PH };
    p.fmt = 2;
    *(uint8_t *)&p.one = 1;
    p.out = out;
    const int r = R.draw(S.inst, &p);
    return r ? r : (int)p.result;
}
static int begin(void) {
    static uint32_t zero;
    static const uint8_t cfg[3] = { 0, 1, 1 };
    const uint32_t luma = STRIDE * PH, size = (luma * 3 / 2 + 4095) & ~4095u;
    int r = R.open2d(&zero, &S.dev2d);
    if (r) { say("wide: the 2D unit does not open: %d\n", r); return -1; }
    if ((r = R.create(S.dev2d, cfg, &S.inst))) { say("wide: no instance: %d\n", r); return -1; }
    for (int i = 0; i < BUFS; i++) {
        uint8_t *f = S.buf[i].f;
        if ((r = R.alloc(S.ion, &PTR(f, 0x20), size, 0x80, 0, 0))) { say("wide: no memory for buffer %d: %d\n", i, r); return -1; }
        U32(f, 0x28) = 2; U32(f, 0x38) = PW; U32(f, 0x3c) = PH; U32(f, 0x40) = STRIDE; U32(f, 0x4c) = PH; U32(f, 0x50) = luma;
        U32(f, 0x5c) = STRIDE; U32(f, 0x60) = luma; U32(f, 0x68) = PH / 2; U32(f, 0x6c) = luma / 2; U32(f, 0xb0) = 2;
        if (!R.map || R.map(PTR(f, 0x20), &S.see[i])) S.see[i] = NULL;
    }
    say("wide: signal readout: %s\n", S.see[0] ? "on" : "off, no way to the buffers");
    return 0;
}
static void small_again(const char *why, int r) {          /* S.mu held */
    if (S.state < 0) return;
    say("wide: %s (%d): the picture is small again\n", why, r);
    S.state = -1;
    if (S.have_blend) { blend_t b = S.b; R.blend(S.disp, S.plane, &b); }
}
static void *work(void *arg) {
    (void)arg;
    int placed = 0;
    for (;;) {
        pthread_mutex_lock(&S.mu);
        while (!S.n && !S.quit) pthread_cond_wait(&S.go, &S.mu);
        if (S.quit) { S.gone = 1; pthread_mutex_unlock(&S.mu); return NULL; }
        /* Two that wait are both shown, one after the other: the blocks of a burst are read on four cores, so pictures often come in pairs. More than that, or a panel that has two in hand already: only the newest. */
        int hand = 0; for (int i = 0; i < BUFS; i++) hand += S.buf[i].state == QUEUED;
        void *old[8]; const int m = S.n == 2 && hand < 3 ? 0 : S.n - 1; for (int i = 0; i < m; i++) old[i] = S.wait[i];
        void *in = S.wait[m]; for (int i = m + 1; i < S.n; i++) S.wait[i - m - 1] = S.wait[i]; S.n -= m + 1; S.skipped += (uint32_t)m;
        int k = -1;
        if (S.state > 0) for (int i = 0; i < BUFS; i++) if (S.buf[i].state == FREE) { k = i; S.buf[i].state = OURS; break; }
        S.busy = 1; S.since = now();
        pthread_mutex_unlock(&S.mu);
        for (int i = 0; i < m; i++) give_back(old[i]);
        int r = 0; const uint64_t t0 = now();
        if (k >= 0) r = stretch(in, S.buf[k].f);
        const uint32_t us = (uint32_t)(now() - t0);
        if (k >= 0 && !r) osd_put(S.see[k]);
        const uint64_t pts = U64(in, 0x30);
        pthread_mutex_lock(&S.mu);
        S.busy = 0;
        if (k >= 0) {
            if (r) { S.buf[k].state = FREE; small_again("the 2D unit gave an error", r); }
            else if (S.state < 0) S.buf[k].state = FREE;      /* it was given up meanwhile */
            else {
                S.done++; S.us_sum += us; if (us > S.us_max) S.us_max = us;
                if (!placed) { blend_t b = S.b; b.x = b.y = 0; placed = 1; if ((r = R.blend(S.disp, S.plane, &b))) small_again("the panel did not take the place", r); }
                if (S.state > 0) { U64(S.buf[k].f, 0x30) = pts; S.buf[k].state = QUEUED; S.buf[k].seq = ++S.seq; }
            }
        } else S.skipped++;
        const int go = k >= 0 && S.buf[k].state == QUEUED;
        if (go && (S.done == 100 || S.done % 1500 == 0)) { say("wide: %u pictures stretched, %u us each, %u at worst, %u left out; the writing %u us, %d pieces\n", S.done, S.us_sum / S.done, S.us_max, S.skipped, O.us, O.n);
            if (S.done == 100 && S.us_sum / S.done > 9500) { S.buf[k].state = FREE; small_again("the 2D unit is too slow", (int)(S.us_sum / S.done)); } }
        const int still = k >= 0 && S.buf[k].state == QUEUED;
        pthread_mutex_unlock(&S.mu);
        if (still && (r = R.push(S.disp, S.plane, S.buf[k].f))) {
            pthread_mutex_lock(&S.mu); S.buf[k].state = FREE; static int bad; if (r != -1001 || ++bad > 50) small_again("the panel did not take the picture", r); pthread_mutex_unlock(&S.mu); }
        give_back(in);
    }
    return NULL;
}
static int my_push(void *disp, int8_t plane, void *fb) {
    if (plane != VIDEO0 || !fb) return R.push(disp, plane, fb);
    pthread_mutex_lock(&S.mu);
    if (!S.state) {
        const uint32_t w = U32(fb, 0x38), h = U32(fb, 0x3c);
        if (S.have_blend && S.ion && S.pop && w * 9 == h * 16 && w < PW && !(w & 15) && U32(fb, 0x28) == 2 && !begin()) {
            pthread_t t;
            S.state = 1;
            if (pthread_create(&t, NULL, work, NULL)) S.state = -1; else pthread_detach(t);
            say("wide: %ux%u goes onto the whole panel: %s\n", w, h, S.state > 0 ? "on" : "no thread");
        } else { S.state = -1; say("wide: off (%ux%u, format %u)\n", w, h, U32(fb, 0x28)); }
    }
    if (S.state > 0 && S.busy && now() - S.since > 300000) small_again("the 2D unit does not answer", 0);
    if (S.state < 0) { pthread_mutex_unlock(&S.mu); return R.push(disp, plane, fb); }
    const int full = S.n == 8;
    if (!full) S.wait[S.n++] = fb;
    pthread_cond_signal(&S.go);
    pthread_mutex_unlock(&S.mu);
    return full ? -1 : 0;
}
static int my_cycle(void *disp, int8_t plane, pop_cb_t cb, void *user) {
    if (plane != VIDEO0) return R.cycle(disp, plane, cb, user);
    S.pop = cb; S.user = user; S.disp = disp; S.plane = plane;
    return R.cycle(disp, plane, on_pop, user);
}
static int my_blend(void *disp, int8_t plane, void *cfg) {
    if (plane == VIDEO0) { S.b = *(blend_t *)cfg; S.have_blend = 1; S.disp = disp; S.plane = plane; }
    return R.blend(disp, plane, cfg);
}
/* The bridge ends: first the thread, then what is ours, after the plane has let go of it. */
static int my_release(void *disp, int8_t plane) {
    if (plane != VIDEO0) return R.release(disp, plane);
    pthread_mutex_lock(&S.mu);
    const int had = S.inst != NULL;
    S.quit = 1; S.state = -1;
    void *old[8]; const int m = S.n; for (int i = 0; i < m; i++) old[i] = S.wait[i];
    S.n = 0;
    pthread_cond_signal(&S.go);
    pthread_mutex_unlock(&S.mu);
    for (int i = 0; had && i < 200 && !__atomic_load_n(&S.gone, __ATOMIC_ACQUIRE); i++) usleep(1000);
    for (int i = 0; i < m; i++) give_back(old[i]);
    const int r = R.release(disp, plane);
    if (!had) return r;
    say("wide: %u pictures stretched, %u us each, %u at worst, %u left out; the end%s\n", S.done, S.done ? S.us_sum / S.done : 0, S.us_max, S.skipped, S.gone ? "" : ", without an answer of the 2D unit");
    if (!S.gone) return r;                                    /* it may still write: the memory goes with the process */
    if (R.destroy) R.destroy(S.inst);
    if (R.mfree) for (int i = 0; i < BUFS; i++) if (PTR(S.buf[i].f, 0x20)) R.mfree(PTR(S.buf[i].f, 0x20));
    if (R.close2d) R.close2d(S.dev2d);
    S.inst = NULL;
    return r;
}
static int my_alloc(void *ion, void **mem, uint32_t a, uint32_t b, uint32_t c, uint32_t d) { S.ion = ion; return R.alloc(ion, mem, a, b, c, d); }

__attribute__((visibility("default"))) void *dlsym(void *h, const char *name) {
    void *f = dlvsym(h, name, NULL);
    if (!name || strncmp(name, "duss_hal_", 9) || !f) return f;
    const char *n = name + 9;
#define TAKE(what, to, mine) if (!strcmp(n, what)) { *(void **)&R.to = f; \
        *(void **)&R.open2d = dlvsym(h, "duss_hal_2d_device_open", NULL); *(void **)&R.create = dlvsym(h, "duss_hal_2d_create_instance", NULL); \
        *(void **)&R.draw = dlvsym(h, "duss_hal_2d_draw", NULL); *(void **)&R.destroy = dlvsym(h, "duss_hal_2d_destroy_instance", NULL); \
        *(void **)&R.close2d = dlvsym(h, "duss_hal_2d_device_close", NULL); *(void **)&R.mfree = dlvsym(h, "duss_hal_mem_free", NULL); *(void **)&R.map = dlvsym(h, "duss_hal_mem_map", NULL); return R.open2d && R.create && R.draw ? (void *)mine : f; }
    TAKE("display_push_frame", push, my_push)
    TAKE("display_register_frame_cycle_callback", cycle, my_cycle)
    TAKE("display_plane_blending_set", blend, my_blend)
    TAKE("display_release_plane", release, my_release)
    TAKE("mem_alloc", alloc, my_alloc)
    return f;
}

/* ---- KOOKA_WIDE_TEST: can the 2D unit do it, and how fast? On memory of its own, without the panel and the radio. Says so and ends the process, before the bridge itself begins. ---- */
typedef struct { const char *name; void *attach, *detach, *rsv; } dev_t_;
static void tell(const char *f, ...) { char s[200]; va_list a; va_start(a, f); int n = vsnprintf(s, sizeof s, f, a); va_end(a); if (write(1, s, (size_t)(n < (int)sizeof s ? n : (int)sizeof s - 1)) < 0) { } }
static void frame_of(uint8_t *f, void *mem, uint32_t w, uint32_t h, uint32_t stride) {
    memset(f, 0, FRM_SIZE); PTR(f, 0x20) = mem; U32(f, 0x28) = 2; U32(f, 0x38) = w; U32(f, 0x3c) = h; U32(f, 0x40) = stride; U32(f, 0x4c) = h; U32(f, 0x50) = stride * h;
    U32(f, 0x5c) = stride; U32(f, 0x60) = stride * h; U32(f, 0x68) = h / 2; U32(f, 0x6c) = stride * h / 2; U32(f, 0xb0) = 2; }
__attribute__((constructor)) static void test(void) {
    if (!getenv("KOOKA_WIDE_TEST")) return;
    static uint32_t zero; static const uint8_t cfg[3] = { 0, 1, 1 }; static dev_t_ dev[3]; static uint8_t in[FRM_SIZE] __attribute__((aligned(16))), out[FRM_SIZE] __attribute__((aligned(16)));
    void *h = dlopen("libduml_hal.so", 2 | 0x100), *ion = NULL, *m[2] = { NULL, NULL }, *va[2] = { NULL, NULL };
    if (!h) { tell("wide-test: no system library\n"); _exit(1); }
#define F(ret, name, ...) ret (*name)(__VA_ARGS__) = (ret (*)(__VA_ARGS__))dlvsym(h, "duss_hal_" #name, NULL)
    F(int, initialize, dev_t_ *); F(int, device_open, const char *, void *, void **); F(int, device_start, void *, void *); F(int, mem_alloc, void *, void **, uint32_t, uint32_t, uint32_t, uint32_t); F(int, mem_map, void *, void **);
    *(void **)&R.open2d = dlvsym(h, "duss_hal_2d_device_open", NULL); *(void **)&R.create = dlvsym(h, "duss_hal_2d_create_instance", NULL); *(void **)&R.draw = dlvsym(h, "duss_hal_2d_draw", NULL);
    dev[0] = (dev_t_){ "/dev/ion0", dlvsym(h, "duss_hal_attach_ion_mem", NULL), dlvsym(h, "duss_hal_detach_ion_mem", NULL), NULL }; dev[1] = (dev_t_){ "/dev/dji_display", dlvsym(h, "duss_hal_attach_disp", NULL), dlvsym(h, "duss_hal_detach_disp", NULL), NULL };
    if (!initialize || !device_open || !device_start || !mem_alloc || !mem_map || !R.open2d || !R.create || !R.draw || !dev[0].attach || !dev[1].attach) { tell("wide-test: the goggles' library has no 2D unit\n"); _exit(1); }
    const uint32_t a = 1280 * 720 * 3 / 2, b = (STRIDE * PH * 3 / 2 + 4095) & ~4095u; int r = initialize(dev); const char *at = "library";
    if (!r) { at = "memory device"; r = device_open("/dev/ion0", &zero, &ion); } if (!r) r = device_start(ion, &zero);
    if (!r) { at = "memory"; r = mem_alloc(ion, &m[0], (a + 4095) & ~4095u, 0x80, 0, 0); } if (!r) r = mem_alloc(ion, &m[1], b, 0x80, 0, 0); if (!r) r = mem_map(m[0], &va[0]); if (!r) r = mem_map(m[1], &va[1]); if (!r && (!va[0] || !va[1])) r = -1;
    if (!r) { at = "2D unit"; r = R.open2d(&zero, &S.dev2d); } if (!r) r = R.create(S.dev2d, cfg, &S.inst);
    if (r) { tell("wide-test: %s: error %d\n", at, r); _exit(1); }
    uint8_t *s = va[0], *d = va[1];
    for (int y = 0; y < 720; y++) for (int x = 0; x < 1280; x++) s[y * 1280 + x] = (uint8_t)(20 + x * 100 / 1280 + y * 100 / 720);
    for (int y = 0; y < 360; y++) for (int x = 0; x < 640; x++) { s[1280 * 720 + y * 1280 + 2 * x] = (uint8_t)(60 + x / 8); s[1280 * 720 + y * 1280 + 2 * x + 1] = (uint8_t)(60 + y / 4); }
    memset(d, 0, b); lines(s, a, 0); lines(d, b, 1); settle(); frame_of(in, m[0], 1280, 720, 1280); frame_of(out, m[1], PW, PH, STRIDE);
    uint32_t sum = 0, most = 0;
    for (int i = 0; i < 60; i++) { const uint64_t t = now(); if ((r = stretch(in, out))) { tell("wide-test: picture %d: error %d\n", i, r); _exit(1); } const uint32_t us = (uint32_t)(now() - t); sum += us; if (us > most) most = us; }
    lines(d, b, 1); settle(); int wrong = 0, worst = 0;
    for (int y = 8; y < PH; y += 97) for (int x = 8; x < PW; x += 101) { int e = d[y * STRIDE + x] - (20 + x * 100 / PW + y * 100 / PH), u = d[STRIDE * PH + y / 2 * STRIDE + (x & ~1)] - (60 + x / 24); e = e < 0 ? -e : e; u = u < 0 ? -u : u; if (u > e) e = u; if (e > worst) worst = e; wrong += e > 5; }
    tell("wide-test: %u us a picture, longest %u, %d of 228 places wrong, by %d at most\n", sum / 60, most, wrong, worst);
    _exit(wrong ? 1 : 0);
}
