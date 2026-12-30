# Kookaburra, Sparrow test

A test version beside [Kookaburra](https://github.com/lyrebird-fpv/kookaburra-fpv): the G3's main radio (Sparrow2) sends the calls to the WS VTX instead of the Wi-Fi chip, at 4 dBm at most. Independent and unofficial.

> [!CAUTION]
> **Do not run steps 3 and 4 of version S11 or older.** Those versions showed temperatures of the radio's amplifiers and claimed to act on them, but they were left over from the goggles' normal software. Since S18 they are live, and the cut-off works.

> [!WARNING]
> **For the bench only. Do not fly with this.**
> - It has run on **one** pair of goggles with **one** VTX, for a few minutes of transmitting at a time.
> - 4 dBm is worked out from the goggles' own calibration tables, not measured.
> - A radio amplifier can be damaged by sending wrongly. The limits below make that less likely, they cannot rule it out. Do not raise them.

## Where it stands

Since 29 December 2026 the G3 receives live video from a WS VTX **with nothing but its main radio**: that radio receives the picture and makes the calls, and the Wi-Fi chip is not involved.

Since 30 December the radio **measures its own amplifiers while it runs**, and ends the calls when they get too hot or when the readings stop. That was the condition for transmitting again. The same programs are now in Kookaburra's own menu entry (version 40 and later), which runs without a PC. This folder is their source, and the test app for them.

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

`Kookaburra-Sparrow-Test.exe` (Windows, version S21, built before the fixes of Kookaburra 44):

1. Finds your VTX, or pairs it when you press its bind button once, and shows the picture through a radio program that cannot transmit. The Wi-Fi chip calls the VTX. A newly paired VTX then belongs to the G3 and has to be paired again to use it with other goggles.
2. The protections and a practice run that also tries the overheat cut-off, all with the amplifier off.
3. 40 seconds of calls through the main radio.
4. Two, five and ten minutes of the same, one after the other. Not run on real goggles yet.

Each step opens when the one before has passed. *Automatic cut-off test* runs step 2 three times by itself. In the timed runs the calls also end when the VTX says that it is 85 °C warm.

It needs a G3 on firmware 01.00.1600 with tinkerglass and its PC Display. There is no VTX ID to type in. Props off, a fan on the VTX, 1 to 2 m apart. *Stop and remove from the goggles* takes everything off again. The Kookaburra Helper is separate and is not touched. Everything is in the radio's memory only and gone with a restart.

## The temperatures of the goggles' radio

The radio's normal main program measures them. Sparrow replaces that program, so it has to do the measuring itself.

| | How the normal software does it | In Sparrow |
|---|---|---|
| **Chip** | Five sensors that are measured all the time: (650 − raw value) / 3.376 °C, averaged | **Works**, tried on real goggles with S14 |
| **Amplifiers** | Two resistors that fall with the temperature, on 2 of 12 inputs that measure only when asked | **Works**: inputs 5 and 4, eight readings to one measurement, about six measurements a second |

The amplifiers in °C, just after the normal software stopped measuring:

| Run | Normal software | Ours |
|---|---|---|
| S16, 1 | 46 and 45 | 45.5 and 45.0 |
| S16, 2 | 47 and 46 | 47.0 and 46.5 |
| S17, 1 | 48 and 48 | 48.3 and 47.8 |
| S17, 2 | 49 and 48 | 48.4 and 47.9 |
| S17, 3 | 49 and 48 | 48.6 and 47.9 |
| S18, 1 | 43 and 43 | 43 and 43 |
| S18, 2 | 49 and 49 | 49 and 48 |
| S18, 3 | 50 and 50 | 50 and 49 |

That is between 43 and 50 °C. Above that it rests on the sensor's formula, which is why the limit is well below the original one.

The cut-off, tried with the amplifiers off (S18, three runs, and S19, one):

| | S18, 1 | S18, 2 | S18, 3 | S19 |
|---|---|---|---|---|
| Limit put below the temperature: calls ended after | 8 ms | 13 ms | 35 ms | 15 ms |
| Usual limit again: calls went on after | 8 ms | 8 ms | 9 ms | 7 ms |
| No more readings: ended for good after | 0.90 s | 0.89 s | 0.99 s | 0.99 s |

It has not had to act on real goggles while transmitting. In the simulator it was tried that way too: too hot, a dead, frozen or missing sensor, and no measuring at all.

## What limits the transmitter

In the radio core, not to be changed from outside:

- 4 dBm at most, worked out from the goggles' own calibration tables
- one call of 1.14 ms at most, and 17 % of the time at most
- silence 0.1 s after the goggles' program last said something
- the amplifier is checked after every call
- **no calls at 70 °C at an amplifier or 85 °C in the chip** (the original: 85 and 95), and less power from 65 and 80 °C
- **no calls without readings**: they end for good a second after the last one, or when one of the sensors gives the very same value for a minute
- 30 minutes of calls at most for each start of the radio

The USB side measures every call and refuses one that is too strong. The goggles' side also ends the calls when the goggles' own processor reaches 80 °C; the test app also ends them when it gets 15 °C warmer. Before each start our readings have to agree with those that the normal software left behind. Another build of the radio core (`l1c-rx.bin`) has no way to transmit; it is the one for listening.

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
| | **S15**: asks the amplifier inputs for a reading, as the goggles' boot loader does |
| 30 Dec | **S16, S17**: both amplifier sensors are found |
| | **S18**: the radio measures all the time, and ends the calls when it is too hot or nobody measures. Two more gaps are closed that a helping developer pointed out: each sensor is watched by itself, and no radio program from outside can switch an amplifier on |
| | **S19**: transmitting again, with a good picture |
| | **S20, S21**: longer runs. The programs go into Kookaburra's menu entry, pair VTXs themselves and look for several of them |
| Next | See the [main README](../README.md#timeline) |

## Every test on real goggles

One pair of goggles, one VTX, on the bench, 29 and 30 December 2026. In the runs with "Wi-Fi calls" the main radio only received.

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
| S16, two runs; S17, three | The same, all inputs asked | **Both amplifier sensors found**, within about 1 °C of the normal software |
| S18, three runs | The cut-off, amplifiers off | Worked each time |
| S19 | Wi-Fi calls | 97 % of the video |
| S19 | **Main radio**, 40 s | 97.1 %, amplifiers up to 49 °C. One freeze of 0.15 s by itself; the picture came back |
| S19 | **Main radio**, 45 s, two freezes on purpose | 97.6 %, amplifiers up to 50 °C |
| Kookaburra 40 | **Main radio** from the goggles' menu, no PC | 20 s of picture, full screen, with the OSD |
| Kookaburra 42 | **Main radio** from the goggles' menu | **About 100 s, 99–100 % nearly all the time**, armed several times, recording. Amplifiers up to 53 °C. It ended when the VTX was at 90 °C |

After the runs of 29 December with the main radio, the normal software read 49 to 53 °C at the amplifiers. During those runs nobody was measuring.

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
