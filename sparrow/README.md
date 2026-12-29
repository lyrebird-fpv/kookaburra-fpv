# Kookaburra, Sparrow test

A test version beside [Kookaburra](https://github.com/lyrebird-fpv/kookaburra-fpv): the G3's main radio (Sparrow2) sends the calls to the WS VTX instead of the Wi-Fi chip, at 4 dBm at most. Independent and unofficial. For the bench only, not for flying.

> **Not tried on real goggles yet.** So far it has only run on a PC, with the radio's real programs in a simulated chip. 4 dBm is worked out from the goggles' own calibration tables, not measured. A radio amplifier can be damaged by sending wrongly: the limits below make that less likely, they cannot rule it out. Do not raise them.

## Trying it
`Kookaburra-Sparrow-Test.exe` (Windows) goes through four steps, and each opens only after the one before has passed:

1. Finds your VTX, or pairs it when you press its bind button once, and shows the picture through the new radio program, which cannot transmit. The Wi-Fi chip calls the VTX as Kookaburra always does. A newly paired VTX then belongs to the G3 and has to be paired again to use it with other goggles.
2. The protections and a practice run, amplifier off.
3. 40 seconds of calls through the main radio.
4. Five minutes of the same.

It needs a G3 on firmware 01.00.1600 with tinkerglass and its PC Display. There is no VTX ID to type in. Props off, a fan on the VTX, 1 to 2 m apart. *Stop and remove from the goggles* takes everything off again. The Kookaburra Helper is separate and is not touched.

## What is in here

- `radio/dsp`, `radio/include`: the radio's own programs, from [tinkerglass-mod-fpvos](https://github.com/bkleiner/tinkerglass-mod-fpvos) (AGPL-3.0-or-later, parts MIT). `radio/patch.py` holds every change to its files, one by one; `ap_sparrow.c` is new.
- `radio/host`: `sparrow-rx`, the goggles' side of it (AGPL-3.0-or-later), a program of its own.
- `src`, `third_party`, `sparrow.sh`, `app`: Kookaburra's decoder at the radio's own 22.4 MS/s, the script and the Windows app (GPL-2.0-only).
- `radio/test/sim`: the two radio programs in emulated processors against a model of the radio's registers. It works out from the amplifier's own switches when something is on the air.

## Versions

- **S3**: step 1 finds or pairs the VTX by itself.
- **S2**: the search for the signal uses 1.67 MB less memory, from a patch shared by another developer. The log says whether a call was missed when the calls change from searching to connected.
- **S1**: the first one.

## What limits the transmitter
In the radio core, not to be changed from outside: 4 dBm at most, worked out from the goggles' own calibration tables; one call of 1.14 ms at most; 17 % of the time at most; silence 0.1 s after the goggles' program last said something; the amplifier checked after every call; the temperature limits of the original (less power from 80 °C, none from 85 °C); half an hour at most. The USB side measures every call and refuses one that is too strong. Another build of the radio core (`l1c-rx.bin`) has no way to transmit; it is the one for listening.

Everything is in the radio's memory only and gone with a restart.

## Building
`sh build.sh` needs gcc-arm-none-eabi, the aarch64 cross compilers and Go. The app ends up in `bin/`.

## Licence
`radio/` is AGPL-3.0-or-later, see `radio/LICENSE` and `radio/NOTICE`. The rest is GPL-2.0-only, see `LICENSE`. They are separate programs; the Windows app carries both and copies them to the goggles.
