// SPDX-License-Identifier: AGPL-3.0-or-later
// rx/level.h with a pretended radio: our own calls, noise and a VTX of a given strength (its peak at a gain of -28), which may come, go or jump.
#include <stdio.h>
#include <stdlib.h>
#include "../rx/level.h"
static double g_db(int g) { return pow(10, (g + 28) / 20.); }
static uint32_t peak_at(double ms, double vtx, int gain) { const double T = 7.163, F = .783; double p = (2 + 6 * g_db(gain)) * (1.2 + .4 * rand() / RAND_MAX); const double a = fmod(ms, T), b = a + F; if (a < 1.06 || b > T) { const double c = 420 * g_db(gain) * (.9 + .5 * rand() / RAND_MAX); if (c > p) p = c; }
    if (vtx > 0 && b > 1.29 && a < 6.45) { const double v = vtx * g_db(gain) * (.75 + .5 * rand() / RAND_MAX); if (v > p) p = v; } return p > 2032 ? 2032 : (uint32_t)p; }
int main(void) { int bad = 0; const double L[] = {0, 8, 15, 30, 60, 120, 300, 700, 1500, 3000, 6000};
    for (int k = 0; k < 11; k++) { level_t l; level_init(&l, -28); srand(k); double t = 0, settled = 0; int late = 0; for (; t < 20000; t += .783) { const int was = l.gain; if (level_frame(&l, peak_at(t, L[k], was)) != was) { settled = t; late += t > 5000; } }
        const double v = L[k] * g_db(l.gain); const int ok = late == 0 && (L[k] == 0 || l.gain == LEVEL_MAX || l.gain == LEVEL_MIN || (v > 90 && v < 1300)); bad += !ok; printf("%s VTX %5.0f: gain %d, its peaks %5.0f, %d changes, settled after %.1f s\n", ok ? "ok  " : "FAIL", L[k], l.gain, v, l.changes, settled / 1e3); }
    // comes from nothing, very near; then far; then gone
    level_t l; level_init(&l, -28); srand(5); double t = 0, V = 0, clip = 0; int ch = 0; for (; t < 40000; t += .783) { V = t < 5000 ? 0 : t < 15000 ? 2500 : t < 25000 ? 40 : t < 30000 ? 0 : 900; const int was = l.gain; const uint32_t p = peak_at(t, V, was); if (V > 0 && V * g_db(was) > 2032) clip += .783; ch += level_frame(&l, p) != was; }
    const int ok = clip < 900 && ch < 24; bad += !ok; printf("%s comes, goes, jumps: too loud for %.0f ms in all, %d changes\n", ok ? "ok  " : "FAIL", clip, ch); return bad != 0; }
