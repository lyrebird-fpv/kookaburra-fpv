<p align="center"><picture><source media="(prefers-color-scheme: dark)" srcset="docs/kookaburra-logo-dark.svg"><img src="docs/kookaburra-logo-light.svg" alt="Kookaburra" width="460"></picture></p>

# Kookaburra FPV

**Live digital FPV video from a WS VTX on G3 goggles, using only the goggles' own hardware.** No external receiver, USB Wi-Fi adapter or second pair of goggles.

It adds a **KOOKABURRA** entry to the goggles' *Select Aircraft* list. Pick it and the goggles find the VTX, connect to it and show its picture, with the signal strength, the VTX's voltage and temperature, and the Betaflight OSD.

Made for G3 goggles on firmware 01.00.1600, with WS digital VTXs. An independent and unofficial interoperability project, not affiliated with or endorsed by any manufacturer.

> [!WARNING]
> **Experimental: do not fly with this. Use it at your own risk.**
> - The longest live picture so far lasted about 64 seconds.
> - It needs modified goggles. There is no known way to recover them if something goes badly wrong.
> - It is not meant for any other goggles or firmware version, and refuses to add its menu entry on another version.

> [!CAUTION]
> **Keep a fan on the VTX.** Without one it went from 43 to 91 °C in a minute in one test, and it was still getting hotter.

## Status

| Part | State |
|---|---|
| KOOKABURRA entry in the aircraft list | Working |
| Receiving with the goggles' own radio | Working |
| Keeping the VTX sending, using the goggles' own Wi-Fi chip | Working in a short test |
| Live 720p picture in the goggles | Working in a short test |
| Stable link | Better, not finished. Version 29 kept its sensitivity in range and found the VTX again by itself after a power cut, about 13 s after its signal was back. One gap of about 0.3 s, cause not certain; version 30 keeps its logs in memory while it runs and records what the goggles did at such a moment |
| Processor headroom | Small: 0–12 % idle in version 31, and about 15 % of the pictures were left out on the way to the panel. Version 32 gives the display more priority; not measured yet |
| Full-screen picture | Working in a short test with version 29, using the goggles' 2D graphics chip. Falls back to the 1:1 picture |
| Signal strength, VTX voltage and temperature, Betaflight OSD in the picture | Working in a short test with version 31. The strength is in dB from a zero of its own, not calibrated dBm |
| Range | A few rooms so far. At the far end the goggles still heard the VTX with 13–15 dB, but the VTX heard the goggles with only 2–3 dB, and the link dropped for about 2 s |
| Menu in the goggles (press the joystick): VTX power, power bypass, goggle power | New in version 32; its result on real goggles is not confirmed yet |
| Binding | The goggles learn the VTX's ID when its bind button is pressed; tried only against recordings and an emulated Wi-Fi chip |
| Changing the VTX channel from the goggles | Planned |

### Measured on real goggles

Three sessions on 27 December 2026, on 5805 MHz:

| | Version 27 | Version 29 | Version 31 |
|---|---|---|---|
| Picture | 1280×720, H.265 | the same, on the full panel | the same |
| Frame rate while locked | mostly 90–100 fps | mostly 95–105 fps | mostly 95–105 fps |
| Radio to display, median | 43 ms | 28 ms | 12 ms |
| Radio to display, 95th percentile | 114 ms | 84 ms | 78 ms |
| Longest connection | about 31 s | about 24 s | about 64 s |

"Radio to display" is not glass-to-glass latency: it leaves out the camera and the VTX.

## How it works

1. **Receive.** The goggles' radio delivers raw samples at 27 MS/s, through radio access from the OpenOFDM mod.
2. **Decode.** A decoder derived from Fire18Parrot's AVATAR-OPENRX turns the samples into H.265 on the goggles' four Cortex-A55 cores.
3. **Answer.** A WS VTX expects to hear from its goggles. The goggles' Wi-Fi chip sends those replies.
4. **Display.** The goggles' hardware video decoder shows the picture. BACK exits and returns the radio to normal.

### Making it fast enough

The first on-goggles speed test decoded QPSK at **0.12× real time**. The fast path in `src/fast.h` was written to close that gap, and a later test reached **1.34×**. It works on eight half-precision values at a time, with its own FFT and resampler and 8-bit error correction. The original decoder still finds the signal and handles any burst the fast path refuses.

## Requirements

- G3 goggles on firmware **01.00.1600**
- [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) with the OpenOFDM and PC Display mods
- A WS digital VTX on a **20 MHz** channel (developed with a WS V2 1S)
- A Windows PC and a USB cable

## Using it

1. Fit the VTX's antenna and point a fan at it.
2. Connect the goggles by USB and start `Kookaburra-Helper.exe`. There is no download yet, so build it first (see Building). It finds adb, or offers to download it from Google.
3. Follow the steps in the app to add the menu entry. The goggles' menu goes dark for up to two minutes while it restarts.
4. On the goggles, open *Select Aircraft* and choose **KOOKABURRA**.

The menu entry is loaded into the goggles' memory. If the normal radio does not come back afterwards, restart the goggles.

**Stop and remove** in the app ends whatever is running, returns the radio to normal and deletes the helper's files.

### Logs

The helper saves `Kookaburra logs.zip` in `Kookaburra recordings` in your user folder. Nothing is uploaded. Attach that file when you report a problem.

## This software transmits

The goggles' Wi-Fi chip sends on 5.8 GHz to keep the VTX running. Check that this is allowed where you are, and only use it with your own VTX.

## Building

Needs Linux or WSL with Go, `g++`, `gcc-aarch64-linux-gnu`, `g++-aarch64-linux-gnu`, `curl` and Zig (`pip install ziglang`) for the Windows build. `build.sh` downloads the decoder's tables from AVATAR-OPENRF and checks them.

```sh
./build.sh
test/run.sh   # needs numpy; ffmpeg enables the video test
```

### What is where

| Folder | |
|---|---|
| `src/`, `third_party/` | `kooka-core`: decoder, live picture and the calls to the VTX |
| `rx/` | `kooka-rx`: takes the samples from the goggles' radio |
| `chip/` | the small program that runs on the goggles' Wi-Fi chip |
| `menu/` | the menu entry, its messages and the full-screen add-on |
| `app/` | the Windows helper |
| `*.sh` | the scripts that run on the goggles |
| `test/` | see `test/README.md` |

## Credits

Kookaburra builds on other people's work.

**Video decoding**

- **[Fire18Parrot](https://github.com/Fire18Parrot)**: [AVATAR-OPENRF](https://github.com/Fire18Parrot/AVATAR-OPENRF) (called AVATAR-OPENRX until 25 December 2026), the open receiver this decoder is derived from. GPL-2.0-only. The exact commit is in `third_party/AVATAR-OPENRX-COMMIT`. Changed here: one antenna, 22.4 MS/s input, a tracking path that skips the search, and the fast path in `src/fast.h`.
- **OSD font**: the Betaflight font of the HDZero goggles, from [hdzero-goggle](https://github.com/hd-zero/hdzero-goggle). MIT, see `menu/osd/FONT-LICENSE.md`.
- **[MH1412](https://github.com/mh1412)**: [Artosyn-Reverse-Engineering](https://github.com/mh1412/Artosyn-Reverse-Engineering), the protocol research and tables that decoder builds on.
- **William Myers**: `wimax_ldpc_lib`, the source of the error-correction graph. MIT.

**The goggles**

- **[tinkerglass](https://github.com/tinkerglass-org/tinkerglass)** by zuim and contributors: the mod platform. AGPL-3.0-or-later.
- **[OpenOFDM](https://github.com/OpenOFDM/openofdm)**, started by yi5 (0x796935), with the DSP engine by [earlynerd](https://github.com/earlynerd/tinkerglass-mod-open-ofdm): access to the goggles' raw radio samples. AGPL-3.0-or-later.
- **[OpenDJI](https://github.com/LAP87/OpenDJI)** by LAP87 and contributors: the receive hook and radio bring-up that OpenOFDM uses.

See `third_party/AVATAR-OPENRX-NOTICES.md` for the full notices. If your work is used here and not credited properly, please open an issue.

## Licence

Copyright (C) 2026 the Kookaburra FPV contributors, and the authors credited above for their parts.

**Kookaburra's own code is GPL-2.0-only**, see `LICENSE`: the decoder, the live picture, the Wi-Fi chip program, the goggles' scripts and the Windows helper.

Two folders are **AGPL-3.0-or-later**, see the `LICENSE` in each: `rx/` and `menu/`. They hold separate programs that contain code from tinkerglass and OpenOFDM, so they have to keep that licence. `test/kookaburra.test.ts` runs inside tinkerglass's own tests and has the same licence.

Every source file names its licence at the top, except files taken over unchanged from tinkerglass and OpenOFDM. The OSD font is MIT. The decoder's tables (`tables.bin`) are not in this repository: `build.sh` downloads them, and `third_party/AVATAR-OPENRX-NOTICES.md` says where they come from and on what terms.

Independent and unofficial. Not connected with any goggle or VTX manufacturer.
