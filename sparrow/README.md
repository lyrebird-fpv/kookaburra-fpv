# Kookaburra, Sparrow test

A test version beside [Kookaburra](https://github.com/lyrebird-fpv/kookaburra-fpv): the G3's main radio (Sparrow2) sends the calls to the WS VTX instead of the Wi-Fi chip, at 4 dBm at most. Independent and unofficial.

> [!CAUTION]
> **Do not run steps 3 and 4 of S11 for now, nor the transmitting steps of any earlier version.**
> The protection against an overheating radio amplifier **does not work in them**. The radio's temperature sensors are read by the normal radio software, which Sparrow replaces, and nothing reads them in its place. The temperatures that Sparrow showed were left over from the normal software and never changed during a run.
> This was found on 29 December 2026 with a test that clears the old values first. Earlier versions of this page said that the temperature limits work. That was wrong.
> Steps 1 and 2 do not transmit with the main radio and are not affected.

> [!WARNING]
> **For the bench only. Do not fly with this.**
> - It has run on **one** pair of goggles with **one** VTX, for a little over three minutes of transmitting in all.
> - 4 dBm is worked out from the goggles' own calibration tables, not measured.
> - A radio amplifier can be damaged by sending wrongly. The limits below make that less likely, they cannot rule it out. Do not raise them.

## Where it stands

Since 29 December 2026 the G3 receives live video from a WS VTX **with nothing but its main radio**: that radio receives the picture and makes the calls, and the Wi-Fi chip is not involved. The best run so far, with version S11, lasted the whole 55 seconds and got over two freezes.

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

`Kookaburra-Sparrow-Test.exe` (Windows, version S11) goes through four steps, and each opens only after the one before has passed:

1. Finds your VTX, or pairs it when you press its bind button once, and shows the picture through a radio program that cannot transmit. The Wi-Fi chip calls the VTX as Kookaburra always does. A newly paired VTX then belongs to the G3 and has to be paired again to use it with other goggles.
2. The protections and a practice run, amplifier off.
3. 40 seconds of calls through the main radio.
4. 55 seconds of the same, with two short freezes on purpose.

It needs a G3 on firmware 01.00.1600 with tinkerglass and its PC Display. There is no VTX ID to type in. Props off, a fan on the VTX, 1 to 2 m apart. *Stop and remove from the goggles* takes everything off again. The Kookaburra Helper is separate and is not touched. Everything is in the radio's memory only and gone with a restart.

## What limits the transmitter

In the radio core, not to be changed from outside:

- 4 dBm at most, worked out from the goggles' own calibration tables
- one call of 1.14 ms at most, and 17 % of the time at most
- silence 0.1 s after the goggles' program last said something
- the amplifier is checked after every call
- **one minute of calls at most without a new temperature reading**. As there never is one, that is one minute for each start of the radio

**Not working:** the temperature limits of the original (less power from 80 °C, none from 85 °C) are in the program, but there is no live temperature for them to act on. See the top of this page.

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
| | **S12, S13** (tests only, not published): show that the temperatures are left over from the normal software |
| Next | **S14**: read the temperatures of the goggles' radio ourselves, with the amplifier off, and compare them with the normal software's. No transmitting until that works |

What has to be tested before anybody flies with it is in the [main README](../README.md#before-flying).

## What is in here

- `radio/dsp`, `radio/include`: the radio's own programs, from [tinkerglass-mod-fpvos](https://github.com/bkleiner/tinkerglass-mod-fpvos) (AGPL-3.0-or-later, parts MIT). `radio/patch.py` holds every change to its files, one by one; `ap_sparrow.c` is new.
- `radio/host`: `sparrow-rx`, the goggles' side of it (AGPL-3.0-or-later), a program of its own.
- `src`, `third_party`, `sparrow.sh`, `app`: Kookaburra's decoder at the radio's own 22.4 MS/s, the script and the Windows app (GPL-2.0-only).
- `radio/test/sim`: the two radio programs in emulated processors against a model of the radio's registers. It works out from the amplifier's own switches when something is on the air.

## Thanks

- To the authors of tinkerglass-mod-fpvos, whose radio programs this is built on.
- To another developer, not named here, who has been helping with code and ideas. The search that needs half the memory began with their code.

## Building

`sh build.sh` needs gcc-arm-none-eabi, the aarch64 cross compilers and Go. The app ends up in `bin/`.

## Licence

`radio/` is AGPL-3.0-or-later, see `radio/LICENSE` and `radio/NOTICE`. The rest is GPL-2.0-only, see `LICENSE`. They are separate programs; the Windows app carries both and copies them to the goggles.
