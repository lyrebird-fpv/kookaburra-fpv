<p align="center"><picture><source media="(prefers-color-scheme: dark)" srcset="docs/kookaburra-logo-dark.svg"><img src="docs/kookaburra-logo-light.svg" alt="Kookaburra" width="460"></picture></p>

# Kookaburra FPV

**Live digital FPV video from a WS VTX on G3 goggles, using only the goggles' own hardware.** No external receiver, USB Wi-Fi adapter or second pair of goggles.

It adds a **KOOKABURRA** entry to the goggles' *Select Aircraft* list. Pick it and the goggles find the VTX, connect to it and show its picture, with the signal strength, the VTX's voltage and temperature, and the Betaflight OSD.

Made for G3 goggles on firmware 01.00.1600, with WS digital VTXs. An independent and unofficial interoperability project, not affiliated with or endorsed by any manufacturer.

**Questions, testing and news: [join the Discord](https://discord.gg/A6nutuyaA).**

> [!WARNING]
> **Experimental: do not fly with this. Use it at your own risk.**
> - It has only been tested on the bench and in a few rooms, on one pair of goggles. See [Before flying](#before-flying).
> - It needs modified goggles. There is no known way to recover them if something goes badly wrong.
> - It is not meant for any other goggles or firmware version, and refuses to add its menu entry on another version.

> [!CAUTION]
> **Keep a fan on the VTX.** Without one it went from 43 to 91 °C in a minute in one test, and it was still getting hotter.

## Status

| Part | State |
|---|---|
| KOOKABURRA entry in the aircraft list | Working |
| Receiving with the goggles' own radio | Working |
| Keeping the VTX sending, using the goggles' own Wi-Fi chip | Working. Longest connection so far about 4 minutes, ended by a battery change |
| Live 720p picture in the goggles | Working in bench tests of up to 11 minutes |
| Stable link | Good once the picture is there. **Connecting is not:** the VTX often drops out just as its video should begin, and is away for about 20 s then. Finding it again after a battery change can take 30 to 60 s. Being worked on |
| Processor headroom | Very small: 0–4 % idle with a picture |
| Full-screen picture | Working in a short test with version 29, using the goggles' 2D graphics chip. Falls back to the 1:1 picture |
| Signal strength, VTX voltage and temperature, Betaflight OSD in the picture | Working in a short test with version 31. The strength is in dB from a zero of its own, not calibrated dBm |
| Range | A few rooms so far. At the far end the goggles still heard the VTX with 13–15 dB, but the VTX heard the goggles with only 2–3 dB, and the link dropped for about 2 s |
| Menu in the goggles (press the joystick): recording, goggle power, what is shown | Working. The VTX's own power is not in it any more: set that on the GX or through the flight controller. Changing it from here made the VTX drop out in a test |
| Recording to the SD card, by itself while the craft is armed | New in version 39, tested on a PC only |
| Binding | Working: the goggles learn the VTX's ID when its bind button is pressed |
| Calling the VTX with the G3's main radio instead of the Wi-Fi chip | **First success on 29 December**, in a [test version of its own](#using-the-main-radio-sparrow2). The VTX heard the goggles about 14 dB better. Runs of up to 55 s so far |
| Changing the VTX channel from the goggles | Planned |

### Measured on real goggles

Sessions on 27 and 28 December 2026, on 5805 MHz:

| | Version 27 | Version 29 | Version 31 | Version 37 |
|---|---|---|---|---|
| Picture | 1280×720, H.265 | the same, on the full panel | the same | the same |
| Frame rate while locked | mostly 90–100 fps | mostly 95–105 fps | mostly 95–105 fps | mostly 95–105 fps |
| Radio to display, median | 43 ms | 28 ms | 12 ms | 15 ms |
| Radio to display, 95th percentile | 114 ms | 84 ms | 78 ms | 77 ms |
| Longest connection | about 31 s | about 24 s | about 64 s | about 224 s |

"Radio to display" is not glass-to-glass latency: it leaves out the camera and the VTX.

## How it works

1. **Receive.** The goggles' radio delivers raw samples at 27 MS/s, with the radio program from OpenOFDM.
2. **Decode.** A decoder derived from Fire18Parrot's AVATAR-OPENRX turns the samples into H.265 on the goggles' four Cortex-A55 cores.
3. **Answer.** A WS VTX expects to hear from its goggles. The goggles' Wi-Fi chip sends those replies.
4. **Display.** The goggles' hardware video decoder shows the picture. BACK exits and returns the radio to normal.

### Making it fast enough

The first on-goggles speed test decoded QPSK at **0.12× real time**. The fast path in `src/fast.h` was written to close that gap, and a later test reached **1.34×**. It works on eight half-precision values at a time, with its own FFT and resampler and 8-bit error correction. The original decoder still finds the signal and handles any burst the fast path refuses.

## Using the main radio (Sparrow2)

> [!CAUTION]
> **Transmitting with the main radio is on hold.** The protection against an overheating radio amplifier turned out not to work: the temperatures that Sparrow showed were left over from the goggles' normal radio software. The version here now, S15, has its transmitting steps closed. **Do not run steps 3 and 4 of S11 or older.** Details are in [`sparrow/README.md`](sparrow/README.md). The main version calls through the Wi-Fi chip and is not affected by this.

The main version calls the VTX with the goggles' Wi-Fi chip. `sparrow/` holds a test version that calls it with the **G3's main radio** instead, the one that also receives the picture, at 4 dBm at most. On 29 December 2026 it ran on real goggles for the first time with a live picture:

- **The VTX hears the goggles about 14 dB better**: 21.7 dB instead of 7.4 dB, against the Wi-Fi chip at its low setting. This was the weak side of the link. More range is likely, but not tested yet.
- **The VTX answered in under a second**, both times. With the Wi-Fi chip it took 1.5 to 5 s in the tests of that day.
- **98.5 % of the video** arrived in 40 seconds at 100 pictures a second.
- **One radio does it all**, and the Wi-Fi chip stays off.

The delay is about the same. With version S11 the link also got over two short freezes of the goggles' software, 0.15 and 0.2 s, with the picture back after about a third of a second. The Windows app is [`sparrow/Kookaburra-Sparrow-Test.exe`](sparrow/Kookaburra-Sparrow-Test.exe), version S15, which only listens and measures. All tests and results are in [`sparrow/README.md`](sparrow/README.md); read that first.

## Timeline

| 2026 | |
|---|---|
| 27 Dec | First public version: live picture, menu entry, binding, OSD, signal readout. The tinkerglass mod is added |
| 28 Dec | **35**: can be kept after a restart, and removes its saved data. **36**: faster decoding, less delay, recording. **39**: back to the more reliable connection of version 32, recording while armed, no VTX power settings. First Sparrow version, on a PC only |
| 29 Dec | Sparrow S2 to S10: from no signal to the first live picture with the main radio alone. S11: gets over a short freeze. S12 and S13: the radio's temperatures were not live, so transmitting stops. S14: the chip's temperature is read live by our own program. S15: the same for the amplifiers, not tried on goggles yet |
| Next | Find the two amplifier sensors, and end transmitting by itself when they get too hot or stop answering |
| After that | Longer runs, the main radio in the goggles' own menu entry, and the tests below |

There are no dates for what comes next. Each step waits for the one before to work on real goggles.

## Before flying

**Nobody should fly with this yet.** These are open, roughly in this order. Until all of them are done, use it on the bench only.

**To be solved first**

- [x] The picture comes back quickly after a short freeze of the goggles: about a third of a second, both times, in one run with S11
- [ ] The temperatures of the goggles' radio (its amplifiers and chip, not the VTX) are read while it transmits. The chip's is read live since S14; the amplifiers' are still missing, so the cut-off for an overheating amplifier does not work yet. No transmitting with the main radio until this is solved
- [ ] What makes the goggles' software stand still is found
- [ ] Sparrow runs from the goggles' menu entry, without a PC

**On the bench, props off**

- [ ] 10 connections in a row, without one that fails or drops at the start
- [ ] 30 minutes without a break, on the goggles' battery, with the temperatures of goggles and VTX noted
- [ ] VTX battery pulled and plugged in again, 10 times: how long until the picture is back
- [ ] Signal covered and uncovered: the picture comes back by itself
- [ ] Arm and disarm, motors running without props: no break, and the recording starts and stops
- [ ] The control link keeps its full signal while the goggles transmit
- [ ] Delay from camera to eye, measured. So far only the part from radio to display is known
- [ ] The transmitted power, measured with an instrument
- [ ] More than one pair of goggles, and more than one VTX

**Outdoors, carried by hand**

- [ ] Walking away in the open: where the picture gets worse, and how it goes. It should fade, not freeze without a warning
- [ ] Around a corner and back, behind the body, with other video transmitters nearby
- [ ] The same distances with the original goggles, to compare

**The first flight**, only after all of that: a small whoop, in sight, over soft ground, low and slow, with somebody beside you, and ready to fly it by eye or to disarm if the picture goes.

## Requirements

- G3 goggles on firmware **01.00.1600**
- [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) with its PC Display mod
- A WS digital VTX on a **20 MHz** channel (developed with a WS V2 1S; others are untested)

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
5. Press the joystick for recording, goggle power, what is shown, and saved data. BACK ends it.

If the normal radio does not come back afterwards, restart the goggles.

### Recording

Recording begins by itself when you arm and stops about 3 seconds after you disarm. In the menu, *Record to SD card* can also be **OFF**, or **ON** for whenever there is a picture. **REC** and the time stand in the signal readout meanwhile.

- **Unplug the USB cable.** While the goggles are connected to a PC, they hand their SD card to it and cannot record. The readout says **UNPLUG USB** then.
- The files are in the folder `Kookaburra` on the card, as `KOOKA_0001.mp4` and so on: H.265, 720p, without the OSD. If your player does not open them, try VLC.
- A power cut costs about the last second. If the card is too slow, pictures are missing in the file, but the live picture does not wait for it.
- *Saved data* does not delete recordings.

### Reporting a test

Good or bad, please open a [test report](https://github.com/lyrebird-fpv/kookaburra-fpv/issues/new/choose). The log is in tinkerglass's diagnostics file, as `tinkerglass/run/kookaburra/session.log`. Nothing is uploaded by itself. For questions and general chat, use the [Discord](https://discord.gg/A6nutuyaA).

### The Windows helper

`Kookaburra-Helper.exe` is the tool for development: speed, radio and VTX tests, and the menu entry without a mod. It needs OpenOFDM as well. A built copy lies in this repository, [`Kookaburra-Helper.exe`](Kookaburra-Helper.exe), a test build of version 39. Windows may warn about it, because it is not signed. You can also build it yourself (see Building).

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

**The main radio**

- **[tinkerglass-mod-fpvos](https://github.com/bkleiner/tinkerglass-mod-fpvos)**: the radio programs that `sparrow/radio/` is built on. AGPL-3.0-or-later, parts MIT.
- **[sparrow2-research](https://github.com/old-Jerry/sparrow2-research)** by old-Jerry and **[o4-radio-lab](https://github.com/koorya/o4-radio-lab)** by koorya: published research that showed how the radio measures its temperatures. MIT.

**Code and ideas**

- Another developer, not named here, has been helping with code and ideas. The signal search that needs half the memory began with their code. Thank you!

See `third_party/AVATAR-OPENRX-NOTICES.md` for the full notices. If your work is used here and not credited properly, please open an issue.

## Licence

Copyright (C) 2026 the Kookaburra FPV contributors, and the authors credited above for their parts.

**Kookaburra's own code is GPL-2.0-only**, see `LICENSE`: the decoder, the live picture, the Wi-Fi chip program, the goggles' scripts and the Windows helper.

Three folders are **AGPL-3.0-or-later**, see the `LICENSE` in each: `rx/`, `menu/` and `sparrow/radio/`. They hold separate programs and the menu row, which contain code from tinkerglass, OpenOFDM and tinkerglass-mod-fpvos, so they have to keep that licence. `test/kookaburra.test.ts` runs inside tinkerglass's own tests and has the same licence.

Every source file names its licence at the top, except files taken over unchanged from tinkerglass and OpenOFDM. The OSD font is MIT. The decoder's tables are calculated in `third_party/tables.h`, from the published WiMAX code, three shift registers and the bit order in AVATAR-OPENRX's GPL source, which builds on MH1412's research.

Independent and unofficial. Not connected with any goggle or VTX manufacturer.
