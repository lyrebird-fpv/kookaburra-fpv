// SPDX-License-Identifier: GPL-2.0-only
// Runs on the goggles' Wi-Fi chip (UWE5622, Cortex-M), called by its own software in two places: once by our command, then each time one of our packets has been sent.
// It sends a prepared packet at exact times, with the scrambling the chip is going to use taken out beforehand. It ends by itself after the packets it was given.
// The addresses belong to the one version of the chip's software that the sender checks for.
typedef unsigned int u32; typedef unsigned short u16; typedef unsigned char u8; typedef volatile unsigned char vu8; typedef volatile u32 vu32;
#define FN(a) ((a) | 1u)
#define CLOCK (*(vu32 *)0x40080200u)                                                   // microseconds
#define BUF 0x40310000u                                                                 // the packet as it goes out; block 39 of the chip's packet store
#define X ((const u32 *)0x403147d8u)                                                    // the packet with the scrambling left out, block 50
#define S ((volatile struct state *)0x40318e00u)
#define WORDS 4454u
struct state { u32 desc, orig, n, stop, done, next, gapA, nA, gapB, nB, late, tick1, unit, isr, warn, sent, spin, take; u32 w[127]; u32 log[560]; };   // host: nA, gapA, nB, gapB, n (packets sent before), w
typedef int (*f0)(void); typedef int (*f1)(u32); typedef int (*f2)(u32, u32); typedef int (*f4)(u32, u32, u32, u32);
#define STATE(b) (*(vu32 *)(0x18e080u + 0x34u + 8u * (b)))
static void nap(u32 t) { ((f1)(*(u32 *)(0x11fc90u + 0x204u)))(t); }
static u32 ipsr(void) { u32 v; __asm__ volatile("mrs %0, ipsr" : "=r"(v)); return v; }
// Packet number n finds the scrambler 142560 steps further on for every packet before it: 10 places in the table of 32-step words.
static void fill(u32 n) {
  u32 j = (n % 127u) * 10u % 127u, i; volatile u32 *o = (volatile u32 *)BUF; const volatile u32 *w = S->w;
  for (i = 0; i < 6; i++) o[i] = X[i];
  j = (j + 6u) % 127u;
  for (; i < WORDS; i++) { o[i] = X[i] ^ w[j]; if (++j == 127u) j = 0; }
}
static void prepare(void) {                                                             // the next packet's contents. While the first part runs, each one tries another place, in case the count is off
  u32 n = S->n; if (S->sent < S->nA) n += S->sent; const u32 a = CLOCK; fill(n); S->take = CLOCK - a;
}
// The chip only starts packets that are marked as ready (1 in these two bits), and marks them differently once they are sent. Its own repeat sets the mark again in the same way.
static void fire(void) { const u32 d = S->desc; *(vu8 *)(d + 3u) = (u8)((*(vu8 *)(d + 3u) & ~0x60u) | 0x20u); u32 k = S->sent; if (k < 560u) S->log[k] = CLOCK; ((f1)FN(0x167186u))(S->desc); }
int __attribute__((section(".sent"))) sent(u32 q, u32 b, u32 ev) {                       // takes the place of the chip's own "test packet was sent"
  const u32 d = *(u32 *)(ev + 8u);
  if (d != S->desc || !d || (*(u8 *)(d + 0xcu) & 8u)) { if (d && d == S->desc) S->warn++; return ((int (*)(u32, u32, u32))FN(0x1671ccu))(q, b, ev); }
  ((f2)FN(0x13fd18u))(q, *(u8 *)(d + 6u) & 15u); ((f4)FN(0x13dde6u))(0, BUF, 0x180a14u, 0x247u); S->sent++; S->n++;
  if (ipsr()) S->isr++;
  if (S->stop || S->isr || S->sent >= S->nA + S->nB) {                                    // the end: give the packet back as the chip's own code would
    *(u32 *)(d + 0x28u) = S->orig; ((f4)FN(0x13dcf4u))(0, S->orig, 0x180a14u, 0x247u); S->desc = 0; ((f2)FN(0x13f0d4u))(q, d); S->done = 1; return 0; }
  prepare(); u32 gap = S->sent < S->nA ? S->gapA : S->gapB, next = S->next + gap; int left = (int)(next - CLOCK);
  if (left < 0) { S->late++; while ((int)(next - CLOCK) < 0) next += gap; }              // too late for this one: the next place in the same rhythm
  const u32 margin = S->tick1 + 600u; while ((left = (int)(next - CLOCK)) > (int)margin + 1000) nap(S->unit);
  if (left > 0) S->spin = (u32)left;
  while ((int)(next - CLOCK) > 0) { } S->next = next; fire(); return 0;
}
int __attribute__((section(".begin"))) begin(u32 in, u32 out, u32 len) {                  // our command
  u32 m[17]; (void)out; *(u32 *)len = 0; if (S->desc || *(u32 *)0x182d3cu || STATE(39) != 10u) return -1;
  if (*(u8 *)(in + 4u) == 1u) {                                                           // first call: only measures, sends nothing
  // How long its shortest sleep is, is found out here. Where that is too coarse for 7 ms, every third place is used, which is what a VTX needs once it is connected.
  u32 a, t = 0, unit; for (unit = 1; unit <= 9u; unit += 4) { nap(unit); a = CLOCK; nap(unit); t = CLOCK - a; if (t >= 200u) break; }
  S->unit = unit; S->tick1 = t; if (t < 200u || t > 12000u) return -2; if (t > 3500u) { S->gapB = 3u * S->gapB; S->nB = S->nB / 3u + 2u; }
  S->sent = 0; prepare(); return 0; }
  if (!S->unit || !S->tick1) return -5;                                                    // second call: sends
  if (((f2)FN(0x167716u))(*(u32 *)0x182d38u, (u32)m)) return -3; const u32 d = (u32)((f4)FN(0x134ed8u))(0, (u32)m, 0, 0); if (!d) return -4;
  S->orig = *(u32 *)(d + 0x28u); *(u32 *)(d + 0x28u) = BUF; S->sent = S->done = S->late = S->isr = S->warn = 0; S->desc = d; prepare(); S->next = CLOCK; fire(); return 0;
}
