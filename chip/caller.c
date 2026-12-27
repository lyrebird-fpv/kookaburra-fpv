// SPDX-License-Identifier: GPL-2.0-only
// Runs on the goggles' Wi-Fi chip (UWE5622, Cortex-M). Calls a VTX the way GX goggles do: every 7.163 ms a packet with the next number in it, for a number of places given beforehand, then it ends.
// Like beat.c, but it puts every packet together from a recipe (src/recipe.h), because 32 different packets of 17.8 KB do not fit. The addresses belong to the one version of the chip's software that the sender checks for.
typedef unsigned int u32; typedef unsigned short u16; typedef unsigned char u8; typedef volatile unsigned char vu8; typedef volatile u32 vu32;
#define FN(a) ((a) | 1u)
#define CLOCK (*(vu32 *)0x40080200u)                                                   // microseconds
#define BUF 0x40310000u                                                                 // the packet as it goes out; block 39 of the chip's packet store
#define S ((volatile struct state *)0x403147d8u)                                        // block 50 on: state, then the recipes
#define E ((const struct fixed *)0x1e0460u)                                             // in the chip's cached memory: read for every symbol
#define WORDS 4454u
#define LOG 256u
struct state { u32 desc, orig, n, stop, done, next, gap, slot, total, late, tick, unit, isr, warn, sent, take, spin, worst, ready, symbols, every, have, bits, past; u32 log[LOG], L[17], LP[6][17], start[]; };   // host: n (packets sent before), slot, gap, total, every; start: the packet's first words, equal in all 32 (ready of them, then have/bits/past for what follows), then the recipes, symbols x 5 words each
struct fixed { u32 w[127], C[17]; const u32 *tab[40]; u8 off[40], len[40]; };
typedef int (*f1)(u32); typedef int (*f2)(u32, u32); typedef int (*f4)(u32, u32, u32, u32);
#define STATE(b) (*(vu32 *)(0x18e080u + 0x34u + 8u * (b)))
static void nap(u32 t) { ((f1)(*(u32 *)(0x11fc90u + 0x204u)))(t); }
static u32 ipsr(void) { u32 v; __asm__ volatile("mrs %0, ipsr" : "=r"(v)); return v; }

struct pen { u32 *o; const u32 *w, *end; u32 have, bits, i; };                          // puts 540 bits after 540 bits, 32 at a time, with the scrambling taken out
static __attribute__((always_inline)) inline void put(struct pen *p, u32 v) { volatile u32 *o = (volatile u32 *)p->o; if (p->i >= 6u && p->i < WORDS) *o = v ^ *p->w; p->o++; p->i++; if (++p->w == p->end) p->w = E->w; }
static void __attribute__((noinline, section(".two"))) symbol(struct pen *p, const u32 *x) {
  u32 have = p->have, bits = p->bits, k; for (k = 0; k < 17u; k++) { u32 v = x[k], n = k == 16u ? 28u : 32u;
    have |= bits < 32u ? v << bits : 0u; if (bits + n >= 32u) { put(p, have); have = bits ? v >> (32u - bits) : 0u; bits = bits + n - 32u; } else bits += n; }
  p->have = have; p->bits = bits;
}
// The packet for a place, for the scrambler as packet number n finds it: 142560 steps further on for every packet before it, which is 10 places in the table of 32-step words.
static void __attribute__((noinline, section(".two"))) cook(u32 slot, u32 n) {
  const u32 all = S->symbols, ready = S->ready; const volatile u32 *r = S->start + ready + 5u * all * (slot % 32u);
  struct pen p; p.o = (u32 *)BUF; p.w = E->w + (n % 127u) * 10u % 127u; p.end = E->w + 127; p.i = 0; u32 x[17], y, g, k, past = S->past; for (k = 0; k < ready; k++) put(&p, S->start[k]); p.have = S->have; p.bits = S->bits;
  for (y = 0; y < all; y++) {
    for (k = 0; k < 17u; k++) x[k] = E->C[k];
    u32 v = 0; for (g = 0; g < 40u; g++) {
      if (g < 38u) { if (!(g & 7u)) v = *r++; } else if (g == 38u) v = past;
      const u32 q = v & 15u; v >>= 4; if (!q) continue;                                   // row 0 would be empty, so it is not there
      u32 m = E->len[g]; const u32 *t = E->tab[g] + (q - 1u) * m; u32 *a = x + E->off[g];
      while (m >= 4u) { a[0] ^= t[0]; a[1] ^= t[1]; a[2] ^= t[2]; a[3] ^= t[3]; a += 4; t += 4; m -= 4; }
      while (m--) *a++ ^= *t++; }
    past = x[16] >> 22 & 63u; symbol(&p, x); }
  for (k = 0; k < 17u; k++) { x[k] = S->L[k]; for (g = 0; g < 6u; g++) if (past >> g & 1u) x[k] ^= S->LP[g][k]; }
  symbol(&p, x); if (p.i < WORDS) put(&p, p.have);
}
static void prepare(void) { const u32 a = CLOCK; cook(S->slot, S->n); const u32 t = CLOCK - a; S->take = t; }
// The chip only starts packets that are marked as ready (1 in these two bits), and marks them differently once they are sent. Its own repeat sets the mark again in the same way.
static void fire(void) { const u32 d = S->desc; *(vu8 *)(d + 3u) = (u8)((*(vu8 *)(d + 3u) & ~0x60u) | 0x20u); S->log[S->sent % LOG] = CLOCK; ((f1)FN(0x167186u))(d); }
static void step(void) { const u32 e = S->every; S->slot += e; S->next += e * S->gap + (S->slot % 18u < e); }   // 7163.055 us: one more now and then
int __attribute__((section(".sent"))) sent(u32 q, u32 b, u32 ev) {                       // takes the place of the chip's own "test packet was sent"
  const u32 d = *(u32 *)(ev + 8u);
  if (d != S->desc || !d || (*(u8 *)(d + 0xcu) & 8u)) { if (d && d == S->desc) S->warn++; return ((int (*)(u32, u32, u32))FN(0x1671ccu))(q, b, ev); }
  ((f2)FN(0x13fd18u))(q, *(u8 *)(d + 6u) & 15u); ((f4)FN(0x13dde6u))(0, BUF, 0x180a14u, 0x247u); S->sent++; S->n++;
  if (ipsr()) S->isr++;
  if (S->stop || S->isr || S->sent >= S->total) {                                         // the end: give the packet back as the chip's own code would
    *(u32 *)(d + 0x28u) = S->orig; ((f4)FN(0x13dcf4u))(0, S->orig, 0x180a14u, 0x247u); S->desc = 0; ((f2)FN(0x13f0d4u))(q, d); S->done = 1; return 0; }
  int left; const u32 margin = S->tick + 600u; step();
  for (;;) {
    while ((int)(S->next - CLOCK) < (int)(S->take + 100u)) { S->late++; step(); }         // a place that cannot be reached any more is left empty: the numbers stay true
    prepare(); if ((int)(S->next - CLOCK) >= 0) break; }
  while ((left = (int)(S->next - CLOCK)) > (int)margin + 1000) nap(S->unit);
  S->spin = (u32)left; while ((left = (int)(S->next - CLOCK)) > 0) { }
  if ((u32)-left > S->worst) S->worst = (u32)-left;
  fire(); return 0;
}
static u32 word(const u8 *p) { return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
int __attribute__((section(".begin"))) begin(u32 in, u32 out, u32 len) {                  // our command. First byte: 1 measure, 2 send, 3 write memory, 4 go on sending
  u32 m[17]; const u8 *c = (const u8 *)(in + 4u); (void)out; *(u32 *)len = 0; if (S->desc || *(u32 *)0x182d3cu || STATE(39) != 10u) return -1;
  if (c[0] == 3u) {                                                                        // address, number of words, the words: only into the places that are ours
    u32 at = word(c + 4), n = word(c + 8); const u8 *p = c + 12; const u32 end = at + 4u * n; if (n > 128u || at & 3u) return -6;
    if (!((at >= BUF && end <= 0x40338000u) || (at >= (u32)E && end <= 0x1e0ac0u) || (at >= 0x1e0b00u && end <= 0x1e3c00u) || (at >= 0x1e3d40u && end <= 0x1e5190u))) return -7;
    for (; n; n--, p += 4, at += 4) *(vu32 *)at = word(p);
    return 0; }
  if (c[0] == 1u) {                                                                        // sends nothing. How long is the shortest sleep, and how long does a packet take to put together?
    u32 a, t = 0, unit; for (unit = 1; unit <= 9u; unit += 4) { nap(unit); a = CLOCK; nap(unit); t = CLOCK - a; if (t >= 200u) break; }
    S->unit = unit; S->tick = t; if (t < 200u || t > 12000u) return -2;
    prepare(); return 0; }
  if ((c[0] != 2u && c[0] != 4u) || !S->unit || !S->tick) return -5;
  if (((f2)FN(0x167716u))(*(u32 *)0x182d38u, (u32)m)) return -3; const u32 d = (u32)((f4)FN(0x134ed8u))(0, (u32)m, 0, 0); if (!d) return -4;
  S->orig = *(u32 *)(d + 0x28u); *(u32 *)(d + 0x28u) = BUF; S->sent = S->done = S->late = S->isr = S->warn = S->worst = 0; S->desc = d;
  if (c[0] == 4u) {                                                                        // goes on after a pause, in the same rhythm and with the number that belongs to the time
    do step(); while ((int)(S->next - CLOCK) < (int)(S->take + 300u)); prepare(); while ((int)(S->next - CLOCK) > 0) { } }
  else { prepare(); S->next = CLOCK; }
  fire(); return 0;
}
