# Kookaburra, Sparrow test

A test version beside [Kookaburra](https://github.com/lyrebird-fpv/kookaburra-fpv): the G3's main radio (Sparrow2) sends the calls to the WS VTX instead of the Wi-Fi chip, at 4 dBm at most. Independent and unofficial.

> [!CAUTION]
> **Version S15, which is here now, does not transmit with the main radio.** Its steps 3 and 4 are closed, because the protection against an overheating radio amplifier does not work yet.
> **If you still have S11 or older, do not run its steps 3 and 4.** Those versions showed temperatures and claimed to act on them. In fact they were left over from the goggles' normal radio software and never changed during a run.
> Step 1 calls the VTX through the Wi-Fi chip, step 2 keeps the amplifier off. Neither is affected.

> [!WARNING]
> **For the bench only. Do not fly with this.**
> - It has run on **one** pair of goggles with **one** VTX, for a little over three minutes of transmitting in all.
> - 4 dBm is worked out from the goggles' own calibration tables, not measured.
> - A radio amplifier can be damaged by sending wrongly. The limits below make that less likely, they cannot rule it out. Do not raise them.

## Where it stands

Since 29 December 2026 the G3 receives live video from a WS VTX **with nothing but its main radio**: that radio receives the picture and makes the calls, and the Wi-Fi chip is not involved. The best run so far, with version S11, lasted the whole 55 seconds and got over two freezes.

Transmitting is on hold until the temperatures of the radio can be read while it runs. Half of that works: **our own program now measures the chip's temperature live**, within 0.5 °C of the normal software in four runs. The two amplifier sensors, which matter most, are still missing. S15 is meant to read them and has **only run on a PC so far**.

## What the main radio improves

Same goggles, same VTX, on the bench on the same evening. The first three columns are version S10, minutes apart; the last is S11:

| | Calls from the Wi-Fi chip, low setting | Main radio, 40 s | Main radio, 55 s | Main radio, 55 s with two freezes (S11) |
|---|---|---|---|---|
| The VTX hears the goggles with (median) | 7.4 dB | **21.7 dB** | **21.8 dB** | **21.7 dB** |
| Until the VTX answers | about 5 s (1.5 s in an earlier test) | **under 1 s** | **under 1 s** | **under 1 s** |
| Video blocks read | 97 % | 98.5 % | 95 % | 98.9 % |
| Pictures a second | 100 | 100 | 100, until a break after 51 s | 100, apart from the freezes |
| Radio to display, median | 8 ms | 10 ms | 11 ms | 9 ms |

- **The VTX hears the goggles about 14 dB better.** The calls to the VTX were the weak side of the link: in the earlier range test the VTX heard the goggles with only 2–3 dB while the goggles still heard it with 13–15 dB. What this means for range has **not** been tested yet.
- **One radio does it all.** It listens and calls on the same clock and through the goggles' own antennas, and the Wi-Fi chip stays off in the last two steps.
- **The decoder is no faster by it.** The delay is about the same as before.

**Getting over a freeze:** with S10 the goggles' software once stood still for about 0.15 s. The radio ended the calls by itself, as it should, and they began again, but the picture did not come back in the 3 seconds that were left. With S11 the calls go on in the rhythm that they had. The test freezes on purpose for 0.15 and 0.2 s, and both times the picture was back after about a third of a second. That is one run; why the software stood still by itself is not known yet.

## Trying it

`Kookaburra-Sparrow-Test.exe` (Windows, version S15) has four steps:

1. Finds your VTX, or pairs it when you press its bind button once, and shows the picture through a radio program that cannot transmit. The Wi-Fi chip calls the VTX as Kookaburra always does. A newly paired VTX then belongs to the G3 and has to be paired again to use it with other goggles.
2. The protections, a practice run, and about a minute of reading the radio's temperature sensors, all with the amplifier off. The VTX can stay off, and it can be run without step 1.
3. 40 seconds of calls through the main radio. **Closed in this version.**
4. 55 seconds of the same, with two short freezes on purpose. **Closed in this version.**

One line in the results of step 2 says that "the temperatures can be read". That is the old check, which only sees what the normal software left behind.

It needs a G3 on firmware 01.00.1600 with tinkerglass and its PC Display. There is no VTX ID to type in. Props off, a fan on the VTX, 1 to 2 m apart. *Stop and remove from the goggles* takes everything off again. The Kookaburra Helper is separate and is not touched. Everything is in the radio's memory only and gone with a restart.

## The temperatures of the goggles' radio

The radio's normal main program measures them. Sparrow replaces that program, so it has to do the measuring itself.

| | How the normal software does it | In Sparrow |
|---|---|---|
| **Chip** | Five sensors that are measured all the time: (650 − raw value) / 3.376 °C, averaged | **Works**, tried on real goggles with S14 |
| **Amplifiers** | Two resistors that fall with the temperature, on 2 of 12 inputs that measure only when asked | S14 did not ask. S15 does, not tried on goggles yet. **Which two inputs they are on is not known** |

The four runs of S14, in °C:

| Run | Normal software, just before | Ours, first reading | Ours, about a minute later |
|---|---|---|---|
| 1, cool | 46.8 | 46.6 | 49.5 |
| 2, about 5 minutes later | 49.5 | 49.0 | 49.9 |
| 3, straight after | 49.5 | 49.1 | 49.9 |
| 4, straight after | 50.0 | 49.6 | 50.4 |

What comes before steps 3 and 4 open again: both amplifier sensors found and checked against the normal software at more than one temperature; the cut-off working from live readings; and transmitting ending by itself when the readings stop or make no sense.

## What limits the transmitter

In the radio core, not to be changed from outside:

- 4 dBm at most, worked out from the goggles' own calibration tables
- one call of 1.14 ms at most, and 17 % of the time at most
- silence 0.1 s after the goggles' program last said something
- the amplifier is checked after every call
- **one minute of calls at most without a new temperature reading**. As there never is one, that is one minute for each start of the radio

**Not working:** the temperature limits of the original (less power from 80 °C, none from 85 °C) are in the program, but there is no live temperature for them to act on yet. That is why the transmitting steps are closed.

The USB side measures every call and refuses one that is too strong. The goggles' side also ends the calls when the goggles' own processor reaches 80 °C or gets 15 °C warmer. That sensor is a different one and does work, but it is not at the amplifier. The check of the radio's own temperatures before a start only sees what the normal software left behind. Another build of the radio core (`l1c-rx.bin`) has no way to transmit; it is the one for listening.

## Timeline

| 2026 | |
|---|---|
| 28 Dec | **S1**: first version. Ran on a PC only, with the radio's real programs in a simulated chip |
| 29 Dec | **S2**: the search for the signal needs half the memory, from code shared by another developer |
| | **S3**: step 1 finds or pairs the VTX by itself. On real goggles it did not find the VTX |
| | **S4, S5**: the receiver's constant offset is taken out, and the VTX's other way of answering is understood |
| | **S6**: a faster search that the radio cannot overtake. **First live picture through the new radio program**, about 38 s |
| | **S7**: the search asks for the plain way of answering. The connection no longer drops at the start |
| | **S8, S9**: the place of the temperatures is found. They were taken for live readings, which they are not. **First transmission of the main radio**, but the VTX does not answer: the calls went out 0.5 % too fast |
| | **S10**: the calls go out at the right speed. **First live picture with the main radio alone** |
| | **S11**: after a freeze the calls go on in the rhythm that they had, so the VTX need not look for the goggles again. **The whole 55 seconds, over two freezes** |
| | **S12, S13**: the old values are cleared before the radio is loaded. They stay at zero: nothing measures while Sparrow runs |
| | **S14**: our own program reads the sensors. **The chip's temperature is right and live.** The transmitting steps are closed |
| | **S15**: asks the amplifier inputs for a reading, as the goggles' boot loader does. Not tried on goggles yet |
| Next | Find the two amplifier inputs, then a cut-off that acts on live readings, then its tests, then transmitting again |

## Every test on real goggles

One pair of goggles, one VTX, on the bench, 29 December 2026. In the runs with "Wi-Fi calls" the main radio only received.

| Version | What | Result |
|---|---|---|
| S3, S4, S5 | Wi-Fi calls | The VTX was not found |
| S6 | Wi-Fi calls | First picture, about 38 s. Had to be paired again first; 2 of the protections did not answer as they should |
| S7 | Wi-Fi calls | 58 s of picture. Protections failed: the temperatures were looked for in the wrong place |
| S8, two runs | Wi-Fi calls | 52 s and 37 s without a drop, 98 % and 96 % of the video. Protections still failed |
| S9 | Wi-Fi calls | 47 s without a drop, 98 % |
| S9 | Protections, amplifier off | All answered as they should. The one about temperatures turned out to be wrong later |
| S9 | **Main radio**, 40 s | About 5,300 calls, none missed. The VTX did not answer: they were 0.5 % too fast |
| S10 | Wi-Fi calls | 97 % of the video |
| S10 | **Main radio**, 40 s | **First picture with the main radio alone**, 98.5 % |
| S10 | **Main radio**, 55 s | 95 %. Broke after 51 s, when the goggles' software stood still for 0.15 s |
| S11 | Wi-Fi calls | 86 % of the video |
| S11 | **Main radio**, 40 s | 98.2 % |
| S11 | **Main radio**, 55 s, two freezes on purpose | 98.9 %. The picture came back both times |
| S12 | Is anything measuring the temperatures? | Broke off: the boot loader stopped at two registers that it should not have been asked for. The radio came back to normal. Old values were seen before anything was loaded |
| S13 | The same, without those registers | **Nothing measures.** All values stay at zero after they are cleared |
| S14, four runs | Reading the sensors ourselves | **Chip: right and live.** Amplifiers: those inputs did not measure |

After the runs with the main radio, the normal software read 49 to 53 °C at the amplifiers. During a run nobody was measuring.

What has to be tested before anybody flies with it is in the [main README](../README.md#before-flying).

## What is in here

- `radio/dsp`, `radio/include`: the radio's own programs, from [tinkerglass-mod-fpvos](https://github.com/bkleiner/tinkerglass-mod-fpvos) (AGPL-3.0-or-later, parts MIT). `radio/patch.py` holds every change to its files, one by one; `ap_sparrow.c` is new.
- `radio/host`: `sparrow-rx`, the goggles' side of it (AGPL-3.0-or-later), a program of its own.
- `src`, `third_party`, `sparrow.sh`, `app`: Kookaburra's decoder at the radio's own 22.4 MS/s, the script and the Windows app (GPL-2.0-only).
- `radio/test/sim`: the two radio programs in emulated processors against a model of the radio's registers. It works out from the amplifier's own switches when something is on the air.

## Thanks

- To the authors of tinkerglass-mod-fpvos, whose radio programs this is built on.
- To [old-Jerry/sparrow2-research](https://github.com/old-Jerry/sparrow2-research), [koorya/o4-radio-lab](https://github.com/koorya/o4-radio-lab) and [OpenDJI](https://github.com/LAP87/OpenDJI), whose published research showed how the radio measures its temperatures.
- To another developer, not named here, who has been helping with code and ideas. The search that needs half the memory began with their code.

## Building

`sh build.sh` needs gcc-arm-none-eabi, the aarch64 cross compilers and Go. The app ends up in `bin/`.

## Licence

`radio/` is AGPL-3.0-or-later, see `radio/LICENSE` and `radio/NOTICE`. The rest is GPL-2.0-only, see `LICENSE`. They are separate programs; the Windows app carries both and copies them to the goggles.
