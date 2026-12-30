/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* What the goggles' program (host/sparrow_rx.c) and the radio's bridge (dsp/m7/ap_sparrow.c) agree on. */
#ifndef SPARROW_H
#define SPARROW_H
#include <stdint.h>
#define SPARROW_CMD         64u         /* after fpvos's own commands. a0: the antenna to begin with */
#define SPARROW_ABI         1u
#define SPARROW_MAGIC       0x31525053u /* 'SPR1' */
#define SPARROW_BLOCK       11200u      /* samples of one antenna, 0.5 ms at 22.4 MS/s, two of 16 bit each */
#define SPARROW_BLOCK_BYTES 44800u
#define SPARROW_RING_BLOCKS 4u
#define SPARROW_HEAD_WORDS  32u
#define SPARROW_TX_SAMPLES  15360u      /* one call: 1 ms at 15.36 MS/s */
#define SPARROW_TX_BYTES    61440u
#define SPARROW_TX_CHUNK    16384u      /* four pieces, the last one 12288 */
#define SPARROW_RMS_MAX     520u        /* of a whole call. The transmit power is worked out for 500 */
#define SPARROW_PEAK_MAX    2040
#define SPARROW_PERIOD_Q8   225330227u  /* 7163.055 us in 122.88 MHz ticks / 256 */
#define SPARROW_QUIET_MS    100u        /* so long without a word from the goggles' program: transmitting ends */
/* Packets to the bridge while it streams: 16 bytes, magic, op, a0, a1; then the samples of a WRITE */
#define SPARROW_PK_MAGIC    0x4b525053u /* 'SPRK' */
enum { SPARROW_PK_WRITE = 1, /* a0: slot, a1: which piece */ SPARROW_PK_READY = 2, /* a0: slot, a1: its number */ SPARROW_PK_ALIVE = 3,
       SPARROW_PK_ANT = 4, /* a0: 0..3 */ SPARROW_PK_GAIN = 5, /* a0: dB, for all antennas */ SPARROW_PK_START = 6, /* a0: the first number */ SPARROW_PK_STOP = 7, SPARROW_PK_END = 8,
       SPARROW_PK_LIMIT = 9, /* a0: C, a lower limit for the amplifiers than the built-in one; 0: only that one */ SPARROW_PK_BLIND = 10 /* no more measuring until the radio is loaded again: calls have to end */ };
/* The temperatures: measured by the bridge ten times a second, watched by the radio core, which lets no call go without new ones. Between the schedule and the two words at 0x733f86f0; all 0 when the radio is loaded */
#define SPARROW_HEAT        0x733f86c0u
enum { SPT_PA0, SPT_PA1, /* C */ SPT_CHIP, /* C / 10 */ SPT_COUNT, SPT_CHECK, SPT_RAW0, SPT_RAW1, SPT_RAWCHIP, SPT_LIMIT, SPT_FAILS };
static inline uint32_t sparrow_heat_check(const volatile uint32_t *h) { return ~(h[SPT_PA0] + 3u * h[SPT_PA1] + 5u * h[SPT_CHIP] + 7u * h[SPT_COUNT] + 11u * h[SPT_RAW0] + 13u * h[SPT_RAW1] + 17u * h[SPT_RAWCHIP]); }
#define SPARROW_STALE_MS    1000u       /* so long without a new measurement: calls end for good */
#ifndef SPARROW_FROZEN
#define SPARROW_FROZEN      600u        /* so many measurements in a row (a minute) in which one sensor gave the very same sum of 8 readings: it is dead */
#endif
/* Every block: these words, then the samples */
enum { SPH_MAGIC, SPH_SEQ, SPH_ANT, SPH_LOST, SPH_BB, SPH_PWR0, SPH_PWR1, SPH_PWR2, SPH_PWR3, SPH_ON, SPH_CONSUME, SPH_SLOTS, SPH_FIRES, SPH_MISSES, SPH_LATE, SPH_DONE,
       SPH_WDOG, SPH_REJECTS, SPH_WHY, SPH_TEMPS, SPH_SOLVED0, SPH_SOLVED1, SPH_TXREJ, SPH_BANK1, SPH_TORN, SPH_BADCALL, SPH_GAIN, SPH_L1C, SPH_FAULT, SPH_AFE, SPH_DUTY, SPH_CHECK };
#endif
