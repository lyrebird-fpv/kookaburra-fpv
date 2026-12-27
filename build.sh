#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Builds kooka-core and the helper app for this PC, for the goggles (static ARM64) and for Windows (needs: pip install ziglang).
set -e; cd "$(dirname "$0")"; mkdir -p bin app/files; F="-std=c++20 -O3 -ffast-math -w"
# The decoder's tables, from AVATAR-OPENRF at the commit that the decoder is from.
SUM=447346d507c11c3050c734df9758e42ab03ddc222b67cb89ad0899ee0342ccf4; [ -f third_party/tables.bin ] || curl -fsSL -o third_party/tables.bin "https://raw.githubusercontent.com/Fire18Parrot/AVATAR-OPENRF/$(cat third_party/AVATAR-OPENRX-COMMIT)/app/src/main/assets/tables.bin"
echo "$SUM  third_party/tables.bin" | sha256sum -c - >/dev/null
g++ $F -msse4.1 -o bin/kooka-core-linux src/main.cpp -lpthread
if command -v aarch64-linux-gnu-g++ >/dev/null; then aarch64-linux-gnu-g++ $F -mcpu=cortex-a55 -static -s -o bin/kooka-core-goggles src/main.cpp -lpthread; fi
if python3 -m ziglang version >/dev/null 2>&1; then python3 -m ziglang c++ -D_USE_MATH_DEFINES -target x86_64-windows-gnu -mcpu=x86_64_v2 $F -s -o bin/kooka-core.exe src/main.cpp; rm -f bin/*.pdb; fi
cp third_party/tables.bin bin/
# The helper app: one Windows program with everything inside (needs Go), and the same for Linux to test it.
sh rx/build.sh ../bin/kooka-rx 2>/dev/null
cp bin/kooka-core.exe bin/kooka-core-linux bin/kooka-core-goggles bin/tables.bin bin/kooka-rx capture.sh remove.sh show.sh usb.sh wifi.sh app/files/
sh menu/build.sh; [ -f menu/font.bin ] || python3 menu/osd/font.py menu/font.bin; for f in add.sh start.sh launch.sh mod.json notes.bin tile.rgba font.bin; do cp menu/$f app/files/menu-$f; done; cp menu/kookaburra.so app/files/menu-row.so; cp menu/wide.so app/files/menu-wide.so
cd app; GOOS=windows GOARCH=amd64 CGO_ENABLED=0 go build -trimpath -ldflags "-s -w -H windowsgui" -o ../bin/Kookaburra-Helper.exe .
CGO_ENABLED=0 go build -trimpath -o ../bin/helper-linux .
