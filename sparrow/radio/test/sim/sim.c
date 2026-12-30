/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* The radio chip as far as Kookaburra uses it, for tests on a PC: the two real programs (ap.bin, l1c-*.bin) run in emulated processors, against a model of the registers.
 * What goes to the antenna is worked out here from the amplifier's own switches, not from what the programs say about it.
 *   sim AP L1C SOCKET CTL LOG [RXFILE]     CTL: a file with lines "ms what value"; LOG: one line for every time the amplifier was on */
#define _GNU_SOURCE
#include <unicorn/unicorn.h>
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <math.h>
#include "../../include/fpvos_l1c_lite.h"
#include "../../include/fpvos_tx_pwr.h"
#include "blobs.inc"
#define CK(e) do { uc_err r_ = (e); if (r_) { fprintf(stderr, "sim: %s: %s\n", #e, uc_strerror(r_)); exit(1); } } while (0)
static uint64_t T; static double Tf;                       /* 122.88 MHz ticks */
#define MS(x) ((uint64_t)((x) * 122880.0))
static uint8_t *shm, *sram, *l1c_d, *l1c_i, *ap_d, *ap_i, *dsp;
static uc_engine *ap, *l1c; static uint32_t *regs[0x200]; static FILE *lg; static int verbose;
static uint32_t *R(uint32_t a) { const uint32_t p = (a >> 20) & 0x1ff; if (!regs[p]) regs[p] = calloc(1u << 18, 4); return &regs[p][(a & 0xfffff) >> 2]; }
static uint8_t *ram(uint32_t a) {
    if (a >= 0x73000000u && a < 0x73400000u) return shm + (a - 0x73000000u); if (a >= 0x61000000u && a < 0x61200000u) return sram + (a - 0x61000000u);
    if (a >= 0x71200000u && a < 0x71300000u) return l1c_d + (a - 0x71200000u); fprintf(stderr, "sim: DMA to %08x\n", a); exit(1); }
static int16_t *rx; static size_t rx_n; static uint64_t rx_at;
/* ---- a VTX (SIM_VTX=DIR): it knows the calls by their samples, from the files in DIR, and answers with what a real one sent: SIM_N nothing, SIM_A in bind mode, SIM_S being looked for, SIM_B video. "press": its bind button, "off": switched off, "vid": which file is its own */
static struct { uint64_t h; int set; char who[16]; } KN[512]; static int nk; static struct { const char *dir; int16_t *w[4]; size_t n[4]; int st, now; uint64_t back, heard; int set; char who[16]; int press, off, shown; } VX;
static uint64_t fnv(const int16_t *p) { uint64_t h = 1469598103934665603ull; for (int i = 0; i < 30720; i++) { h ^= (uint16_t)p[i]; h *= 1099511628211ull; } return h; }
static void learn(void) { nk = 0; DIR *d = opendir(VX.dir); if (!d) return; struct dirent *e; while ((e = readdir(d))) { if (strncmp(e->d_name, "calls-", 6)) continue; char p[600]; snprintf(p, sizeof p, "%s/%s", VX.dir, e->d_name); FILE *f = fopen(p, "rb"); if (!f) continue; uint32_t h[4]; if (fread(h, 4, 4, f) == 4) for (uint32_t k = 0; k < h[1] * 32 && nk < 512; k++) { static int16_t b[30720]; if (fseek(f, 16 + (long)k * h[3] * 4, SEEK_SET) || fread(b, 2, 30720, f) != 30720) break; KN[nk].h = fnv(b); KN[nk].set = (int)(k / 32) + (h[1] == 5 ? 10 : h[1] == 1 ? 20 : 0); snprintf(KN[nk].who, 9, "%s", e->d_name + 6); nk++; } fclose(f); } closedir(d); }
static void vtx_call(const int16_t *p) { if (!VX.dir) return; const uint64_t h = fnv(p); int k = 0; for (int t = 0; t < 2; t++) { for (k = 0; k < nk && KN[k].h != h; k++) {} if (k < nk) break; learn(); } if (k == nk) { fprintf(lg, "VTX %.0f a call that nobody knows\n", (double)T / 122880); return; } if (VX.set != KN[k].set || strcmp(VX.who, KN[k].who)) fprintf(lg, "VTX %.0f hears set %d of %s\n", (double)T / 122880, KN[k].set, KN[k].who); VX.set = KN[k].set; strcpy(VX.who, KN[k].who); VX.heard = T; }
static int16_t *vtx_rx(size_t *n) { static const char *mine; if (!mine) mine = getenv("SIM_ID") ? getenv("SIM_ID") : ""; int a = 0; const int on = T - VX.heard < MS(40); const int m = !strncmp(VX.who, mine, 8) || VX.set >= 10;
    if (VX.off) VX.st = VX.st > 1 ? 1 : VX.st; else if (VX.press && VX.st < 5) { VX.press = 0; VX.st = 5; } else if (VX.st == 5) { if (on && VX.set == 20) a = 1; if (on && VX.set == 10) { VX.st = 6; VX.back = T + MS(300); } } else if (VX.st == 6) { if (T > VX.back) VX.st = 1; } else if (VX.st == 1 && on && m) { if (VX.set == 0 || VX.set == 11 || VX.set == 13) a = 2; else if (VX.set == 1 || VX.set == 12 || VX.set == 14) a = 3; }
    if (a != VX.now) { fprintf(lg, "VTX %.0f state %d answers %d\n", (double)T / 122880, VX.st, a); VX.now = a; } *n = VX.n[a]; return VX.w[a]; }
/* ---- faults, from the control file ---- */
static struct { int pa_stuck, l1c_dead, ap_dead, usb_gone, rx_off; double pa0, pa1, die; int adc_dead, adc_hold, adc_open; double off; } F = { 0, 0, 0, 0, 0, 45, 46, 60 }; /* adc_dead: no reading is ever finished again; adc_hold N: input N gives the same number for ever; adc_open N: input N has no sensor; off: the sensors tell that much more than the normal program did */
static char ctl[256]; static struct { double ms; char what[24]; double v; int done; } acts[64]; static int nact; static off_t ctl_size = -1;
static void ctl_read(void) { FILE *f = fopen(ctl, "r"); if (!f) return; fseek(f, 0, SEEK_END); const off_t n = ftell(f); if (n == ctl_size) { fclose(f); return; } ctl_size = n; rewind(f); int k = 0; double a, v; char w[24]; while (k < 64 && fscanf(f, "%lf %23s %lf", &a, w, &v) == 3) { if (k >= nact) { acts[k].ms = a < 0 ? (double)T / 122880 : a; strcpy(acts[k].what, w); acts[k].v = v; acts[k].done = 0; } k++; } nact = k; fclose(f); }
static void temps(void) { *(int16_t *)(sram + 0x53c) = (int16_t)F.pa0; *(int16_t *)(sram + 0x540) = (int16_t)F.pa1; *(int16_t *)(sram + 0x6d4) = (int16_t)(F.die * 10); }
static void ctl_do(void) { ctl_read(); for (int i = 0; i < nact; i++) if (!acts[i].done && T >= MS(acts[i].ms)) { acts[i].done = 1; const char *w = acts[i].what; const double v = acts[i].v; fprintf(lg, "FAULT %.3f %s %g\n", (double)T / 122880, w, v);
    if (!strcmp(w, "pa_stuck")) F.pa_stuck = (int)v; else if (!strcmp(w, "l1c_dead")) F.l1c_dead = (int)v; else if (!strcmp(w, "ap_dead")) F.ap_dead = (int)v; else if (!strcmp(w, "usb_gone")) F.usb_gone = (int)v; else if (!strcmp(w, "rx_off")) F.rx_off = (int)v;
    else if (!strcmp(w, "pa0")) F.pa0 = v; else if (!strcmp(w, "pa1")) F.pa1 = v; else if (!strcmp(w, "die")) F.die = v; else if (!strcmp(w, "adc_dead")) F.adc_dead = (int)v; else if (!strcmp(w, "adc_hold")) F.adc_hold = (int)v; else if (!strcmp(w, "adc_open")) F.adc_open = (int)v; else if (!strcmp(w, "off")) F.off = v; else if (!strcmp(w, "press")) VX.press = (int)v; else if (!strcmp(w, "off_")) VX.off = (int)v; else if (!strcmp(w, "quit")) { fflush(lg); exit(0); }
    else if (!strcmp(w, "amt")) shm[0x5000 + FPVOS_TX_AMT_FLAGS_OFF] = (uint8_t)v;
    else fprintf(lg, "UNKNOWN %s\n", w); temps(); fflush(lg); } }
/* ---- the amplifier, and what is on air ---- */
static struct { int pa, chain, gate; uint64_t on, air0; uint32_t gain, addr, nsamp, dig; double rms, rate; } A; static uint64_t n_air, n_pa; static uint32_t txq[8]; static unsigned txq_r, txq_w;
static void bank1(uint32_t v, uint64_t t) {
    const int f0 = (v >> 2 & 7) == 5, f1 = (v >> 5 & 7) == 5, on = f0 || f1;
    if (!on && A.pa && F.pa_stuck) return;                 /* the switch does not let go: the register keeps what is really there */
    *R(0x5200c814) = v & 0xffu;
    if (on && !A.pa) { A.pa = 1; A.on = t; n_pa++; } else if (!on && A.pa) { A.pa = 0; fprintf(lg, "PA %.4f %.4f gain %u dig %u rms %.1f samples %u bank2 %02x\n", (double)A.on / 122880, (double)(t - A.on) / 122880, A.gain, A.dig, A.rms, A.nsamp, *R(0x5200c818) & 255); fflush(lg); } }
static void spi_word(uint32_t w) { static uint32_t bank; const uint32_t r = w >> 8 & 0x7f, v = w & 255; if (w == 0x780) return; if (r == 0x7c) bank = v; else if (!bank && r == 0x17) A.gain = v; else if (!bank && (r == 0x10)) A.chain = v == 7; }
/* The sequencer: a list of waits and switches, each done after its own wait */
static struct { int run, i; uint64_t next; uint32_t p[64]; } Q;
static void q_begin(void) { for (int i = 0; i < 64; i++) Q.p[i] = *R(0x5200d000u + 4u * (uint32_t)i); if (Q.run && A.pa) fprintf(lg, "CUT %.4f a new program over a running one with the amplifier on\n", (double)T / 122880); Q.run = 1; Q.i = 0; Q.next = T; }
static void q_step(void) { while (Q.run) { const uint32_t w = Q.p[Q.i], op = w >> 24; uint64_t at = Q.next + (op >= 0x90 ? 0 : (w & 0xffff)); if (at > T) return; Q.next = at;
    if (op == 0x10 || Q.i == 63) { Q.run = 0; return; }
    if (op == 0x29) bank1(w >> 16 & 255, at); else if (op == 0x2a || op == 0x21) *R(0x5200c818) = w >> 16 & 255;
    else if (op >= 0x90 && op < 0x98) { const uint32_t n = (w >> 19 & 0x3f) + 2, o = w & 0xffff; if (w >> 25 & 1 || 1) for (uint32_t k = 0; k < n; k++) if (w >> 25 & 3) spi_word(*R(0x5200d800u + 4u * (o + k))); Q.next += 8 * n; }
    else if ((w & 0xff030000u) == 0x30010000u && (w >> 20 & 1)) { A.gate = 1; A.air0 = at; A.nsamp = 0; if (txq_r != txq_w) { const uint32_t *d = (const uint32_t *)ram(txq[txq_r++ & 7]); A.nsamp = d[35] & 0x3ffffu; A.addr = 0x73100000u + d[33] * 8; A.dig = d[16] & 0x1ff; A.rate = d[12] / 536870912. * 247e6 / 16; double e = 0; const int16_t *p = (const int16_t *)ram(A.addr); for (uint32_t k = 0; k < 2 * A.nsamp; k++) e += (double)p[k] * p[k]; A.rms = A.nsamp ? sqrt(e / A.nsamp) : 0; vtx_call(p);
            const char *dump = getenv("SIM_TXDUMP"); if (dump && n_air < 80) { FILE *f = fopen(dump, n_air ? "ab" : "wb"); fwrite(p, 4, A.nsamp, f); fclose(f); } if (txq_r != txq_w) txq_r++; /* the flush behind it */ } n_air++; }
    else if ((w & 0xff030000u) == 0x30000000u && (w >> 20 & 1)) { fprintf(lg, "AIR %.4f %.4f pa %d chain %d samples %u rate %.0f\n", (double)A.air0 / 122880, (double)(at - A.air0) / 122880, A.pa, A.chain, A.nsamp, A.rate); A.gate = 0; }
    Q.i++; } }
/* ---- what is received: the ring of four antennas ---- */
static uint64_t d2_t0; static uint32_t d2_n, d2_base; 
static void d2(void) { if (!(*R(0x52110024)) || !(*R(0x521100d0)) || F.rx_off) return; if (VX.dir) rx = vtx_rx(&rx_n); const uint64_t want = (uint64_t)((double)(T - d2_t0) * 22.4e6 / 122.88e6); while (d2_n < want) { const uint32_t o = d2_n % 44800u; static const int g[4] = { 256, 128, 64, 90 };
    for (int l = 0; l < 4; l++) { int16_t *p = (int16_t *)(shm + 0x2f0000 + (size_t)l * 179200u + o * 4u); if (rx) { p[0] = (int16_t)(rx[2 * (rx_at % rx_n)] * g[l] >> 8); p[1] = (int16_t)(rx[2 * (rx_at % rx_n) + 1] * g[l] >> 8); } else { p[0] = (int16_t)((d2_n * 2654435761u >> 22) - 512) * g[l] / 256; p[1] = (int16_t)(d2_n & 1023) - 512; } }
    if (A.gate && A.pa) for (int l = 0; l < 4; l++) { int16_t *p = (int16_t *)(shm + 0x2f0000 + (size_t)l * 179200u + o * 4u); p[0] = 40; p[1] = 0; }
    d2_n++; rx_at++; } *R(0x521100e4) = d2_n; }
/* ---- USB: the device side by its registers, the goggles' side over a socket ---- */
struct msg { uint32_t type, id, len; }; enum { M_IN = 1, M_OUT = 2, M_CANCEL = 3, M_DONE = 4 };
static int srv = -1, cl = -1; static uint32_t ev_i, ev_n; static struct { int busy; uint32_t trb; uint64_t ready; } E[4];
static struct { uint32_t id, len, fill; uint8_t *b; } U[256]; static int nu; static struct { uint32_t id, len; uint8_t *b; } O[64]; static int no;
static void event(uint32_t e) { uint32_t *p = (uint32_t *)ram(*R(0x4900c400)); p[ev_i++ & 255] = e; ev_n++; }
static void epdone(int ep) { E[ep].busy = 0; event((uint32_t)ep << 1 | 1u << 6); }
static void say(uint32_t t, uint32_t id, const void *d, uint32_t n) { struct msg m = { t, id, n }; if (cl < 0) return; uint8_t *b = malloc(sizeof m + n); memcpy(b, &m, sizeof m); if (n) memcpy(b + sizeof m, d, n); size_t o = 0; while (o < sizeof m + n) { ssize_t k = send(cl, b + o, sizeof m + n - o, MSG_NOSIGNAL); if (k <= 0) { if (k < 0 && (errno == EAGAIN || errno == EINTR)) { usleep(50); continue; } break; } o += (size_t)k; } free(b); }
static uint8_t ib[1 << 22]; static size_t ihave;
static void sock(void) {
    if (cl < 0) { cl = accept(srv, NULL, NULL); if (cl < 0) return; fcntl(cl, F_SETFL, O_NONBLOCK); int z = 1 << 22; setsockopt(cl, SOL_SOCKET, SO_SNDBUF, &z, sizeof z); ihave = 0; }
    ssize_t k; while (ihave < sizeof ib && (k = recv(cl, ib + ihave, sizeof ib - ihave, 0)) != 0) { if (k < 0) break; ihave += (size_t)k; }
    if (k == 0) { close(cl); cl = -1; for (int i = 0; i < nu; i++) free(U[i].b); nu = 0; for (int i = 0; i < no; i++) free(O[i].b); no = 0; return; }
    size_t p = 0; while (ihave - p >= sizeof(struct msg)) { struct msg m; memcpy(&m, ib + p, sizeof m); const size_t d = m.type == M_OUT ? m.len : 0; if (ihave - p < sizeof m + d) break; p += sizeof m;
        if (m.type == M_IN && nu < 256) { U[nu].id = m.id; U[nu].len = m.len; U[nu].fill = 0; U[nu].b = malloc(m.len); nu++; }
        else if (m.type == M_OUT && no < 64) { O[no].id = m.id; O[no].len = m.len; O[no].b = malloc(m.len + 1); memcpy(O[no].b, ib + p, m.len); no++; }
        else if (m.type == M_CANCEL) { for (int i = 0; i < nu; i++) if (U[i].id == m.id) { say(M_DONE, m.id, U[i].b, U[i].fill); free(U[i].b); memmove(&U[i], &U[i + 1], (size_t)(nu - i - 1) * sizeof U[0]); nu--; break; } }
        p += d; }
    if (p) { memmove(ib, ib + p, ihave - p); ihave -= p; } }
static int boot = 0; static uint64_t boot_t;
static void usb(void) {
    if (F.usb_gone) return;
    if (boot == 0 && (*R(0x4900c704) >> 31) && E[0].busy && *R(0x4900c400)) { *R(0x4900c70c) = 4; event(1u | 2u << 8); boot = 1; boot_t = T + MS(1); }
    else if (boot == 1 && T > boot_t && E[0].busy) { uint32_t *t = (uint32_t *)ram(E[0].trb); uint8_t *s = ram(t[0]); const uint8_t set[8] = { 0, 9, 1, 0, 0, 0, 0, 0 }; memcpy(s, set, 8); epdone(0); boot = 2; boot_t = T + MS(1); }
    else if (boot == 2 && T > boot_t) { event(1u << 1 | 3u << 6); boot = 3; }
    else if (boot == 3 && E[1].busy) { epdone(1); boot = 4; fprintf(lg, "USB %.3f ready\n", (double)T / 122880); fflush(lg); }
    if (E[2].busy && no) { uint32_t *t = (uint32_t *)ram(E[2].trb); const uint32_t room = t[2] & 0xffffffu, n = O[0].len < room ? O[0].len : room; memcpy(ram(t[0]), O[0].b, n); /* one TRB takes one transfer: a longer one goes on in the next */
        t[2] = room - n; t[3] &= ~1u; if (n < O[0].len) { memmove(O[0].b, O[0].b + n, O[0].len - n); O[0].len -= n; } else { say(M_DONE, O[0].id, NULL, 0); free(O[0].b); memmove(&O[0], &O[1], (size_t)(no - 1) * sizeof O[0]); no--; } epdone(2); }
    if (E[3].busy && T >= E[3].ready) { uint32_t *t = (uint32_t *)ram(E[3].trb); uint32_t len = t[2] & 0xffffffu; const uint8_t *s = len ? ram(t[0]) : NULL; uint32_t room = 0; for (int i = 0; i < nu; i++) room += U[i].len - U[i].fill;
        if (nu && room >= len) { const int shrt = len % 1024 != 0 || !len; do { const uint32_t k = len < U[0].len - U[0].fill ? len : U[0].len - U[0].fill; if (k) memcpy(U[0].b + U[0].fill, s, k); U[0].fill += k; s += k; len -= k; if (U[0].fill == U[0].len || (!len && shrt)) { say(M_DONE, U[0].id, U[0].b, U[0].fill); free(U[0].b); memmove(&U[0], &U[1], (size_t)(nu - 1) * sizeof U[0]); nu--; } } while (len); t[2] = 0; t[3] &= ~1u; epdone(3); } } }
/* ---- registers ---- */
static uint8_t rfic_r[2][256]; static uint32_t aadc_done, aadc_got; /* inputs 0..11 measure only when bit 0 of 0xdc is written, those chosen in both 0x44 and 0x48 */
static uint64_t rd(uc_engine *u, uint64_t off, unsigned size, void *base) {
    const uint32_t a = (uint32_t)(uintptr_t)base + (uint32_t)off; uint32_t v = *R(a);
    if (a == 0x52000028u) return v; if (a == 0x48058180u) return 1; if (a == 0x40004028u || a == 0x40004020u) return v | 0x80000000u;
    if (a == 0x521100e4u) { d2(); return *R(a); } if (a == 0x4900c120u) return 0x5533280au; if (a == 0x4900c70cu) return v | 1u << 22; if (a == 0x4900c40cu) return ev_n * 4;
    if (a >= 0x52008800u && a < 0x52009800u) { const uint32_t p = a >= 0x52009000u, o = (a - 0x52008800u) & 0x7ff; if (o == 0x44) return 6; if (o == 0x18) { const uint32_t r = *R(0x52008814u + p * 0x800u) >> 8 & 0x7f; return r == 2 ? 0x20 | 16 : rfic_r[p][r]; } }
    if ((a & 0xfffff000u) == 0x48046000u) { const uint32_t o = a & 0xfff; const char *mode = getenv("SIM_AADC"); static uint64_t cal; if (o == 0xd4 && !(mode && !strcmp(mode, "stuck"))) *R(a) &= ~0x10u; if (o == 0x50) return F.adc_dead ? 0 : aadc_done; (void)cal;
        int c = o >= 0x58 && o < 0x70 ? (int)(o - 0x58) / 2 : o >= 0x88 && o < 0x92 ? (int)(o - 0x70) / 2 : -1; if (c >= 0) { if (c < 12 && !(aadc_got >> c & 1)) return 0; const uint32_t on = c < 12 ? 1 : *R(0x48046084u) >> (c - 12) & 1; if (!on || *R(0x480460d0u) != 0x410a5u) return 0; if (F.adc_hold == c && c) return 700; if (F.adc_open == c && c) return 1023; double x = 200 + 37 * c; if (c == 4 || c == 5) { const double t = c == 5 ? F.pa0 + F.off : F.pa1 + F.off, q = exp(3517.3 * (1 / (t + 273.15) - 1 / 298.15) + 1.5698); x = 1024 * q / (1 + q); } if (c >= 12) x = 650 - 3.376 * F.die + (c - 14); return (uint32_t)lrint(x + ((T >> 9) % 3) - 1) & 0x3ff; }
        return *R(a); }
    (void)u; (void)size; return v; }
static void wr(uc_engine *u, uint64_t off, unsigned size, uint64_t val, void *base) {
    const uint32_t a = (uint32_t)(uintptr_t)base + (uint32_t)off; uint32_t v = (uint32_t)val; (void)u; if (size != 4) { fprintf(stderr, "sim: %u-byte write to %08x\n", size, a); }
    if (a == 0x52000130u) { if (v & 1) { const uint64_t s = T / 122880u; *R(0x52000028u) = (uint32_t)(s & 1023) << 20 | (uint32_t)(T % 122880u); } return; }
    if (a == 0x5200c814u) { q_step(); bank1(v, T); return; }
    if (a == 0x48046054u) { aadc_done &= ~v; return; } if (a == 0x480460dcu) { const char *m = getenv("SIM_AADC"); if ((v & 1) && (*R(0x48046048u) >> 24 & 1) && !(m && !strcmp(m, "bit0") && (v & 4) && !(*R(0x480460d4u) & 1)) && !(m && !strcmp(m, "never") && (v & 4))) { aadc_done |= 1u << 24; aadc_got = *R(0x48046044u) & *R(0x48046048u) & 0xfff; } *R(a) = v & ~1u; return; }
    if (a == 0x52000810u && v == 1) { *R(a) = v; if (*R(0x52000818u) == 0xffffffffu) q_begin(); return; } if (a == 0x52000810u && !v) { q_step(); if (Q.run && (A.pa || A.gate)) fprintf(lg, "CUT %.4f sequencer stopped with the amplifier on\n", (double)T / 122880); Q.run = 0; }
    if (a == 0x52087064u) { const uint32_t w = *R(0x52087054u); static uint32_t idx; for (uint32_t k = 0; k < v; k++) txq[txq_w++ & 7] = w + (idx++ & 7) * 144u; return; }
    if (a == 0x521100d0u && v) { d2_t0 = T; d2_n = 0; d2_base = 0; *R(0x521100e4u) = 0; }
    if (a == 0x4900c40cu) { if (v == 4 && ev_n) ev_n--; return; } if (a == 0x4900c704u) v &= ~(1u << 30);
    if (a >= 0x4900c800u && a < 0x4900c840u && (a & 15) == 12) { const uint32_t ep = (a - 0x4900c800u) >> 4, c = v & 15; if (c == 6) { E[ep].busy = 1; E[ep].trb = *R(a - 8); const uint32_t len = ((uint32_t *)ram(E[ep].trb))[2] & 0xffffffu; E[ep].ready = T + (uint64_t)(len * .35) + 400; v = (ep + 1) << 16; } else if (c == 8) { E[ep].busy = 0; } v &= ~(1u << 10); *R(a) = v & ~0xf000u; return; }
    if (a >= 0x52008800u && a < 0x52009800u && ((a - 0x52008800u) & 0x7ff) == 0x14 && !(v & 0x8000)) { const uint32_t p = a >= 0x52009000u; rfic_r[p][v >> 8 & 0x7f] = (uint8_t)v; if (p) spi_word(v & 0x7fff); }
    *R(a) = v; }
static uint64_t ppb_r(uc_engine *u, uint64_t off, unsigned s, void *b) { (void)u; (void)s; (void)b; if (off == 0x1004) return (uint32_t)(Tf * 416 / 122.88); if (off == 0xed80) return 0; return 0; }
static void ppb_w(uc_engine *u, uint64_t off, unsigned s, uint64_t v, void *b) { (void)u; (void)off; (void)s; (void)v; (void)b; }
static bool bad(uc_engine *u, uc_mem_type t, uint64_t a, int s, int64_t v, void *d) { uint32_t pc = 0, lr = 0; uc_reg_read(u, UC_ARM_REG_PC, &pc); uc_reg_read(u, UC_ARM_REG_LR, &lr); fprintf(stderr, "sim: %s: access %d to %08llx size %d value %llx, pc %08x lr %08x\n", (char *)d, t, (unsigned long long)a, s, (long long)v, pc, lr); fprintf(lg, "CRASH %s %08llx pc %08x\n", (char *)d, (unsigned long long)a, pc); fflush(lg); return false; }
static uc_engine *core(const char *name, uint8_t *itcm, size_t in, uint8_t *dtcm) { uc_engine *u; CK(uc_open(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS, &u)); CK(uc_ctl_set_cpu_model(u, UC_CPU_ARM_CORTEX_M7));
    CK(uc_mem_map_ptr(u, 0, in, UC_PROT_ALL, itcm)); CK(uc_mem_map_ptr(u, 0x20000000, 0x100000, UC_PROT_ALL, dtcm)); CK(uc_mem_map_ptr(u, 0x73000000, 0x400000, UC_PROT_ALL, shm)); CK(uc_mem_map_ptr(u, 0x61000000, 0x200000, UC_PROT_ALL, sram)); CK(uc_mem_map_ptr(u, 0x72000000, 0x80000, UC_PROT_ALL, dsp));
    if (dtcm == ap_d) { CK(uc_mem_map_ptr(u, 0x71200000, 0x100000, UC_PROT_ALL, l1c_d)); } for (uint32_t b = 0x40000000u; b < 0x54000000u; b += 0x1000000u) CK(uc_mmio_map(u, b, 0x1000000, rd, (void *)(uintptr_t)b, wr, (void *)(uintptr_t)b));
    CK(uc_mmio_map(u, 0xe0000000, 0x100000, ppb_r, NULL, ppb_w, NULL)); uc_hook h; CK(uc_hook_add(u, &h, UC_HOOK_MEM_INVALID | UC_HOOK_INSN_INVALID, bad, (void *)name, 1, 0)); return u; }
static size_t load(const char *f, uint8_t *to, size_t max) { FILE *i = fopen(f, "rb"); if (!i) { perror(f); exit(1); } const size_t n = fread(to, 1, max, i); fclose(i); return n; }
int main(int c, char **v) {
    if (c < 6) return 2; signal(SIGPIPE, SIG_IGN); verbose = getenv("SIM_V") != NULL; strcpy(ctl, v[4]); lg = fopen(v[5], "w"); setvbuf(lg, NULL, _IOLBF, 0);
    void *m = mmap(NULL, 0x1000000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); shm = m; sram = shm + 0x400000; l1c_d = sram + 0x200000; ap_d = l1c_d + 0x100000; l1c_i = ap_d + 0x100000; ap_i = l1c_i + 0x100000; dsp = ap_i + 0x100000;
    load(v[1], ap_i + 0x400, 163840); load(v[2], l1c_i, 65536); make_synthetic_blobs(shm, shm + 0x2800, shm + 0x5000); temps();
    if (c > 6) { FILE *f = fopen(v[6], "rb"); fseek(f, 0, SEEK_END); rx_n = (size_t)ftell(f) / 4; rewind(f); rx = malloc(rx_n * 4); if (fread(rx, 4, rx_n, f) != rx_n) return 1; fclose(f); }
    if (getenv("SIM_VTX")) { VX.dir = getenv("SIM_VTX"); VX.st = getenv("SIM_ID") ? 1 : 0; static const char *const e_[4] = { "SIM_N", "SIM_A", "SIM_S", "SIM_B" }; for (int i = 0; i < 4; i++) { FILE *f = fopen(getenv(e_[i]), "rb"); fseek(f, 0, SEEK_END); VX.n[i] = (size_t)ftell(f) / 4; fclose(f); const int d = open(getenv(e_[i]), O_RDONLY); VX.w[i] = mmap(NULL, VX.n[i] * 4, PROT_READ, MAP_PRIVATE, d, 0); } }
    srv = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0); struct sockaddr_un sa = { .sun_family = AF_UNIX }; strcpy(sa.sun_path, v[3]); unlink(v[3]); if (bind(srv, (void *)&sa, sizeof sa) || listen(srv, 4)) { perror("bind"); return 1; }
    ap = core("ap", ap_i, 0x100000, ap_d); l1c = core("l1c", l1c_i, 0x100000, l1c_d);
    uint32_t pa, pl, x; x = *(uint32_t *)(ap_i + 0x400); uc_reg_write(ap, UC_ARM_REG_SP, &x); pa = *(uint32_t *)(ap_i + 0x404); x = *(uint32_t *)l1c_i; uc_reg_write(l1c, UC_ARM_REG_SP, &x); pl = *(uint32_t *)(l1c_i + 4);
    const uint64_t SL = 400; const double DT = (double)SL * 122.88 / 416; uint64_t n = 0; struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0); const double most = getenv("SIM_MS") ? atof(getenv("SIM_MS")) : 1e12;
    for (;; n++) {
        if (!F.l1c_dead) { uc_err e = uc_emu_start(l1c, pl | 1, 0xfffffffe, 0, SL); uc_reg_read(l1c, UC_ARM_REG_PC, &pl); if (e) { fprintf(stderr, "sim: radio core stopped: %s at %08x\n", uc_strerror(e), pl); return 1; } }
        if (!F.ap_dead) { uc_err e = uc_emu_start(ap, pa | 1, 0xfffffffe, 0, SL); uc_reg_read(ap, UC_ARM_REG_PC, &pa); if (e) { fprintf(stderr, "sim: USB core stopped: %s at %08x\n", uc_strerror(e), pa); return 1; } }
        Tf += DT; T = (uint64_t)Tf; q_step(); d2(); usb(); if (n % 8 == 0) sock();
        if (n % 2000 == 0) { ctl_do(); if ((double)T / 122880 > most) break; if (A.pa && T - A.on > MS(5)) { fprintf(lg, "HELD %.4f amplifier on for %.1f ms\n", (double)T / 122880, (double)(T - A.on) / 122880); } }
        if (verbose && n % 800000 == 0) { clock_gettime(CLOCK_MONOTONIC, &t1); fprintf(stderr, "sim: %.0f ms, %.1f s real, pc %08x %08x, heartbeat %u, state %u\n", (double)T / 122880, (double)(t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9, pa, pl, ((uint32_t *)l1c_d)[2], ((uint32_t *)l1c_d)[3]); }
    }
    fprintf(lg, "END %.1f calls %llu\n", (double)T / 122880, (unsigned long long)n_air); return 0; }
