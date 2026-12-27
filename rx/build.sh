#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# kooka-rx for the goggles: static, ARM64. OpenOFDM's files are compiled as they are.
set -e; cd "$(dirname "$0")"; F="-std=gnu11 -O2 -mcpu=cortex-a55 -Ishim -Iopen_ofdm/view -Iopen_ofdm/gen"
aarch64-linux-gnu-gcc $F -Wall -static -s -o "${1:-kooka-rx}" rx.c open_ofdm/view/load.c open_ofdm/view/radio.c -lpthread -lm
