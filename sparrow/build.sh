#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Builds everything: the radio's programs (needs gcc-arm-none-eabi), the goggles' programs (aarch64) and the app (Go).
set -e; cd "$(dirname "$0")"; mkdir -p bin app/files; sh radio/build.sh; sh radio/host/build.sh "$PWD/bin/sparrow-rx" /tmp/sparrow-rx-linux
F="-std=c++20 -O3 -ffast-math -w -Wno-psabi"; aarch64-linux-gnu-g++ $F -mcpu=cortex-a55 -static -s -o bin/sparrow-core src/main.cpp -lpthread; g++ $F -msse4.1 -o /tmp/skore src/main.cpp -lpthread
cp bin/sparrow-core bin/sparrow-rx radio/fw/ap.bin radio/fw/l1c-rx.bin radio/fw/l1c-tx.bin sparrow.sh menu/notes.bin app/files/
cd app; go vet .; GOOS=windows GOARCH=amd64 CGO_ENABLED=0 go build -buildvcs=false -trimpath -ldflags "-s -w -H windowsgui" -o ../bin/Kookaburra-Sparrow-Test.exe .; CGO_ENABLED=0 go build -trimpath -o ../bin/sparrow-test-linux .
