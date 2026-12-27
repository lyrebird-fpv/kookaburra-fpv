# Tests

| | |
|---|---|
| `run.sh` | simulated recordings: every modulation, noise, lost samples, a real H.265 stream, and the timing and VTX tests |
| `kookaburra.test.ts` | loading the menu entry, with tinkerglass's own `tgd` built for this PC. Copy it into tinkerglass's `device/runtime/tgd/test` and set `KOOKABURRA` to this folder |
| `../menu/test/wide_test.sh` | the full-screen add-on against a pretended display. `BRIDGE` is tinkerglass's `mods/pcdisplay/bridge` |
| `level_test.c` | the automatic sensitivity in `rx/level.h`: `gcc -O2 test/level_test.c -lm` |
| `rx_fake.c` | a pretended radio, so that `kooka-rx` runs on a PC |
| `live/`, `emulator/` | the live picture against an emulated Wi-Fi chip, see `emulator/README.md`. `MOD=1` runs it the way the tinkerglass mod does |
