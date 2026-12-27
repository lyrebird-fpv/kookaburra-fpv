# Tests against an emulated Wi-Fi chip

`chip_live.py` runs the Wi-Fi chip's own software in the [Unicorn](https://www.unicorn-engine.org) emulator and checks every call that `chip/caller.c` would send. `test/live/menu.sh` runs the whole menu program against it, with a stand-in VTX (`test/live/vtx.py`) that answers only when it is called correctly.

These need files that are not in this repository, because they come from the goggles:

| Where | What |
|---|---|
| `$KOOKA_CHIP/wcnmodem.bin` | the chip's software, from `/vendor/firmware` on your own goggles |
| `$KOOKA_CHIP/wifi-chip.bin` | a copy of the chip's memory in test mode: `kooka-core wifi-read FILE` on the goggles |
| `$KOOKA_WORK/n.iqp` | a recording without a VTX |
| `$KOOKA_WORK/v.iqp` | a recording of a VTX that is searching |
| `$KOOKA_WORK/b.iqp` | a recording of a VTX that sends video |

`kooka-core make` writes simulated recordings that will do for the last three.

```sh
pip install unicorn capstone
export KOOKA_CHIP=~/chip KOOKA_WORK=/tmp/kooka-work
test/emulator/setup.sh path/to/pcdisplay_bridge
bin/kooka-core-linux wifi-watch $KOOKA_WORK/calls.bin 1234abcd -n 42
KOOKA_LIVE=60 VTX=bind PRESS=16 bash test/live/menu.sh "bind button after 16 s"
```
