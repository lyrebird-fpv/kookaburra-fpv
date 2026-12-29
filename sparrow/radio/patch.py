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
 # The sensors' program of the set that is loaded here (za530_pro/scp.img, 46816 bytes) keeps its values 4 and 64 bytes before the places that upstream reads, which are those of a larger one: found on goggles, S8. sparrow.sh lets nothing be sent with any other scp.img.
 ("#ifdef TG_S2DSP_SCP_TEMP_PA0_ADDR\n", "#if 0 /* Kookaburra: see patch.py */\n"),
 ("#define FPVOS_TX_SCP_TEMP_PA0     0x61000540u", "#define FPVOS_TX_SCP_TEMP_PA0     0x6100053cu"),
 ("#define FPVOS_TX_SCP_TEMP_PA1     0x61000544u", "#define FPVOS_TX_SCP_TEMP_PA1     0x61000540u"),
 ("#define FPVOS_TX_SCP_TEMP_DIE     0x61000714u", "#define FPVOS_TX_SCP_TEMP_DIE     0x610006d4u"),
 ("#define FPVOS_TX_DUTY_MAX_TICKS   (50u * 122880u) /* 6,144,000 ticks */", "#define FPVOS_TX_DUTY_MAX_TICKS   (17u * 122880u) /* Kookaburra: 17 % (upstream: 50 %); one call of 1.13 ms every 7.163 ms is 15.8 % */")])
go("include/fpvos_l1c_lite.h", "include/fpvos_l1c_lite.h", [
 ("#define FPVOS_L1C_MAX_BURST_TICKS   245760u     /* 2.000 ms @ 122.88 MHz hard bench cap */", "#define FPVOS_L1C_MAX_BURST_TICKS   140000u     /* Kookaburra: 1.14 ms (upstream: 2.000 ms) */")])
go("include/fpvos_tx_sched.h", "include/fpvos_tx_sched.h", [
 ("#define FPVOS_SCHED_HB_MAX      200u ", "#define FPVOS_SCHED_HB_MAX      100u ")])
go("dsp/m7/l1c/txdfe.c", "dsp/m7/l1c/txdfe.c", [
 ('static void tx_read_scp_temps(void)\n{\n', '/* Kookaburra: does somebody still measure? The number of calls when a reading last changed, of any of the three */\nstatic uint32_t g_sparrow_seen, g_sparrow_was[3];\nstatic void sparrow_watch(uint32_t a, uint32_t b, uint32_t c)\n{\n    if (a == g_sparrow_was[0] && b == g_sparrow_was[1] && c == g_sparrow_was[2]) return;\n    g_sparrow_was[0] = a; g_sparrow_was[1] = b; g_sparrow_was[2] = c;\n    g_sparrow_seen = g_sparrow_fires;\n}\n\nstatic void tx_read_scp_temps(void)\n{\n'),
 ('    fpvos_tx_temps_eval(pa0, pa1, die, &g_tx_temps);\n', '    sparrow_watch((uint16_t)pa0, (uint16_t)pa1, (uint16_t)die);\n    fpvos_tx_temps_eval(pa0, pa1, die, &g_tx_temps);\n'),
 ('struct l1c_rfc_cmd_shm {\n', '''/* ---- Kookaburra: further limits, in the radio core itself. None of them can be changed from outside. ----
 * SPARROW_TX 0: this image cannot transmit at all; every way to it answers "rejected".
 * SPARROW_TX 1: only the scheduler transmits (no single bursts), and once one of these has happened it stays off until the radio is loaded afresh. */
#ifndef SPARROW_TX
#error "SPARROW_TX must be 0 or 1"
#endif
#define SPARROW_MAX_FIRES   251000u     /* 30 minutes of calls */
#define SPARROW_BLIND_FIRES 8376u       /* one minute without any change of the temperatures: then nobody measures them */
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
    } else if (g_sparrow_fires - g_sparrow_seen >= SPARROW_BLIND_FIRES) {
        sparrow_latch(SPARROW_WHY_BLIND);
    } else if (g_tx_user_cap_hdb > FPVOS_TX_MAX_CAP_HDB || g_tx_sol.eff_target_hdb > FPVOS_TX_MAX_CAP_HDB) {
        sparrow_latch(SPARROW_WHY_POWER);
    }
    if (g_sparrow_why != SPARROW_OK) {
        sc->enable = 0u;
        mb->tx_rejects++;
        tx_force_safe_off();
        return;
    }
    if (live) {
        /* Strict stock calibration + SCP thermal + duty-cycle + cold-switching gate. */
        if (g_tx_blobs_mask != 0x07u || !g_tx_pwr_solved || (g_tx_sol.reject_mask & ~FPVOS_TX_REJ_THERMAL_TRIP)) {'''),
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
 ('    /* 10 Hz live SCP thermal monitor: auto', '    if (g_sparrow_why == SPARROW_OK) { S2_REG32(SPARROW_WHY_ADDR) = 0u; S2_REG32(SPARROW_WHY_ADDR + 4u) = 0x57525053u; }\n\n    /* 10 Hz live SCP thermal monitor: auto')])
print("all changes fit")
# The loader says, when it is asked to, what the sensors' processor does after every single step of loading: that the values there come from it, and not from the radio's normal programs before, is not known (S12)
go("host/s2_loader.c", "service/s2_loader.c", [
 ("static int set_agent(int on, int ms) {\n", """/* Kookaburra: its tick counters and temperatures as they stand now. At the first look the temperatures and one counter are set to 0, before its program is loaded, so that what is there later is new.
 * Only this memory: the boot loader stops for good at a look at the power registers that start this processor (S12). If anything does not answer, the looks end and the loading goes on. */
int s2_trace;
static void trace(int tty, const char *at, int clear) {
    static const uint32_t k_at[6] = { 0x610005c0u, 0x6100062cu, 0x6100053cu, 0x61000540u, 0x610006d4u, 0x6100044cu };
    static uint64_t t0;
    uint32_t v[6] = { 0 };
    if (!s2_trace) return;
    if (clear) t0 = mono_us();
    for (unsigned i = 0u; i < 6u; i++) if (lk_read_word(tty, k_at[i], &v[i]) < 0 && lk_read_word(tty, k_at[i], &v[i]) < 0) { fprintf(stderr, "trace: %s: 0x%08x could not be read, no more looks\\n", at, k_at[i]); s2_trace = 0; return; }
    fprintf(stderr, "trace: %6.0f ms, %-28s ticks %u and %u, amplifiers %d and %d, chip %d, stage %08x\\n", (double)(mono_us() - t0) / 1e3, at, v[0], v[1], (int16_t)v[2], (int16_t)v[3], (int16_t)v[4], v[5]);
    if (clear) for (unsigned i = 0u; i < 5u; i++) if (i != 1u && lk_write_word(tty, k_at[i], 0u) < 0) { fprintf(stderr, "trace: 0x%08x could not be set to 0, no more looks\\n", k_at[i]); s2_trace = 0; return; }
}

static int set_agent(int on, int ms) {
"""),
 ("""        if ((stop && *stop) || fb_file(fd, k_stage[i].part, k_stage[i].file) < 0) goto done;
""", """        if (i == 0u) { trace(tty, "before anything is loaded", 1); trace(tty, "set to 0", 0); }
        if ((stop && *stop) || fb_file(fd, k_stage[i].part, k_stage[i].file) < 0) goto done;
        trace(tty, k_stage[i].part, 0);
        if (i == 1u) for (int k = 0; s2_trace && k < 5; k++) { usleep(100000); trace(tty, "a moment later", 0); }
"""),
 ("    /* Zero shared L1C control/RFC/TXDFE/sched SHARERAM blocks (0x733f8100..0x733f86ff). */\n", "    trace(tty, \"power tables\", 0);\n    /* Zero shared L1C control/RFC/TXDFE/sched SHARERAM blocks (0x733f8100..0x733f86ff). */\n"),
 ("    /* Kick standalone L1C out of reset (exact LK tbb[7] sequence). */\n", "    trace(tty, \"radio core copied\", 0);\n    /* Kick standalone L1C out of reset (exact LK tbb[7] sequence). */\n"),
 ("    /* Confirm standalone L1C mailbox magic, version, and advancing heartbeat via single aligned dw. */\n", "    trace(tty, \"radio core started\", 0);\n    /* Confirm standalone L1C mailbox magic, version, and advancing heartbeat via single aligned dw. */\n"),
 ("    uint32_t afe_ok = 0u;\n", "    trace(tty, \"radio core runs\", 0);\n    uint32_t afe_ok = 0u;\n"),
 ("    /* As LK leaves for the AP: SysTick off, sysctrl flags, chain 0x400 */\n", "    trace(tty, \"USB program copied\", 0);\n    /* As LK leaves for the AP: SysTick off, sysctrl flags, chain 0x400 */\n"),
])
