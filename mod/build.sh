#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Makes out/programs.kpk, the generated asset of the tinkerglass mod (mod.json): the programs for the goggles, packed. The rest of the mod is built by tinkerglass itself, see mod/README.md.
# Needs g++-aarch64-linux-gnu, gcc-aarch64-linux-gnu, python3 and curl.
set -e; cd "$(dirname "$0")/.."; O=$PWD/out/pack; rm -rf "$O"; mkdir -p "$O" out/assets
aarch64-linux-gnu-g++ -std=c++20 -O3 -ffast-math -w -mcpu=cortex-a55 -static -s -o "$O/kooka-core" src/main.cpp -lpthread
sh rx/build.sh "$O/kooka-rx"; sh menu/build.sh
# The two programs for the goggles' radio, as OpenOFDM 0.2.3 has published them (their source is in rx/open_ofdm/hook). kooka-rx belongs to exactly this version.
Z=out/openofdm-0.2.3.zip; SUM=a3c410d381e667e2e107d8c8e238a6dd7dbec39ae6890d2a3e7ec8f75bcbb163
echo "$SUM  $Z" | sha256sum -c - >/dev/null 2>&1 || curl -fsSL -o "$Z" https://github.com/OpenOFDM/openofdm/releases/download/v0.2.3/tinkerglass-mod.zip
echo "$SUM  $Z" | sha256sum -c - >/dev/null
python3 -I -c "
import sys,zipfile
z=zipfile.ZipFile(sys.argv[1])
for n in ('radio_hook.bin','cp_hook.bin'): open(sys.argv[2]+'/'+n,'wb').write(z.read('files/mods/open_ofdm/assets/'+n))" "$Z" "$O"
python3 mod/pack.py out/assets/programs.kpk mod.sh=mod/mod.sh kookaburra=menu/start.sh:x kooka-wifi.sh=wifi.sh kooka-core="$O/kooka-core":x kooka-rx="$O/kooka-rx":x wide.so=menu/wide.so font.bin=menu/font.bin notes.bin=menu/notes.bin radio_hook.bin="$O/radio_hook.bin" cp_hook.bin="$O/cp_hook.bin"
