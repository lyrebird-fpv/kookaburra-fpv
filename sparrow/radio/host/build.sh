#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
set -e; cd "$(dirname "$0")"; F="-std=gnu11 -O2 -ffunction-sections -Wl,--gc-sections -I../include -I../gen -I. -Ishim -Wall -Wno-unused-function -Wno-misleading-indentation -Wno-maybe-uninitialized -Wno-unused-result"
aarch64-linux-gnu-gcc $F -mcpu=cortex-a55 -static -s -o "${1:-sparrow-rx}" sparrow_rx.c ar8030_tx.c fpvos_tx_cal.c -lpthread -lm
gcc $F -g -DSPARROW_TESTS -o "${2:-/tmp/sparrow-rx-linux}" sparrow_rx.c ar8030_tx.c fpvos_tx_cal.c -lpthread -lm
