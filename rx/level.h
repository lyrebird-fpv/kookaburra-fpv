// SPDX-License-Identifier: AGPL-3.0-or-later
// The receiver's sensitivity, from the peaks of its frames (0.78 ms each, 2032 is as far as it goes).
// Of the 7.16 ms between two of the goggles' own calls the VTX fills 5.3, the call itself about one. So the middle one of many peaks is the VTX's, if there is one, however loud our own call is; that one may be cut off, nobody reads it.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
enum { LEVEL_LOOK = 320, LEVEL_FAST = 64, LEVEL_AIM = 500, LEVEL_LOW = 110, LEVEL_HIGH = 1200, LEVEL_CUT = 1900, LEVEL_MIN = -40, LEVEL_MAX = 10 };
typedef struct { uint16_t bin[128]; int n, wait, gain, mid, changes; } level_t;
static inline void level_init(level_t *l, int gain) { memset(l, 0, sizeof *l); l->gain = gain; }
static inline int level_middle(const level_t *l) { int s = 0; for (int i = 0; i < 128; i++) if ((s += l->bin[i]) * 2 > l->n) return i * 16 + 8; return 0; }
// One frame's peak; returns the gain to have from now on, in dB. After a change the frames that are still under way are not looked at.
static inline int level_frame(level_t *l, uint32_t peak) {
    if (l->wait) { l->wait--; return l->gain; }
    l->bin[peak > 2047u ? 127 : peak / 16u]++; l->n++;
    const int quick = l->n == LEVEL_FAST && level_middle(l) >= LEVEL_CUT;      // swamped: not a quarter of a second more
    if (l->n < LEVEL_LOOK && !quick) return l->gain;
    const int m = l->mid = level_middle(l); int g = l->gain;
    if (m >= LEVEL_CUT) g -= 9;                                                // by how much it is too loud cannot be seen
    else if (m > LEVEL_HIGH || m < LEVEL_LOW) { int d = (int)lrint(20 * log10((double)LEVEL_AIM / m)); g += d > 9 ? 9 : d < -9 ? -9 : d; }
    g = g < LEVEL_MIN ? LEVEL_MIN : g > LEVEL_MAX ? LEVEL_MAX : g;
    memset(l->bin, 0, sizeof l->bin); l->n = 0;
    if (g != l->gain) { l->gain = g; l->wait = 24; l->changes++; }
    return g;
}
