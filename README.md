<p align="center"><picture><source media="(prefers-color-scheme: dark)" srcset="docs/kookaburra-logo-dark.svg"><img src="docs/kookaburra-logo-light.svg" alt="Kookaburra" width="460"></picture></p>

# Kookaburra FPV

**Live digital FPV video from a WS VTX on G3 goggles, using only the goggles' own hardware.** No external receiver, USB Wi-Fi adapter or second pair of goggles.

It adds a **KOOKABURRA** entry to the goggles' *Select Aircraft* list. Pick it and the goggles find the VTX, connect to it and show its picture, with the signal strength, the VTX's voltage and temperature, and the Betaflight OSD.

Made for G3 goggles on firmware 01.00.1600, with WS digital VTXs. An independent and unofficial interoperability project, not affiliated with or endorsed by any manufacturer.

**Questions, testing and news: [join the Discord](https://discord.gg/A6nutuyaA).**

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
| Processor headroom | Small: 0–12 % idle in versions 31 and 32, and once it reaches 0 the delay grows and blocks go missing. Version 36 needs about 30 % less computing for a block, by an estimate on a PC, and leaves out a stretch instead of falling behind; not measured on goggles yet |
| Recording to the SD card | New in version 36, tested on a PC only |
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

1. **Receive.** The goggles' radio delivers raw samples at 27 MS/s, with the radio program from OpenOFDM.
2. **Decode.** A decoder derived from Fire18Parrot's AVATAR-OPENRX turns the samples into H.265 on the goggles' four Cortex-A55 cores.
3. **Answer.** A WS VTX expects to hear from its goggles. The goggles' Wi-Fi chip sends those replies.
4. **Display.** The goggles' hardware video decoder shows the picture. BACK exits and returns the radio to normal.

### Making it fast enough

The first on-goggles speed test decoded QPSK at **0.12× real time**. The fast path in `src/fast.h` was written to close that gap, and a later test reached **1.34×**. It works on eight half-precision values at a time, with its own FFT and resampler and 8-bit error correction. The original decoder still finds the signal and handles any burst the fast path refuses.

## Requirements

- G3 goggles on firmware **01.00.1600**
- [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) with its PC Display mod
- A WS digital VTX on a **20 MHz** channel (developed with a WS V2 1S, also tried with a 2S one)

The radio program from OpenOFDM 0.2.3 is included, so OpenOFDM itself does not have to be installed.

## Installing it as a tinkerglass mod

**There is no release yet.** The mod builds and passes its tests on a PC, but has not run on real goggles. Once there is a release:

1. On the tinkerglass page, turn on **Developer mode** and tick **Show and install untrusted mods**.
2. Add `https://github.com/lyrebird-fpv/kookaburra-fpv` as a mod repository.
3. Choose Kookaburra FPV and PC Display, then **Preview** and **Try until restart**. That loads them into memory only: a restart takes them off again.

### Keeping it after a restart

Only do this once a try has worked on your goggles.

1. Choose the same mods again, press **Preview** and then **Apply this plan** (or **End try and apply this plan**). tinkerglass writes them to the goggles' storage.
2. Leave tinkerglass's start at power-on switched on. Without it nothing is loaded after a restart.

*Kept after restart* in Kookaburra's menu then says **YES**. A kept Kookaburra only puts its entry into *Select Aircraft* at power-on. It transmits nothing until you open it.

If the goggles' menu does not start properly with it, tinkerglass goes back to the normal one by itself. You can also tap BACK repeatedly while the goggles start, which skips tinkerglass for that start.

### Removing it

1. **Your data:** open KOOKABURRA with a VTX connected, press the joystick, set *Saved data* to **Delete on exit** and press OK twice, then BACK. That deletes the VTX's ID, the settings and the logs. Save a log that you still need first.
2. **The mod:** on the tinkerglass page, unselect Kookaburra, press **Preview** and then **Apply this plan**. After a try, a restart does the same.

To take off tinkerglass and all of its mods at once, use its **Uninstall and remove settings**.

## Using it

1. Take the props off, fit the VTX's antenna and point a fan at it.
2. Close OpenOFDM and PC Display, and turn off Wi-Fi, hotspot and Screen Cast on the goggles.
3. Open *Select Aircraft* and choose **KOOKABURRA**.
4. The first time, press the VTX's bind button when the goggles say *Looking for your VTX*. They remember it from then on.
5. Press the joystick for VTX power, power bypass, goggle power, recording and saved data. BACK ends it.

If the normal radio does not come back afterwards, restart the goggles.

### Recording

Set *Record to SD card* to **ON** for this session, or to **ALWAYS**. The video goes into the folder `Kookaburra` on the goggles' SD card, as `KOOKA_0001.mp4` and so on (H.265, 720p, without the OSD). A power cut costs about the last second. If the card is too slow, pictures are missing in the file, but the live picture does not wait for it.

*Saved data* does not delete recordings.

### If the picture drops out

- Look at the VTX's voltage in the readout: yellow is under 3.4 V a cell, red under 3.2 V. A VTX that runs short of power restarts, which takes about 20 seconds. Kookaburra goes on calling it meanwhile.
- Change the VTX's power on the bench only. The menu refuses it while the craft is armed.

### Reporting a test

Good or bad, please open a [test report](https://github.com/lyrebird-fpv/kookaburra-fpv/issues/new/choose). The log is in tinkerglass's diagnostics file, as `tinkerglass/run/kookaburra/session.log`; `flight.log` beside it is a short version that also survives a power cut. Nothing is uploaded by itself. For questions and general chat, use the [Discord](https://discord.gg/A6nutuyaA).

### The Windows helper

`Kookaburra-Helper.exe` is the tool for development: speed, radio and VTX tests, and the menu entry without a mod. It needs OpenOFDM as well. There is no download, so build it first (see Building).

## This software transmits

The goggles' Wi-Fi chip sends on 5.8 GHz to keep the VTX running. Goggle power starts on low. Higher settings reach further, but **may not be allowed where you are**: check your local rules before you choose one. Only use it with your own VTX.

## Building

Needs Linux or WSL with Go, `g++`, `gcc-aarch64-linux-gnu`, `g++-aarch64-linux-gnu` and Zig (`pip install ziglang`) for the Windows build. For the tinkerglass mod, see `mod/README.md`.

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
| `mod.json`, `mod/`, `assets/` | the tinkerglass mod |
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

Two folders are **AGPL-3.0-or-later**, see the `LICENSE` in each: `rx/` and `menu/`. They hold separate programs and the menu row, which contain code from tinkerglass and OpenOFDM, so they have to keep that licence. `test/kookaburra.test.ts` runs inside tinkerglass's own tests and has the same licence.

Every source file names its licence at the top, except files taken over unchanged from tinkerglass and OpenOFDM. The OSD font is MIT. The decoder's tables are calculated in `third_party/tables.h`, from the published WiMAX code, three shift registers and the bit order in AVATAR-OPENRX's GPL source, which builds on MH1412's research.

Independent and unofficial. Not connected with any goggle or VTX manufacturer.
