/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* The radio's USB side for Kookaburra: fpvos's bridge as it is, with one more command that streams one antenna at 22.4 MS/s, whole and without an end, and takes our calls the other way.
 * Of the bridge's own commands only those that Kookaburra needs still answer: none that sends single bursts, runs other programs or writes into the radio's registers. */
#include "s2/s2_crt0.h" /* first: the start-up code is to call the main() below, not upstream's */
#define main upstream_main
#define handle_fpvs_cmd upstream_cmd
#include "ap_fpvos.c"
#undef main
#undef handle_fpvs_cmd
#include "../../include/sparrow.h"

#define DTLM ((const volatile struct fpvos_l1c_tx_tlm *)(uintptr_t)FPVOS_L1C_TX_TLM_GLOBAL)
#define LMB  ((volatile struct fpvos_l1c_mbox *)(uintptr_t)TG_S2DSP_L1C_DTCM_GLOBAL)

static struct { uint32_t have; uint32_t sum_hi, peak; uint64_t sum; } g_call[2]; /* pieces that have come, and what they amount to */
static uint32_t g_sp_ant, g_sp_end, g_sp_said, g_sp_bad, g_sp_gain_want, g_sp_gain_seq, g_sp_gain_now, g_sp_quiet;
static uint32_t g_sp_beat, g_sp_beat_ms, g_sp_same; /* a rhythm is there, when it was last in use, the calls are in it again after a stop */
#define SP_BEAT_MS 800u    /* so long after the calls ended the old rhythm can still be told: the radio's clock goes round in 1024 ms */
#define SP_LEAD    (5u * FPVOS_SCHED_TICKS_SF)

/* The chip's measuring input for slow voltages (17 channels, 10 bits), to which the temperature sensors are wired. The radio's normal main program sets it up and reads it; this one stands in its place, so it has to do that itself: until S17 nobody did.
 * The order of the steps and the values are the normal program's (hardware facts: old-Jerry/sparrow2-research, and the O4 image in koorya/o4-radio-lab). Nothing here has to do with transmitting. */
#define AADC(o) REG32(0x48046000u + (o))
static int aadc_wait(uint32_t o, uint32_t bit, uint32_t want) { for (uint32_t i = 0u; i < 100u; i++) { if ((AADC(o) >> bit & 1u) == want) return 0; ap_delay_ms(1u); } return -1; }
static uint32_t aadc_start(void) {
    const uint32_t trim = REG32(0x61001000u) >> 16 & 15u;                     /* from the chip's calibration */
    AADC(0xd0) = 0x1000u | 32u; AADC(0xd4) |= 0x10u; if (aadc_wait(0xd4u, 4u, 0u)) return 0xe0000060u;
    AADC(0xd4) = 0u; AADC(0x9c) = 0x008100f1u;
    for (uint32_t i = 0u; i < 12u; i++) AADC(0x10u + 4u * i) = 0x00050001u;
    for (uint32_t i = 0u; i < 5u; i++) AADC(0x70u + 4u * i) = 0x025401c6u;
    AADC(0x40) = 0x00ffffaau; AADC(0x84) = 0x02ff0000u; AADC(0xd8) |= 5u;
    if (trim) AADC(0xd8) = (AADC(0xd8) & ~0xf0000u) | trim << 16;
    ap_delay_ms(1u); AADC(0x48) |= 1u << 24; AADC(0xd4) |= 8u; AADC(0xdc) |= 1u; if (aadc_wait(0x50u, 24u, 1u)) return 0xe0000061u; /* it calibrates itself */
    AADC(0x54) |= 1u << 24; AADC(0xdc) |= 2u; AADC(0xd0) = 0x41000u | 165u;
    AADC(0x44) |= 0xfffu; AADC(0x84) |= 0x1fu;                                /* all channels */
    return 0u;
}
/* The chip's own five sensors (12..16) are measured on and on, inputs 0..11 only when they are asked to, all at once, as the boot loader does it for the two that it reads.
 * Input 5 is the first amplifier, input 4 the second (found on goggles, S16 and S17: within 1 C of the normal program's values in five runs). Each a resistor that falls with the temperature, behind another one.
 * Eight readings make one measurement, ten of those a second. A reading that cannot be a temperature, or one that does not come, is no measurement: the radio core then ends the calls (l1c/txdfe.c). */
#define HEAT ((volatile uint32_t *)(uintptr_t)SPARROW_HEAT)
static struct { uint32_t ok, asked, t, n, sum[3], count, fails, blind; } g_heat;
static const uint16_t k_amp[33] = { 7988, 7927, 7852, 7761, 7651, 7522, 7371, 7197, 7001, 6781, 6539, 6277, 5996, 5701, 5395, 5082, 4767, 4452, 4143, 3841, 3551, 3275, 3013, 2767, 2537, 2324, 2128, 1947, 1781, 1629, 1491, 1365, 1251 }; /* the sum of eight readings at -20, -15, .. 140 C */
static int32_t heat_amp(uint32_t s) { /* C, rounded up; 0: not to be believed */
    if (s >= k_amp[0] || s <= k_amp[32]) return 0;
    uint32_t i = 1u; while (k_amp[i] > s) i++;
    const int32_t span = (int32_t)k_amp[i - 1u] - (int32_t)k_amp[i], in = (int32_t)k_amp[i - 1u] - (int32_t)s, t = -20 + 5 * (int32_t)(i - 1u) + (5 * in + span - 1) / span;
    return t ? t : 1; }
static void heat_turn(void) {
    if (!g_heat.ok || g_heat.blind) return;
    const uint32_t now = ap_now_ms(); if (now == g_heat.t) return;
    if (!g_heat.asked) { if ((uint32_t)(now - g_heat.t) < 11u) return; AADC(0x54) = 1u << 24; AADC(0x44) |= 0xfffu; AADC(0x48) |= 1u << 24 | 0xfffu; AADC(0xd4) &= ~2u; AADC(0xd8) &= ~2u; AADC(0xdc) |= 5u; g_heat.asked = 1u; g_heat.t = now; return; }
    if (!(AADC(0x50) >> 24 & 1u)) { if ((uint32_t)(now - g_heat.t) > 50u) { g_heat.asked = 0u; g_heat.t = now; g_heat.n = 0u; HEAT[SPT_FAILS] = ++g_heat.fails; } return; }
    AADC(0x54) = 1u << 24; g_heat.asked = 0u; g_heat.t = now;
    if (g_heat.n == 0u) g_heat.sum[0] = g_heat.sum[1] = g_heat.sum[2] = 0u;
#define AADC_CH(c) (*(volatile uint16_t *)(uintptr_t)(0x48046000u + ((c) < 12u ? 0x58u : 0x70u) + 2u * (c)) & 0x3ffu)
    g_heat.sum[0] += AADC_CH(5u); g_heat.sum[1] += AADC_CH(4u); for (uint32_t c = 12u; c < 17u; c++) g_heat.sum[2] += AADC_CH(c);
    if (++g_heat.n < 8u) return;
    g_heat.n = 0u; const int32_t a = heat_amp(g_heat.sum[0]), b = heat_amp(g_heat.sum[1]), d = (26000 - (int32_t)g_heat.sum[2]) * 1000 / 13504; /* 650 - 3.376 C, forty readings */
    if (!a || !b || d < -200 || d > 1400) { HEAT[SPT_FAILS] = ++g_heat.fails; return; }
    HEAT[SPT_CHECK] = 0u; cm7_dsb(); HEAT[SPT_PA0] = (uint32_t)a; HEAT[SPT_PA1] = (uint32_t)b; HEAT[SPT_CHIP] = (uint32_t)(d ? d : 1); HEAT[SPT_RAW0] = g_heat.sum[0]; HEAT[SPT_RAW1] = g_heat.sum[1]; HEAT[SPT_RAWCHIP] = g_heat.sum[2]; HEAT[SPT_COUNT] = ++g_heat.count; cm7_dsb(); HEAT[SPT_CHECK] = sparrow_heat_check(HEAT); cm7_dsb();
}

static void sp_stop(void) { sched_stop(); }

/* A piece of a call: copied, and measured on the way. What is louder than the power was worked out for never gets to the antenna. */
static void sp_write(uint32_t slot, uint32_t part, const volatile uint32_t *src, uint32_t len) {
    if (slot > 1u || part > 3u || len != (part == 3u ? SPARROW_TX_BYTES - 3u * SPARROW_TX_CHUNK : SPARROW_TX_CHUNK)) { g_sp_bad++; return; }
    struct fpvos_sched_slot *sl = &SCHED->slot[slot];
    if (sl->state == FPVOS_SLOT_PLAYING) { g_sp_bad++; g_call[slot].have = 0u; return; }
    if (sl->state == FPVOS_SLOT_READY) { sl->state = FPVOS_SLOT_FREE; cm7_dsb(); if (sl->state != FPVOS_SLOT_FREE) { g_sp_bad++; return; } }
    if (part == 0u) { g_call[slot].have = 0u; g_call[slot].sum = 0u; g_call[slot].peak = 0u; }
    if (g_call[slot].have != (1u << part) - 1u) { g_call[slot].have = 0u; g_sp_bad++; return; }
    volatile uint32_t *dst = (volatile uint32_t *)(uintptr_t)(sl->addr + part * SPARROW_TX_CHUNK);
    uint32_t peak = g_call[slot].peak; uint64_t sum = g_call[slot].sum;
    for (uint32_t i = 0u; i < len / 4u; i++) {
        const uint32_t w = src[i]; const int32_t a = (int16_t)w, b = (int16_t)(w >> 16); const uint32_t x = (uint32_t)(a < 0 ? -a : a), y = (uint32_t)(b < 0 ? -b : b);
        if (x > peak) peak = x;
        if (y > peak) peak = y;
        sum += (uint32_t)(a * a) + (uint32_t)(b * b);
        dst[i] = w;
    }
    g_call[slot].peak = peak; g_call[slot].sum = sum; g_call[slot].have |= 1u << part;
}
static void sp_ready(uint32_t slot, uint32_t seq) {
    if (slot > 1u || slot != (seq & 1u) || g_call[slot].have != 15u || g_call[slot].peak > (uint32_t)SPARROW_PEAK_MAX ||
        g_call[slot].sum > (uint64_t)SPARROW_RMS_MAX * SPARROW_RMS_MAX * SPARROW_TX_SAMPLES) { g_sp_bad++; if (slot < 2u) g_call[slot].have = 0u; return; }
    g_call[slot].have = 0u;
    if (sched_set_ready(slot, seq) != 0) g_sp_bad++;
}
static void sp_start(uint32_t seq) {
    struct fpvos_sched *sc = SCHED;
    if (sc->enable == FPVOS_SCHED_MAGIC || sc->period_q8 != SPARROW_PERIOD_Q8 || sc->slot[seq & 1u].state != FPVOS_SLOT_READY || sc->slot[seq & 1u].seq != seq) { g_sp_bad++; return; }
    sc->consume_seq = seq; sc->hb_age = 0u; sched_hb();
    uint32_t tx = (bb_now() + 20u * FPVOS_SCHED_TICKS_SF) % FPVOS_SCHED_WRAP, frac = 0u; g_sp_same = 0u;
    /* Calls that ended a moment ago, because the goggles' program was silent for too long, go on in the rhythm that they had: the VTX need not look for us again */
    if (g_sp_beat && (uint32_t)(ap_now_ms() - g_sp_beat_ms) < SP_BEAT_MS && sc->cur_gen == sc->anchor_gen) {
        uint32_t t = sc->next_tx, f = sc->next_frac, n = 0u; const uint32_t now = bb_now();
        for (; n < 160u; n++) { const uint32_t ahead = fpvos_sched_sub(t, now); if (ahead >= SP_LEAD && ahead < FPVOS_SCHED_WRAP / 2u) break; fpvos_sched_advance(&t, &f, sc->period_q8); }
        if (n < 160u && fpvos_sched_sub(t, now) < SP_LEAD + 2u * (sc->period_q8 >> 8)) { tx = t; frac = f; g_sp_same = 1u; }
    }
    sc->anchor_tx = tx; sc->anchor_frac = frac; cm7_dsb(); sc->anchor_gen++; cm7_dsb();
    sc->enable = FPVOS_SCHED_MAGIC; cm7_dsb(); g_sp_beat = 1u; g_sp_beat_ms = ap_now_ms();
}
static void sp_packet(void) {
    if (!g_usb.ep1_out_done) { if (!g_usb.ep1_out_busy) (void)s2_dwc3_bulk_rx_arm(&g_usb, DUPLEX_RX_ARM); return; }
    const uint32_t n = g_usb.ep1_out_len; const volatile uint32_t *w = (const volatile uint32_t *)(uintptr_t)g_usb.dma->bulk_rx_buf; g_usb.ep1_out_done = 0u;
    if (n < 16u) return;                                  /* the empty packet after a whole number of packets */
    if (w[0] != SPARROW_PK_MAGIC) { g_sp_bad++; if (w[0] == FPVS_MAGIC) g_sp_end = 1u; }
    else {
        const uint32_t op = w[1], a0 = w[2], a1 = w[3]; g_sp_said = ap_now_ms();
        if (op == SPARROW_PK_WRITE) sp_write(a0, a1, w + 4, n - 16u);
        else if (n != 16u) g_sp_bad++;
        else if (op == SPARROW_PK_READY) sp_ready(a0, a1);
        else if (op == SPARROW_PK_ANT && a0 < 4u) g_sp_ant = a0;
        else if (op == SPARROW_PK_GAIN) g_sp_gain_want = 0x10000u | (a0 & 0xffffu);
        else if (op == SPARROW_PK_START) sp_start(a0);
        else if (op == SPARROW_PK_STOP) sp_stop();
        else if (op == SPARROW_PK_LIMIT && a0 < 100u) HEAT[SPT_LIMIT] = a0;
        else if (op == SPARROW_PK_BLIND) g_heat.blind = 1u;
        else if (op == SPARROW_PK_END) { sp_stop(); g_sp_end = 1u; }
        else if (op != SPARROW_PK_ALIVE) g_sp_bad++;
        sched_hb();
    }
    if (!g_usb.ep1_out_busy) (void)s2_dwc3_bulk_rx_arm(&g_usb, DUPLEX_RX_ARM);
}
/* All that goes on besides the samples */
static void sp_turn(void) {
    (void)s2_dwc3_poll(&g_usb); sp_packet(); heat_turn();
    if (SCHED->enable == FPVOS_SCHED_MAGIC) g_sp_beat_ms = ap_now_ms();
    if (SCHED->enable == FPVOS_SCHED_MAGIC && (uint32_t)(ap_now_ms() - g_sp_said) > SPARROW_QUIET_MS) { sp_stop(); g_sp_quiet++; }
    if (g_sp_gain_seq && LMB->rsp_seq == g_sp_gain_seq) g_sp_gain_seq = 0u;
    if (g_sp_gain_want && !g_sp_gain_seq) { const uint32_t g = g_sp_gain_want & 0xffffu; g_sp_gain_seq = l1c_lite_post(FPVOS_L1C_CMD_SET_GAIN_DB, 0x0fu, g | g << 16, g | g << 16); g_sp_gain_now = g; g_sp_gain_want = 0u; }
}
static int sp_send(uint32_t addr, uint32_t len) {
    const uint32_t t0 = ap_now_ms(); while (g_usb.ep1_in_busy) { sp_turn(); if (!g_usb.configured || g_sp_end || (uint32_t)(ap_now_ms() - t0) > 300u) return -1; }
    return g_usb.configured ? s2_dwc3_bulk_tx_start(&g_usb, addr, len) : -1;
}
static void sp_stream(uint32_t ant) {
    const volatile struct fpvos_l1c_mbox *mb = LMB;
    if (ant > 3u || !mb->door2_en || mb->rate_mode != FPVOS_L1C_RATE_22M4 || mb->door2_ring_words != SPARROW_RING_BLOCKS * SPARROW_BLOCK) { send_rsp(SPARROW_CMD, 0xe0000050u, NULL, 0u); return; }
    const uint32_t ring = mb->ring_base, stride = mb->door2_lane_stride, wr0 = mb->door2_wr0;
    struct fpvs_rsp hdr = { FPVS_MAGIC, SPARROW_CMD, 0u, SPARROW_ABI };
    if (usb_send_buf(&hdr, (uint32_t)sizeof hdr) != 0) return;
    g_sp_ant = ant; g_sp_end = 0u; g_sp_bad = 0u; g_sp_quiet = 0u; g_sp_gain_want = 0u; g_sp_gain_seq = 0u; g_call[0].have = g_call[1].have = 0u; g_sp_said = ap_now_ms(); g_sp_beat = 0u; g_sp_same = 0u;
    uint32_t rd = (REG32(DOOR2_WR_CNT) - wr0) / SPARROW_BLOCK * SPARROW_BLOCK, seq = 0u, lost = 0u, torn = 0u, ping = 0u, idle = ap_now_ms();
    while (!g_sp_end && g_usb.configured) {
        sp_turn();
        const uint32_t avail = (REG32(DOOR2_WR_CNT) - wr0 - rd) / SPARROW_BLOCK;
        if (avail == 0u) { if ((uint32_t)(ap_now_ms() - idle) > 500u) break; continue; }
        idle = ap_now_ms();
        if (avail >= SPARROW_RING_BLOCKS - 1u) { const uint32_t k = avail - 1u; rd += k * SPARROW_BLOCK; lost += k; seq += k; } /* that far behind the oldest are being written over */
        const uint32_t a = g_sp_ant, at = rd / SPARROW_BLOCK % SPARROW_RING_BLOCKS * SPARROW_BLOCK_BYTES;
        volatile uint32_t *h = (volatile uint32_t *)(uintptr_t)(AP_BOUNCE_BASE + ping * 1024u);
        h[SPH_MAGIC] = SPARROW_MAGIC; h[SPH_SEQ] = seq; h[SPH_ANT] = a; h[SPH_LOST] = lost; h[SPH_BB] = REG32(BB_TIMER_0);
        for (uint32_t l = 0u; l < 4u; l++) { const volatile uint32_t *p = (const volatile uint32_t *)(uintptr_t)(ring + l * stride + at); uint32_t s = 0u; int32_t sx = 0, sy = 0;
            for (uint32_t i = 0u; i < SPARROW_BLOCK; i += 175u) { const uint32_t w = p[i]; const int32_t x = (int16_t)w >> 2, y = (int16_t)(w >> 16) >> 2; s += (uint32_t)(x * x + y * y); sx += x; sy += y; }
            h[SPH_PWR0 + l] = (s - ((uint32_t)(sx * sx) + (uint32_t)(sy * sy)) / 64u) / 4u; } /* 64 samples: the mean of I^2 + Q^2, without the constant that the receiver adds: it differs from antenna to antenna */
        const struct fpvos_sched *sc = SCHED;
        h[SPH_ON] = (sc->enable == FPVOS_SCHED_MAGIC ? 1u : 0u) | g_sp_same << 1 | g_sp_quiet << 8; h[SPH_CONSUME] = sc->consume_seq; h[SPH_SLOTS] = sc->slot[0].state | sc->slot[1].state << 4 | (sc->slot[0].seq & 0xfffu) << 8 | (sc->slot[1].seq & 0xfffu) << 20;
        h[SPH_FIRES] = sc->fires; h[SPH_MISSES] = sc->misses; h[SPH_LATE] = sc->late; h[SPH_DONE] = sc->done; h[SPH_WDOG] = sc->wd_trips;
        h[SPH_REJECTS] = mb->tx_rejects; h[SPH_WHY] = REG32(0x733f86f0u); h[SPH_TEMPS] = DTLM->temps_word; h[SPH_SOLVED0] = DTLM->solved_word0; h[SPH_SOLVED1] = DTLM->solved_word1; h[SPH_TXREJ] = DTLM->reject_mask;
        h[SPH_BANK1] = mb->fem_lna_mask; h[SPH_TORN] = torn; h[SPH_BADCALL] = g_sp_bad; h[SPH_GAIN] = g_sp_gain_now; h[SPH_L1C] = mb->heartbeat; h[SPH_FAULT] = mb->state | mb->fault_cfsr << 4; h[SPH_AFE] = mb->afe_locked; h[SPH_DUTY] = DTLM->duty_ticks; h[SPH_CHECK] = ~seq;
        cm7_dsb();
        if (sp_send((uint32_t)(uintptr_t)h, SPARROW_HEAD_WORDS * 4u) != 0 || sp_send(ring + a * stride + at, SPARROW_BLOCK_BYTES) != 0) break;
        const uint32_t t0 = ap_now_ms(); while (g_usb.ep1_in_busy && !g_sp_end && g_usb.configured && (uint32_t)(ap_now_ms() - t0) <= 300u) sp_turn();
        if (g_usb.ep1_in_busy) break;
        if (REG32(DOOR2_WR_CNT) - wr0 - rd >= SPARROW_RING_BLOCKS * SPARROW_BLOCK) torn++; /* the radio was round before this had gone out */
        rd += SPARROW_BLOCK; seq++; ping ^= 1u;
    }
    sp_stop();
    if (g_usb.ep1_in_busy) (void)usb_tx_wait(50u);
}

/* What comes with a command that is refused has to be taken before the answer can go */
static void sp_drain(uint32_t n) { if (n <= MAX_SHM_XFER && (n & 3u) == 0u && n) (void)usb_recv_all(g_scratch, n); }

static void sp_cmd(const struct fpvs_req *req) {
    switch (req->cmd) {
    case SPARROW_CMD:
        if (req->a1 != SPARROW_ABI) { send_rsp(SPARROW_CMD, 0xe0000051u, NULL, 0u); return; }
        sp_stream(req->a0);
        return;
    case CMD_READ_SHM: case CMD_TUNE_5G: case CMD_TX_INFO: case CMD_L1C_STAT: case CMD_TX_PWR:
        upstream_cmd(req);
        return;
    case CMD_SCHED_CTL: /* starting and the calls themselves only while it streams, where every call is measured (sp_ready) */
        if (req->a0 != SCHED_OP_CONFIG && req->a0 != SCHED_OP_STOP && req->a0 != SCHED_OP_STATUS) { sp_drain(req->a1); send_rsp(req->cmd, 0xe0000053u, NULL, 0u); return; }
        upstream_cmd(req);
        return;
    case 65u: { /* the way of receiving that the stream needs: a0 kHz, a1 dB */
        const uint32_t st = l1c_lite_rpc(FPVOS_L1C_CMD_TUNE, req->a0, 0x0fu | FPVOS_L1C_RATE_22M4 << 8 | FPVOS_L1C_FLAG_DOOR2, FPVOS_L1C_GAIN_DB_MAX);
        uint32_t s2 = st; if (st == FPVOS_L1C_OK) { ap_calibrate_clock(); const uint32_t g = req->a1 & 0xffffu; g_sp_gain_now = g; s2 = l1c_lite_rpc(FPVOS_L1C_CMD_SET_GAIN_DB, 0x0fu, g | g << 16, g | g << 16); }
        const uint32_t out[8] = { st, s2, LMB->center_khz, LMB->rate_mode, LMB->door2_en, LMB->door2_ring_words, LMB->afe_locked, LMB->rc_valid_mask };
        send_rsp(65u, st ? st : s2, out, (uint32_t)sizeof out);
        return; }
    default:
        if (req->cmd == CMD_WRITE_SHM) sp_drain(req->a1);
        send_rsp(req->cmd, 0xdead0001u, NULL, 0u);
        return;
    }
}

int main(void) {
    s2_ap_mpu_init_fpvos();
    cm7_dwt_init();
    ap_calibrate_clock();
    g_ms_last_cyc = cm7_cycles();
    g_heat.ok = aadc_start() == 0u; g_heat.t = ap_now_ms();
    (void)s2_dwc3_init(&g_usb, S2_DWC3_DMA_POOL_BASE);
    for (;;) { /* as upstream's own loop */
        (void)s2_dwc3_poll(&g_usb);
        (void)ap_now_ms(); heat_turn();
        if (!g_usb.configured) continue;
        if (!g_usb.ep1_out_busy && !g_usb.ep1_out_done) (void)s2_dwc3_bulk_rx_arm(&g_usb, DUPLEX_RX_ARM);
        if (g_usb.ep1_out_done) {
            g_usb.ep1_out_done = 0u;
            if (g_usb.ep1_out_len >= sizeof(struct fpvs_req)) {
                const volatile uint32_t *rw = (const volatile uint32_t *)(uintptr_t)g_usb.dma->bulk_rx_buf;
                const struct fpvs_req req = { rw[0], rw[1], rw[2], rw[3] };
                if (req.magic == FPVS_MAGIC) sp_cmd(&req);
            }
            if (!g_usb.ep1_out_busy && !g_usb.ep1_out_done) (void)s2_dwc3_bulk_rx_arm(&g_usb, DUPLEX_RX_ARM);
        }
    }
}
