<p align="center"><picture><source media="(prefers-color-scheme: dark)" srcset="docs/kookaburra-logo-dark.svg"><img src="docs/kookaburra-logo-light.svg" alt="Kookaburra" width="460"></picture></p>

# Kookaburra FPV

**Live digital FPV video from a WS VTX on G3 goggles, using only the goggles' own hardware.** No external receiver, USB Wi-Fi adapter or second pair of goggles.

It adds a **KOOKABURRA** entry to the goggles' *Select Aircraft* list. Pick it and the goggles find the VTX, connect to it and show its picture, with the signal strength, the VTX's voltage and temperature, and the Betaflight OSD.

Made for G3 goggles on firmware 01.00.1600, with WS digital VTXs. An independent and unofficial interoperability project, not affiliated with or endorsed by any manufacturer.

**Questions, testing and news: [join the Discord](https://discord.gg/A6nutuyaA).**

> [!WARNING]
> **Experimental: do not fly with this. Use it at your own risk.**
> - It has only been tested on the bench and carried around, on one pair of goggles. See [Before flying](#before-flying).
> - It needs modified goggles. There is no known way to recover them if something goes badly wrong.
> - It is not meant for any other goggles or firmware version, and refuses to add its menu entry on another version.

> [!CAUTION]
> **Keep a fan on the VTX.** Without one it went from 43 to 91 °C in a minute in one test, and it was still getting hotter.

## Status

| Part | State |
|---|---|
| KOOKABURRA entry in the aircraft list | Working |
| Receiving with the goggles' own radio | Working |
| Keeping the VTX sending, using the goggles' **main radio** | Working from the menu entry since version 40, at 4 dBm at most. Longest connection so far about 2 minutes |
| The same with the goggles' Wi-Fi chip | Working, and can still be chosen in the menu. Longest connection so far about 4 minutes |
| Live 720p picture in the goggles | Working in bench tests of up to 11 minutes |
| Stable link | Good near by. **Coming back after the VTX was out of reach is not proven:** with version 40 on the Wi-Fi chip the picture did not return, even with the VTX close again. Version 42 changes that; so far it is tested on a PC only |
| Processor headroom | Small: 1–13 % idle with a picture |
| Full-screen picture | Working, using the goggles' 2D graphics chip. Falls back to the 1:1 picture |
| Signal strength, VTX voltage and temperature, Betaflight OSD in the picture | Working. The strength is in dB from a zero of its own, not calibrated dBm |
| Range | **Not measured.** Over the Wi-Fi chip at its low setting the picture stayed good until a second before it was gone. Since version 42 the goggles say **SIGNAL FADING** and **TURN BACK** before that; not tried in the open yet |
| Menu in the goggles (press the joystick): recording, what transmits, what is shown | Working. The VTX's own power is not in it any more: set that on the GX or through the flight controller. Changing it from here made the VTX drop out in a test |
| Recording to the SD card | Working while armed (74 MB without a picture left out). Off by default with the main radio, to spare the processor |
| A log of every session | New in version 40: the last 30, on the goggles and on the SD card |
| Binding | Working over the Wi-Fi chip. Since version 43 the main radio does it too, and up to 8 VTXs are remembered. On real goggles two more VTXs were paired this way; finding a remembered one again among several is tested on a PC only |
| VTXs that send another picture than the 1S V2's 1280×720 | **Not working yet.** With one 2S VTX the video arrived, but nearly no picture was shown. The likely reason is another picture size; version 44 writes the VTX's own size into the log |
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

1. **Receive.** The goggles' radio delivers raw samples: at 22.4 MS/s with our build of the fpvos radio programs, or at 27 MS/s with the one from OpenOFDM when the Wi-Fi chip transmits.
2. **Decode.** A decoder derived from Fire18Parrot's AVATAR-OPENRX turns the samples into H.265 on the goggles' four Cortex-A55 cores.
3. **Answer.** A WS VTX expects to hear from its goggles. The goggles' main radio sends those replies, or their Wi-Fi chip.
4. **Display.** The goggles' hardware video decoder shows the picture. BACK exits and returns the radio to normal.

### Making it fast enough

The first on-goggles speed test decoded QPSK at **0.12× real time**. The fast path in `src/fast.h` was written to close that gap, and a later test reached **1.34×**. It works on eight half-precision values at a time, with its own FFT and resampler and 8-bit error correction. The original decoder still finds the signal and handles any burst the fast path refuses.

## Using the main radio (Sparrow2)

Since version 40 the KOOKABURRA entry calls the VTX with the **G3's main radio** (Sparrow2), the one that also receives the picture, at 4 dBm at most. The Wi-Fi chip stays off. What that improves, on the same goggles:

| | Wi-Fi chip, low setting | Main radio |
|---|---|---|
| The VTX hears the goggles with (median) | about 7 dB | **about 22 dB** |
| Video read while connected near by | 85–100 % each second (version 40) | **99–100 %** nearly all the time, for about 100 s (version 42) |
| Radio to display, typical | 11–90 ms (version 40) | 8–16 ms (version 42) |

Part of the shorter delay comes from version 41, which puts the picture before the goggles' other programs.

**The overheating protection works now.** An earlier warning here said that it did not, and transmitting was on hold for it. The radio now measures its two amplifiers itself, about six times a second. In four runs on real goggles, with the amplifiers off, the calls ended within 0.05 s when the limit was put below the temperature, and for good within a second when the readings stopped. While really transmitting, the amplifiers have stayed at 53 °C or below; the limit is 70 °C. **Do not use the transmitting steps of the old test versions S11 or older.**

**What can end the video in the air:** an amplifier at 70 °C (a warning comes at 62 °C), readings that stop, 30 minutes of transmitting in one go (a countdown shows for the last 5), or the VTX getting too hot or too far away.

`sparrow/` holds the source, a Windows test app and every test: [`sparrow/README.md`](sparrow/README.md).

## Timeline

| 2026 | |
|---|---|
| 27 Dec | First public version: live picture, menu entry, binding, OSD, signal readout. The tinkerglass mod is added |
| 28 Dec | **35**: can be kept after a restart, and removes its saved data. **36**: faster decoding, less delay, recording. **39**: back to the more reliable connection of version 32, recording while armed, no VTX power settings. First Sparrow version, on a PC only |
| 29 Dec | Sparrow S2 to S10: from no signal to the first live picture with the main radio alone. S11: gets over a short freeze. S12 and S13: the radio's temperatures were not live, so transmitting stops. S14: the chip's temperature is read live by our own program. S15: the same for the amplifiers, not tried on goggles yet |
| 30 Dec | Sparrow S16 to S18: both amplifier sensors found, and a cut-off that acts on live readings, proven with the amplifiers off. S19: transmitting again, 40 and 45 s with a good picture. **40**: the main radio in the goggles' menu entry, without a PC, and a log of every session. **41**: less delay; the log names what writes to the storage during a freeze. **42**: warnings before the signal is gone, a change for the picture that did not come back. **43**: several VTXs, paired by the main radio |
| 30 Dec, evening | First test of **43** on real goggles: two more VTXs paired by the main radio. One showed a picture for 2 minutes, but with more delay (23 ms in the middle, up to 106) and tearing: its signal was strong but not clean (SNR 15 dB instead of 22), its battery nearly empty, and the processor had no time left. The other, a 2S one, showed nearly no picture. **44**: the radio starts again with warm amplifiers, it is given back after a crash, the right one of several VTXs is found faster, nobody else's VTX is taken in the first minute after a loss, and the log says what picture a VTX sends. Tested on a PC only |
| Next | Pictures from VTXs that send another size. The cause of the delay and tearing. The picture comes back after the VTX was out of reach, on real goggles. Longer runs, and the tests below |

There are no dates for what comes next. Each step waits for the one before to work on real goggles.

## Before flying

**Nobody should fly with this yet.** These are open, roughly in this order. Until all of them are done, use it on the bench only.

**To be solved first**

- [x] The picture comes back quickly after a short freeze of the goggles: about a third of a second, both times, in one run with S11
- [x] The temperatures of the goggles' radio amplifiers are read while it transmits, and it stops when they get too hot or are not read any more
- [x] The main radio transmits from the goggles' menu entry, without a PC
- [ ] The picture comes back by itself after the VTX was out of reach
- [ ] Every paired VTX gives a picture, not only the 1S V2
- [ ] No extra delay and tearing when the signal is not clean
- [ ] The short freezes of the goggles' software (0.15 to 0.3 s) are gone, or shown to do no harm. They come together with waiting for the goggles' storage; the goggles' own flight recorder wrote the most around them

**On the bench, props off**

- [ ] 10 connections in a row, without one that fails or drops at the start
- [ ] 10 minutes without a break, on the goggles' battery, with the temperatures of goggles and VTX noted
- [ ] VTX battery pulled and plugged in again, 10 times: how long until the picture is back
- [ ] Signal covered and uncovered: the picture comes back by itself
- [ ] Arm and disarm, motors running without props: no break, and the recording starts and stops. Arming several times made no break in one run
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
4. The first time, press the VTX's bind button once when the goggles say *Looking for your VTX*. They remember it from then on.
5. Press the joystick for recording, what transmits, what is shown, and saved data.
6. Press BACK to end it, before you switch the goggles off: that saves the log. Open it afresh for every battery.

**Several VTXs:** press each one's bind button once. After that the goggles look for the last five by turns, and connect to the one that is on. Switch on one at a time.

The first line of the readout says **MAIN** or **WIFI**: what is transmitting.

If the normal radio does not come back afterwards, restart the goggles.

### Recording

*Record to SD card* in the menu is **OFF** at first while the main radio transmits, because the processor has little left. **WHEN ARMED** begins when you arm and stops about 3 seconds after you disarm; **ON** records whenever there is a picture. **REC** and the time stand in the signal readout meanwhile.

- **Unplug the USB cable.** While the goggles are connected to a PC, they hand their SD card to it and cannot record. The readout says **UNPLUG USB** then.
- The files are in the folder `Kookaburra` on the card, as `KOOKA_0001.mp4` and so on: H.265, 720p, without the OSD. If your player does not open them, try VLC.
- A power cut costs about the last second. If the card is too slow, pictures are missing in the file, but the live picture does not wait for it.
- *Saved data* does not delete recordings.

### Reporting a test

Good or bad, please open a [test report](https://github.com/lyrebird-fpv/kookaburra-fpv/issues/new/choose). If a picture could not be shown, or the VTX sends other video headers than ours, version 44 also keeps the first seconds of that video, and *Logs for Claude* puts them into the zip: look at what the camera saw before you share it. The logs of all sessions are copied to the PC by *Logs for Claude* in the Windows helper, and lie on the SD card in `Kookaburra/logs`. With the mod, the log is in tinkerglass's diagnostics file, as `tinkerglass/run/kookaburra/session.log`. Nothing is uploaded by itself. For questions and general chat, use the [Discord](https://discord.gg/A6nutuyaA).

### The Windows helper

`Kookaburra-Helper.exe` is the tool for development: speed, radio and VTX tests, and the menu entry without a mod. It needs OpenOFDM as well. A built copy lies in this repository, [`Kookaburra-Helper.exe`](Kookaburra-Helper.exe), a test build of version 44. This is the only way to get the main radio in the menu entry so far: the mod still uses the Wi-Fi chip. Windows may warn about it, because it is not signed. You can also build it yourself (see Building).

## This software transmits

The goggles' main radio or their Wi-Fi chip sends on 5.8 GHz to keep the VTX running, also while they look for one. The main radio is held to 4 dBm, worked out from the goggles' calibration and not measured. The Wi-Fi chip starts on low; its higher settings reach further, but **may not be allowed where you are**: check your local rules. Only use it with your own VTX.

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
| `sparrow/` | the main radio's programs, and the test app for them |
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
