# SPDX-License-Identifier: AGPL-3.0-or-later
# What is different from upstream (tinkerglass-mod-fpvos 5f928bb): every change to its files, one by one. Each must fit exactly once, or nothing is written.
import sys, pathlib
root = pathlib.Path(__file__).parent; up = pathlib.Path(sys.argv[1])
def go(f, src, pairs):
    t = (up / src).read_text()
    for a, b in pairs:
        n = t.count(a)
        if n != 1: sys.exit(f"{src}: {n} times: {a[:70]!r}")
        t = t.replace(a, b)
    (root / f).write_text(t)
go("include/fpvos_tx_pwr.h", "include/fpvos_tx_pwr.h", [
 ("#define FPVOS_TX_MAX_CAP_HDB      62     /* +31.0 dBm */", "#define FPVOS_TX_MAX_CAP_HDB      8      /* Kookaburra: +4.0 dBm, nothing on the host's side can raise it (upstream: 62) */"),
 ("#define FPVOS_TX_DEFAULT_CAP_HDB  25", "#define FPVOS_TX_DEFAULT_CAP_HDB  8"),
 # Upstream reads what the radio's normal main program leaves in the memory. That program does not run here, so nobody would write there (S13): ap_sparrow.c measures, and writes here (sparrow.h)
 ("#ifdef TG_S2DSP_SCP_TEMP_PA0_ADDR\n", "#if 0 /* Kookaburra: see patch.py */\n"),
 ("#define FPVOS_TX_SCP_TEMP_PA0     0x61000540u", "#define FPVOS_TX_SCP_TEMP_PA0     0x733f86c0u"),
 ("#define FPVOS_TX_SCP_TEMP_PA1     0x61000544u", "#define FPVOS_TX_SCP_TEMP_PA1     0x733f86c4u"),
 ("#define FPVOS_TX_SCP_TEMP_DIE     0x61000714u", "#define FPVOS_TX_SCP_TEMP_DIE     0x733f86c8u"),
 ("#define FPVOS_TX_TEMP_PA_THROTTLE_C  80", "#define FPVOS_TX_TEMP_PA_THROTTLE_C  65  /* Kookaburra (upstream: 80) */"),
 ("#define FPVOS_TX_TEMP_PA_CUTOFF_C    85", "#define FPVOS_TX_TEMP_PA_CUTOFF_C    70  /* Kookaburra (upstream: 85) */"),
 ("#define FPVOS_TX_TEMP_DIE_THROTTLE_D 900 /* 90.0 C */", "#define FPVOS_TX_TEMP_DIE_THROTTLE_D 800 /* Kookaburra: 80.0 C (upstream: 90) */"),
 ("#define FPVOS_TX_TEMP_DIE_CUTOFF_D   950 /* 95.0 C */", "#define FPVOS_TX_TEMP_DIE_CUTOFF_D   850 /* Kookaburra: 85.0 C (upstream: 95) */"),
 ("#define FPVOS_TX_DUTY_MAX_TICKS   (50u * 122880u) /* 6,144,000 ticks */", "#define FPVOS_TX_DUTY_MAX_TICKS   (17u * 122880u) /* Kookaburra: 17 % (upstream: 50 %); one call of 1.13 ms every 7.163 ms is 15.8 % */")])
go("include/fpvos_l1c_lite.h", "include/fpvos_l1c_lite.h", [
 ("#define FPVOS_L1C_MAX_BURST_TICKS   245760u     /* 2.000 ms @ 122.88 MHz hard bench cap */", "#define FPVOS_L1C_MAX_BURST_TICKS   140000u     /* Kookaburra: 1.14 ms (upstream: 2.000 ms) */")])
go("include/fpvos_tx_sched.h", "include/fpvos_tx_sched.h", [
 ("#define FPVOS_SCHED_HB_MAX      200u ", "#define FPVOS_SCHED_HB_MAX      100u ")])
go("dsp/m7/l1c/txdfe.c", "dsp/m7/l1c/txdfe.c", [
 ('static void tx_read_scp_temps(void)\n{\n', '''/* Kookaburra: the temperatures count only as long as new ones come (age, in ms), and as long as every one of the three sensors moves at all: a living one never gives the same sum of readings for a minute */
#include "sparrow.h"
static struct { uint32_t count, age, raw[3], same[3]; } g_heat;
static int sparrow_stale(void)
{
    return g_heat.count == 0u || g_heat.age >= SPARROW_STALE_MS || g_heat.same[0] >= SPARROW_FROZEN || g_heat.same[1] >= SPARROW_FROZEN || g_heat.same[2] >= SPARROW_FROZEN;
}

static void tx_read_scp_temps(void)
{
    const volatile uint32_t *h = (const volatile uint32_t *)(uintptr_t)SPARROW_HEAT;
    const uint32_t count = h[SPT_COUNT];
    int whole = h[SPT_CHECK] == sparrow_heat_check(h);
'''),
 ('    fpvos_tx_temps_eval(pa0, pa1, die, &g_tx_temps);\n', '''    whole = whole && h[SPT_COUNT] == count && h[SPT_CHECK] == sparrow_heat_check(h);
    if (whole && count != g_heat.count) {
        for (uint32_t i = 0u; i < 3u; i++) {
            const uint32_t r = h[SPT_RAW0 + i];
            g_heat.same[i] = r == g_heat.raw[i] ? g_heat.same[i] + 1u : 0u;
            g_heat.raw[i] = r;
        }
        g_heat.count = count;
        g_heat.age = 0u;
    }
    if (sparrow_stale()) pa0 = pa1 = die = 0;          /* none: that is not valid, and what is not valid ends the calls */
    else if (!whole) return;                           /* just being written: the next look will do */
    fpvos_tx_temps_eval(pa0, pa1, die, &g_tx_temps);
    const int32_t lim = (int32_t)h[SPT_LIMIT];         /* can only lower the limit: the built-in one has been looked at already */
    if (lim != 0 && (pa0 >= lim || pa1 >= lim)) g_tx_temps.cutoff = g_tx_temps.throttle = 1u;
'''),
 ('struct l1c_rfc_cmd_shm {\n', '''/* ---- Kookaburra: further limits, in the radio core itself. None of them can be changed from outside. ----
 * SPARROW_TX 0: this image cannot transmit at all; every way to it answers "rejected".
 * SPARROW_TX 1: only the scheduler transmits (no single bursts), and once one of these has happened it stays off until the radio is loaded afresh. */
#ifndef SPARROW_TX
#error "SPARROW_TX must be 0 or 1"
#endif
#define SPARROW_MAX_FIRES   251000u     /* 30 minutes of calls */
#define SPARROW_PA_BITS     0xb4u       /* FEM bank 1: the transmit bits of both amplifiers, FEM#0 0x14 and FEM#1 0xa0 */
#define SPARROW_WHY_ADDR    0x733f86f0u /* for the host to read: why, and a magic */
enum { SPARROW_OK = 0, SPARROW_WHY_PA = 1, SPARROW_WHY_TIME = 2, SPARROW_WHY_POWER = 3, SPARROW_WHY_BUILD = 4, SPARROW_WHY_PROGRAM = 5, SPARROW_WHY_BLIND = 6 };
static uint32_t g_sparrow_why, g_sparrow_fires;
static void sparrow_latch(uint32_t why)
{
    if (g_sparrow_why == SPARROW_OK) g_sparrow_why = why;
    S2_REG32(SPARROW_WHY_ADDR)      = g_sparrow_why;
    S2_REG32(SPARROW_WHY_ADDR + 4u) = 0x57525053u; /* 'SPRW' */
}

struct l1c_rfc_cmd_shm {
'''),
 ('    int32_t  rx_gain   = (int32_t)a2;\n\n    if (g_tx_active) tx_force_safe_off();', '    int32_t  rx_gain   = (int32_t)a2;\n    if (!SPARROW_TX) return FPVOS_L1C_TX_REJECTED;\n\n    if (g_tx_active) tx_force_safe_off();'),
 ('    if (cmd->arm_magic != L1C_RFC_ARM_MAGIC || g_tx_active) return;\n', '    if (cmd->arm_magic != L1C_RFC_ARM_MAGIC || g_tx_active) return;\n    if (cmd->txdfe_en) { /* Kookaburra: no single bursts */\n        cmd->status = 0xe000002au;\n        cmd->arm_magic = 0u;\n        mb->tx_rejects++;\n        cm7_dsb();\n        return;\n    }\n'),
 ('    if (live) {\n        /* Strict stock calibration + SCP thermal + duty-cycle + cold-switching gate. */\n        if (g_tx_blobs_mask != 0x07u || !g_tx_pwr_solved || (g_tx_sol.reject_mask & ~FPVOS_TX_REJ_THERMAL_TRIP)) {',
  '''    /* Kookaburra: a program that switches an amplifier on is only for live calls, and those only with this image's leave */
    if (!live) {
        for (uint32_t i = 0u; i < dcnt; i++) {
            const uint32_t op = desc_copy[i] >> 24, tx = desc_copy[i] >> 16 & SPARROW_PA_BITS;
            if (op == 0x29u && ((tx & 0x14u) == 0x14u || (tx & 0xa0u) == 0xa0u)) { sparrow_latch(SPARROW_WHY_PROGRAM); break; }
        }
    } else if (!SPARROW_TX) {
        sparrow_latch(SPARROW_WHY_BUILD);
    } else if (g_sparrow_fires >= SPARROW_MAX_FIRES) {
        sparrow_latch(SPARROW_WHY_TIME);
    } else if (g_tx_user_cap_hdb > FPVOS_TX_MAX_CAP_HDB || g_tx_sol.eff_target_hdb > FPVOS_TX_MAX_CAP_HDB) {
        sparrow_latch(SPARROW_WHY_POWER);
    }
    if (sparrow_stale()) sparrow_latch(SPARROW_WHY_BLIND); /* practice calls too, so that this can be tried with the amplifier off */
    if (g_sparrow_why != SPARROW_OK) {
        sc->enable = 0u;
        mb->tx_rejects++;
        tx_force_safe_off();
        return;
    }
    if (!live && g_tx_temps.cutoff) { /* too hot: a practice call is left out just as a real one */
        fpvos_sched_advance(&tx, &frac, sc->period_q8);
        sc->next_tx   = tx;
        sc->next_frac = frac;
        cm7_dsb();
        return;
    }
    if (live) {
        /* Strict stock calibration + SCP thermal + duty-cycle + cold-switching gate. */
        if (g_tx_blobs_mask != 0x07u || !g_tx_pwr_solved || (g_tx_sol.reject_mask & ~FPVOS_TX_REJ_THERMAL_TRIP)) {'''),
 ('    int tx = (cmd->txdfe_en == 1u);\n    uint32_t b_ticks = 0u;\n', '''    for (uint32_t i = 0u; i < dcnt; i++) { /* Kookaburra: and no program that would switch an amplifier on */
        const uint32_t op = desc_copy[i] >> 24, on = desc_copy[i] >> 16 & SPARROW_PA_BITS;
        if (op == 0x29u && ((on & 0x14u) == 0x14u || (on & 0xa0u) == 0xa0u)) {
            sparrow_latch(SPARROW_WHY_PROGRAM);
            cmd->status    = 0xe000002au;
            cmd->arm_magic = 0u;
            mb->tx_rejects++;
            cm7_dsb();
            return;
        }
    }
    int tx = (cmd->txdfe_en == 1u);
    uint32_t b_ticks = 0u;
'''),
 ('        fpvos_tx_duty_record(&g_tx_duty, sc->burst_ticks);\n        cmd->txdfe_widx = txdfe2_submit_ring(sc->txdfe[k]);', '        fpvos_tx_duty_record(&g_tx_duty, sc->burst_ticks);\n        g_sparrow_fires++;\n        cmd->txdfe_widx = txdfe2_submit_ring(sc->txdfe[k]);'),
 ('    afe_tx2_power(0u);\n    g_tx_active = 0u;\n    struct l1c_rfc_cmd_shm *cmd = (struct l1c_rfc_cmd_shm *)(uintptr_t)L1C_RFC_CMD_ADDR;\n    cmd->txdfe_en = 0u;\n    if (g_tx_from_sched) {',
  '''    /* Kookaburra: 49 us after every call: is the amplifier off, as the radio's own program has to leave it? */
    {
        const uint32_t b1 = S2_REG32(RF_GPIO_BANK1);
        if ((b1 & 0x14u) == 0x14u || (b1 & 0xa0u) == 0xa0u) {
            sparrow_latch(SPARROW_WHY_PA);
            ((struct fpvos_sched *)(uintptr_t)FPVOS_SCHED_BASE)->enable = 0u;
            tx_force_safe_off();
            mb->tx_done++;
            return;
        }
    }
    afe_tx2_power(0u);
    g_tx_active = 0u;
    struct l1c_rfc_cmd_shm *cmd = (struct l1c_rfc_cmd_shm *)(uintptr_t)L1C_RFC_CMD_ADDR;
    cmd->txdfe_en = 0u;
    if (g_tx_from_sched) {'''),
 ('    /* 10 Hz live SCP thermal monitor: auto', '    g_heat.age++; /* ms: tx_read_scp_temps() sets it back when a new measurement is there */\n    if (g_sparrow_why == SPARROW_OK) { S2_REG32(SPARROW_WHY_ADDR) = 0u; S2_REG32(SPARROW_WHY_ADDR + 4u) = 0x57525053u; }\n\n    /* 10 Hz live SCP thermal monitor: auto')])
go("host/s2_loader.c", "service/s2_loader.c", [])
print("all changes fit")
