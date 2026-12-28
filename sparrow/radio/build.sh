#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# The radio's three programs: ap.bin (USB side), l1c-rx.bin (its radio core, cannot transmit), l1c-tx.bin (the same, transmits calls at 4 dBm at most).
set -e; cd "$(dirname "$0")"; mkdir -p fw; F="-mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard -O2 -ffreestanding -fno-builtin -nostdlib -nostartfiles -Iinclude -Igen -Idsp/m7/s2 -Wall -Wno-missing-attributes -Wno-unused-function -Wno-unused-variable -Wl,--build-id=none"
one() { arm-none-eabi-gcc $F $4 -T dsp/m7/$2.ld -o fw/$1.elf dsp/m7/$3.c -lgcc; arm-none-eabi-objcopy -O binary fw/$1.elf fw/$1.bin; arm-none-eabi-size fw/$1.elf | tail -n 1; }
one ap ap_fpvos ap_sparrow; one l1c-rx l1c_fpvos l1c_fpvos -DSPARROW_TX=0; one l1c-tx l1c_fpvos l1c_fpvos -DSPARROW_TX=1; rm -f fw/*.elf.map
