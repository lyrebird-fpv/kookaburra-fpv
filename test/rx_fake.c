// SPDX-License-Identifier: AGPL-3.0-or-later
// Stands in for the goggles' radio, so that kooka-rx itself can run on a PC: the frames of a recording ($FAKE_IQP), in time, over and over; $FAKE_LOUD dB louder than recorded, minus what the gain is below -28.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "radio.h"
#include "load.h"
static FILE *f; static radio_frame_t fr; static int gain = -28; static double due; static uint64_t n_;
uint64_t now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u; }
int radio_stock(int w) { return 0; } int radio_load(const char *h, const volatile int *s) { return 0; } int radio_park(int m, const volatile int *s) { return 0; } int radio_open(void) { return 0; }
void radio_gain(int db) { gain = db; } int radio_tune(int m) { return 0; } int radio_start(int a, uint32_t fl) { f = fopen(getenv("FAKE_IQP"), "rb"); due = (double)now_us(); return f ? 0 : -1; } void radio_close(void) {} void radio_done(void) {} void radio_stats(radio_stats_t *s) { memset(s, 0, sizeof *s); }
radio_frame_t *radio_next(int ms) { for (int k = 0; k < 2; k++) { if (fread(&fr.u.h, sizeof fr.u.h, 1, f) == 1 && fread(fr.u.bytes + sizeof fr.u.h, iqp_payload_bytes(fr.u.h.fmt & 15u, fr.u.h.n), 1, f) == 1) { if (!n_++ || n_ % 997 == 0) fr.u.h.lost = n_ > 1 ? 1001 : 0; else if (fr.u.h.lost > 1000000) fr.u.h.lost = 0;
        due += (fr.u.h.n + fr.u.h.lost) / 27.; const double w = due - (double)now_us(); if (w > 0) { struct timespec t = {0, (long)(w * 1e3)}; if (w < 900000) nanosleep(&t, NULL); }
        const double p = fr.u.h.peak * pow(10, (atof(getenv("FAKE_LOUD") ? getenv("FAKE_LOUD") : "0") + gain + 28) / 20); fr.u.h.peak = p > 2032 ? 2032 : (uint16_t)p; fr.t_us = now_us(); fr.gain = gain; return &fr; } rewind(f); } return NULL; }
