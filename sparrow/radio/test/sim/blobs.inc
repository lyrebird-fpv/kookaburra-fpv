static void wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void make_synthetic_blobs(uint8_t pwr[8192], uint8_t rf[10240], uint8_t amt[24576]) {
    memset(pwr, 0, 8192u);
    memset(rf, 0, 10240u);
    memset(amt, 0, 24576u);

    /* pwr.bin:
     *   Band 3 (5470..5724 MHz, 255 ch/mode @ 0x0b0e): +18.0 dBm (36 half-dBm)
     *   Band 4 (5725..5874 MHz, 150 ch/mode @ 0x1504): +12.5 dBm (25 half-dBm),
     *          with 5725 MHz (ch 0) and 5845 MHz (ch 120) marked 0x9c (-100 = forbidden)
     *   Band 5 (5875..5924 MHz,  50 ch/mode @ 0x1ae0): +16.0 dBm (32 half-dBm) */
    for (uint32_t m = 0u; m < 10u; m++) {
        for (uint32_t c = 0u; c < 255u; c++) pwr[FPVOS_TX_PWR_B3_OFF + m * 255u + c] = 36u;
        for (uint32_t c = 0u; c < 150u; c++) pwr[FPVOS_TX_PWR_B4_OFF + m * 150u + c] = 25u;
        pwr[FPVOS_TX_PWR_B4_OFF + m * 150u + 0u]   = 0x9cu; /* 5725 MHz forbidden */
        pwr[FPVOS_TX_PWR_B4_OFF + m * 150u + 120u] = 0x9cu; /* 5845 MHz forbidden */
        for (uint32_t c = 0u; c < 50u; c++)  pwr[FPVOS_TX_PWR_B5_OFF + m * 50u + c]  = 32u;
    }

    /* rf_nvram.bin: antenna offsets (0.25 dB signed) + 79-entry monotonic TX gain LUTs
     * + 23-point temperature compensation curves for Bands 3, 4, 5. */
    for (uint32_t b = 3u; b <= 5u; b++) {
        rf[FPVOS_TX_RFNV_ANT_OFF + b * 8u + 0u] = (uint8_t)(int8_t)(-4); /* ANT0: -1.00 dB */
        rf[FPVOS_TX_RFNV_ANT_OFF + b * 8u + 1u] = (uint8_t)(int8_t)(0);  /* ANT1:  0.00 dB */
        rf[FPVOS_TX_RFNV_ANT_OFF + b * 8u + 2u] = (uint8_t)(int8_t)(+4); /* ANT2: +1.00 dB */
        rf[FPVOS_TX_RFNV_ANT_OFF + b * 8u + 3u] = (uint8_t)(int8_t)(-2); /* ANT3: -0.50 dB */

        /* Stock 79-entry LUT: e[0] low byte in [0x80..0xf8], shift 0; e[78] low byte in [1..0x30], shift <= 2. */
        uint8_t *gtbl = rf + FPVOS_TX_RFNV_GAIN_TBL + b * 0x13cu;
        for (uint32_t i = 0u; i < 79u; i++) {
            uint32_t rfic  = 0xc0u - (i * (0xc0u - 0x04u)) / 78u;
            uint32_t shift = (i < 60u) ? 0u : ((i < 70u) ? 1u : 2u);
            wr32(gtbl + i * 4u, (shift << 28) | rfic);
        }

        /* 23-point temperature curve: -50 C .. +60 C in 5 C steps */
        rf[FPVOS_TX_RFNV_TEMP_EN + b] = 1u;
        for (uint32_t i = 0u; i < 23u; i++) {
            int8_t dt_c = (int8_t)(-50 + (int)i * 5);
            int8_t dhdb = (int8_t)(((int)i - 10) / 2); /* 0 at dT=0, +4 at dT=+40 C */
            rf[FPVOS_TX_RFNV_TEMP_CURVE + b * 46u + i * 2u + 0u] = (uint8_t)dt_c;
            rf[FPVOS_TX_RFNV_TEMP_CURVE + b * 46u + i * 2u + 1u] = (uint8_t)dhdb;
        }
    }

    /* amt.bin: bit 7 factory-cal flag, MHz step = 20, cal_temp = 25 C (en = 1), linear frequency trims */
    amt[FPVOS_TX_AMT_FLAGS_OFF] = 0x80u;
    for (uint32_t b = 3u; b <= 5u; b++) {
        for (uint32_t a = 0u; a < 4u; a++) {
            amt[FPVOS_TX_AMT_STEP_BASE + b * 8u + a] = 20u;
            amt[FPVOS_TX_AMT_TEMP_BASE + b * 16u + a * 2u + 0u] = 25u;
            amt[FPVOS_TX_AMT_TEMP_BASE + b * 16u + a * 2u + 1u] = 1u;
        }
    }
    for (uint32_t a = 0u; a < 4u; a++) {
        for (uint32_t i = 0u; i < 75u; i++) {
            amt[FPVOS_TX_AMT_B4_CAL_BASE + a * 75u + i] = (uint8_t)(int8_t)((int)(i / 10u) - 3);
        }
    }
}
