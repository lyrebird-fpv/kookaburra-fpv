// SPDX-License-Identifier: AGPL-3.0-or-later
// The receiver adds a constant to every sample, which depends on its gain: 85 at 28 dB and 450 at -8 dB, where the noise is at 50. Left in, it is taken for a signal by all that looks at the level or for symbols that repeat.
// It is the middle one of the averages of many short pieces, over a little more than one period of the calls: so neither our own call, which fills one seventh, nor a VTX's signal, whose average is close to nothing, moves it.
#pragma once
#include <stdint.h>
#include <string.h>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif
enum { OFFSET_PART = 2800, OFFSET_KEEP = 60 };      // 1/8 ms; 7.5 ms
typedef struct { int16_t v[2][OFFSET_KEEP]; int n, at, is[2]; } offset_t;
static inline int offset_middle(const int16_t *v, int n) { int16_t s[OFFSET_KEEP]; for (int i = 0; i < n; i++) { int j = i; while (j && s[j - 1] > v[i]) { s[j] = s[j - 1]; j--; } s[j] = v[i]; } return n ? s[n / 2] : 0; }
// A block of so many samples (I and Q in turn): what is constant in it, from this and the ones before.
static inline void offset_look(offset_t *o, const uint8_t *s, uint32_t samples) {
    for (uint32_t a = 0; a + OFFSET_PART <= samples; a += OFFSET_PART) { int64_t t[2] = {0, 0}; uint32_t i = 0;
#if defined(__aarch64__)
        int32x4_t x = vdupq_n_s32(0), y = x; for (; i + 8 <= OFFSET_PART; i += 8) { const int16x8x2_t q = vld2q_s16((const int16_t *)(const void *)(s + 4u * (a + i))); x = vpadalq_s16(x, q.val[0]); y = vpadalq_s16(y, q.val[1]); } t[0] = vaddvq_s32(x); t[1] = vaddvq_s32(y);
#endif
        for (; i < OFFSET_PART; i++) { int16_t w[2]; memcpy(w, s + 4u * (a + i), 4); t[0] += w[0]; t[1] += w[1]; }
        for (int k = 0; k < 2; k++) o->v[k][o->at] = (int16_t)((t[k] + (t[k] < 0 ? -OFFSET_PART / 2 : OFFSET_PART / 2)) / OFFSET_PART); o->at = (o->at + 1) % OFFSET_KEEP; if (o->n < OFFSET_KEEP) o->n++; }
    for (int k = 0; k < 2; k++) o->is[k] = offset_middle(o->v[k], o->n); }
// n values copied without it; the largest of them
static inline uint32_t offset_copy(const offset_t *o, int16_t *d, const uint8_t *s, uint32_t n) {
    uint32_t m = 0, i = 0; const int16_t c[2] = { (int16_t)o->is[0], (int16_t)o->is[1] };
#if defined(__aarch64__)
    const int16x8_t z = vreinterpretq_s16_s32(vdupq_n_s32((int32_t)((uint32_t)(uint16_t)c[0] | (uint32_t)(uint16_t)c[1] << 16))); int16x8_t k = vdupq_n_s16(0);
    for (; i + 16 <= n; i += 16) { const int16x8_t a = vqsubq_s16(vld1q_s16((const int16_t *)(const void *)(s + 2 * i)), z), b = vqsubq_s16(vld1q_s16((const int16_t *)(const void *)(s + 2 * i + 16)), z); vst1q_s16(d + i, a); vst1q_s16(d + i + 8, b); k = vmaxq_s16(k, vmaxq_s16(vqabsq_s16(a), vqabsq_s16(b))); } m = (uint32_t)vmaxvq_s16(k);
#endif
    for (; i < n; i++) { int16_t x; memcpy(&x, s + 2 * i, 2); int w = x - c[i & 1u]; w = w > 32767 ? 32767 : w < -32767 ? -32767 : w; d[i] = (int16_t)w; const uint32_t y = (uint32_t)(w < 0 ? -w : w); if (y > m) m = y; } return m; }
