// SPDX-License-Identifier: AGPL-3.0-or-later
// wide.so with PC Display's own dispout.c and a pretended system library: a decoder with 12 frames at 100 a second, a panel at 100 Hz with a queue of 6 that drops without a word, and a 2D unit that takes a while.
// Every buffer carries the number of its picture; whoever reads one looks at it before and after.   MODE: ok | slow | error | hang | late (an error after 200)
#define _GNU_SOURCE
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "bridge.h"
#include "../shim/c2d.h"
#define U32(p, o) (*(uint32_t *)((uint8_t *)(p) + (o)))
#define U64(p, o) (*(uint64_t *)((uint8_t *)(p) + (o)))
#define PTR(p, o) (*(void **)((uint8_t *)(p) + (o)))
typedef struct { atomic_int id; int big; uint8_t *data; } mem_t;
static const char *mode; static atomic_int torn, back, shown_big, shown_small, draws, stopq, offx = -1, instances, mems, starved, lastshown;
void vlog(const char *f, ...) { va_list a; va_start(a, f); printf("  bridge: "); vprintf(f, a); puts(""); va_end(a); }
int hwdec_hal_init(void) { return 0; }
static int d_open(const char *n, void *c, void **h) { *h = (void *)1; return 0; } static int d_close(void *h) { return 0; }
static int di_open(void *d, void **h, uint8_t v) { *h = (void *)2; return 0; } static int di_close(void *d, void **h) { return 0; }
static int acq(void *d, uint8_t m, int8_t *p) { return 0; }
static int (*cyc)(void *, int8_t, void *, void *); static void *cyc_u;
static int reg(void *d, int8_t p, int (*cb)(void *, int8_t, void *, void *), void *u) { cyc = cb; cyc_u = u; return 0; }
static pthread_mutex_t qm = PTHREAD_MUTEX_INITIALIZER; static void *q[64]; static int qn;
static int push(void *d, int8_t p, void *fb) { if (getenv("KOOKA_OSD") && ((mem_t *)PTR(fb, 0x20))->big && draws == 300) { FILE *f = fopen("/dev/picture", "wb"); fwrite(((mem_t *)PTR(fb, 0x20))->data, 1, 2048 * 1620, f); fclose(f); } pthread_mutex_lock(&qm); if (qn == 6) { memmove(q, q + 1, 5 * sizeof *q); qn--; } q[qn++] = fb; pthread_mutex_unlock(&qm); return 0; }
static int blend(void *d, int8_t p, void *c) { offx = *(int *)((char *)c + 0x10); return 0; }
static int rel(void *d, int8_t p) { stopq = 1; usleep(30000); return 0; }
static int alloc(void *i, void **m, uint32_t s, uint32_t a, uint32_t b, uint32_t c) { mem_t *x = calloc(1, sizeof *x); x->big = s > 3000000; if (getenv("KOOKA_WIDE_TEST") || (getenv("KOOKA_OSD") && x->big)) { x->data = malloc(s); memset(x->data, getenv("KOOKA_OSD") ? 90 : 0, s); if (getenv("KOOKA_OSD")) memset(x->data + 2048 * 1080, 128, 2048 * 540); } *m = x; mems++; return 0; } static int mfree(void *m) { mems--; return 0; }
static int o2(void *z, void **d) { *d = (void *)3; return 0; } static int c2(void *d) { return 0; } static int cr(void *d, const uint8_t *c, void **i) { *i = (void *)4; instances++; return 0; } static int ds(void *i) { instances--; return 0; }
static int init_(void *t) { return 0; } static int start_(void *d, void *c) { return 0; } static int map_(void *m, void **v) { *v = ((mem_t *)m)->data; return *v ? 0 : -1; }
static int draw(void *i, c2d_param_t *p) { if (getenv("KOOKA_WIDE_TEST")) { const char *w = getenv("KOOKA_WIDE_TEST"); if (*w == 'e') return -7; uint8_t *s = ((mem_t *)PTR(p->plane[0].frame, 0x20))->data, *d = ((mem_t *)PTR(p->out, 0x20))->data; static int once; if (!once++ && *w != 'w') for (int y = 0; y < 1080; y++) for (int x = 0; x < 1920; x++) { d[y * 2048 + x] = s[y * 2 / 3 * 1280 + x * 2 / 3]; if (!(y & 1)) d[2048 * 1080 + y / 2 * 2048 + x] = s[1280 * 720 + y / 2 * 2 / 3 * 1280 + (x / 2 * 2 / 3) * 2 + (x & 1)]; } usleep(3000); return 0; }
    const int n = ++draws; mem_t *a = PTR(p->plane[0].frame, 0x20), *b = PTR(p->out, 0x20); const int was = a->id; b->id = -1;
    if (!strcmp(mode, "hang") && n > 150) sleep(100); if (!strcmp(mode, "error") || (!strcmp(mode, "late") && n > 200)) return -5; usleep(!strcmp(mode, "slow") ? 12000 : n % 40 == 0 ? 25000 : 5000);
    if (a->id != was) torn++; b->id = was; return 0; }
static const struct { const char *n; void *f; } H[] = { {"device_open", d_open}, {"device_close", d_close}, {"display_open", di_open}, {"display_close", di_close}, {"display_aquire_plane", acq}, {"display_release_plane", rel}, {"display_register_frame_cycle_callback", reg}, {"display_push_frame", push}, {"display_plane_blending_set", blend},
    {"initialize", init_}, {"device_start", start_}, {"mem_map", map_}, {"attach_ion_mem", init_}, {"detach_ion_mem", init_}, {"attach_disp", init_}, {"detach_disp", init_}, {"mem_alloc", alloc}, {"mem_free", mfree}, {"2d_device_open", o2}, {"2d_device_close", c2}, {"2d_create_instance", cr}, {"2d_destroy_instance", ds}, {"2d_draw", draw} };
__attribute__((visibility("default"))) void *dlvsym(void *h, const char *n, const char *v) { if (!strncmp(n, "duss_hal_", 9)) for (size_t i = 0; i < sizeof H / sizeof *H; i++) if (!strcmp(H[i].n, n + 9)) return H[i].f; return NULL; }
extern void *dlsym(void *, const char *);
static void *panel(void *a) { void *on = NULL; int id = 0; while (!stopq) { usleep(10000); pthread_mutex_lock(&qm); void *n = qn ? q[0] : NULL; if (n) { memmove(q, q + 1, 5 * sizeof *q); qn--; } pthread_mutex_unlock(&qm); if (on && ((mem_t *)PTR(on, 0x20))->id != id) torn++; if (!n) continue;
        void *done = on; on = n; id = ((mem_t *)PTR(on, 0x20))->id; if (id < 0) torn++; if (id < lastshown) back++; lastshown = id; if (((mem_t *)PTR(on, 0x20))->big) shown_big++; else shown_small++; if (done) cyc(NULL, 4, done, cyc_u); } return NULL; }
static uint8_t fr[12][0x330]; static atomic_int freef[12];
static void release(void *u, void *fb) { for (int i = 0; i < 12; i++) if (fr[i] == fb) { if (freef[i]) torn += 1000; freef[i] = 1; return; } torn += 100000; }
int main(int c, char **v) { mode = v[1]; setvbuf(stdout, 0, _IONBF, 0); pthread_t t; int (*al)(void *, void **, uint32_t, uint32_t, uint32_t, uint32_t) = dlsym((void *)9, "duss_hal_mem_alloc");
    for (int i = 0; i < 12; i++) { al((void *)7, &PTR(fr[i], 0x20), 1388544, 0, 0, 0); U32(fr[i], 0x28) = 2; U32(fr[i], 0x38) = 1280; U32(fr[i], 0x3c) = 720; U32(fr[i], 0x40) = 1280; freef[i] = 1; }
    dispout_t *o = dispout_open(1, 1280, 720, 0, release, NULL); if (!o) { puts("FAIL open"); return 1; } pthread_create(&t, 0, panel, 0); srand(1); int id = 0;
    struct timespec T; clock_gettime(CLOCK_MONOTONIC, &T); for (int k = 0; k < 600; k++) { id++; int f = -1; for (int i = 0; i < 12 && f < 0; i++) if (freef[i]) f = i; if (f < 0) { starved++; } else { freef[f] = 0; ((mem_t *)PTR(fr[f], 0x20))->id = id; if (dispout_push(o, fr[f])) freef[f] = 1; }
        T.tv_nsec += 9000000 + rand() % 2000000; if (k % 100 == 50) T.tv_nsec -= 9000000 * 3; if (T.tv_nsec >= 1000000000) { T.tv_nsec -= 1000000000; T.tv_sec++; } if (T.tv_nsec < 0) { T.tv_nsec += 1000000000; T.tv_sec--; } clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &T, 0); }
    const int x = offx; dispout_close_checked(o); int held = 0; for (int i = 0; i < 12; i++) held += !freef[i];
    printf("RESULT %s: mixed up %d, back in time %d, whole panel %d, small %d, place %d, no free frame %d, instances %d, memories %d, last %d of 600\n", mode, torn, back, shown_big, shown_small, x, starved, instances, mems, lastshown); return 0; }
