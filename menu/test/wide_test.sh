#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# Runs wide.so (the ARM64 file itself) under qemu.   BRIDGE: tinkerglass's mods/pcdisplay/bridge
set -e; cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; L=/usr/aarch64-linux-gnu/lib; J=$T/j; mkdir -p $J/lib $J/dev; aarch64-linux-gnu-gcc -w -O1 -rdynamic -I"$BRIDGE" -I"$BRIDGE/gen" -I"$BRIDGE/../../../device/lib/nanopb" -o $J/t wide_test.c "$BRIDGE/dispout.c" -lpthread -ldl
echo 'int nothing_here;' >$T/e.c; aarch64-linux-gnu-gcc -shared -fPIC -Wl,-soname,libduml_hal.so -o $J/lib/libduml_hal.so $T/e.c; cp -L $L/ld-linux-aarch64.so.1 $L/libc.so.6 $L/libdl.so.2 $L/libpthread.so.0 $J/lib/ 2>/dev/null; ln -s libc.so.6 $J/lib/libc.so; ln -s libdl.so.2 $J/lib/libdl.so; cp ../wide.so $J/; cp "$(command -v qemu-aarch64-static)" $J/qemu
for m in 1 e w; do timeout 60 chroot $J /qemu -E LD_PRELOAD=/wide.so -E KOOKA_WIDE_TEST=$m /t ok || true; done
for m in ok slow error late hang; do rm -f $J/dev/kooka-wide.log; timeout 60 chroot $J /qemu -E LD_PRELOAD=/wide.so /t $m | grep -E "RESULT|FAIL"; sed 's/^/     /' $J/dev/kooka-wide.log; done
# The readout: a page as kooka-core makes it, and the picture that went to the panel
cp ../font.bin $J/dev/font.bin; python3 - $J/dev/kooka-osd ${COLOUR:-0} <<'P'
import sys,struct; c=int(sys.argv[2]); cell=[0]*(53*20)
def put(r,x,t):
    for k,v in enumerate(t): cell[r*53+x+k]=v if isinstance(v,int) else ord(v)
put(1,2,[0x01,'9','9']); put(1,44,'ANGL'); put(10,26,[0x72,0x73,0x74]); put(17,2,[0x97,'1','5','.','8',0x06]); put(17,42,[0x9c,'0','3',':','2','5']); put(16,22,'LAND NOW')
L=lambda k,t:struct.pack('<I52s',k,t.encode()); T=[(c,'RSSI -42 dB  SNR 19 dB  LINK 100%'),(0,'VTX 3.48 V  45 C  HEARS 8 dB  12:34'),(2,'LOW SIGNAL' if c else ''),(2,'VTX TOO HOT 91 C' if c else '')]+([(0,'KOOKABURRA'),(1,'VTX POWER  < 200 mW ? >'),(0,'POWER BYPASS  NOT KNOWN'),(0,'GOGGLE POWER  5 LOW'),(0,'SIGNAL READOUT  ON'),(0,'BETAFLIGHT OSD  ON'),(0,'RECORD TO SD CARD  ON'),(0,'KEPT AFTER RESTART  NO'),(0,'SAVED DATA  DELETE ON EXIT'),(0,'CLOSE'),(2,'THE VTX GETS HOTTER. FAN ON? OK AGAIN')] if c else [(0,'')]*11)
d=struct.pack('<III',0x3353564f,2,0)+b''.join(L(*x) for x in T)+struct.pack('<HH',53,20)+struct.pack('<%dH'%len(cell),*cell)
open(sys.argv[1],'wb').write(d.ljust(4096,b'\0'))
P
rm -f $J/dev/kooka-wide.log; timeout 60 chroot $J /qemu -E LD_PRELOAD=/wide.so -E KOOKA_OSD=/dev/kooka-osd -E KOOKA_FONT=/dev/font.bin /t ok | grep -E "RESULT|FAIL"; grep -E "readout|writing" $J/dev/kooka-wide.log; echo "drawn: $(od -An -tu4 -j8 -N4 $J/dev/kooka-osd)"; [ -z "$PICTURE" ] || cp $J/dev/picture "$PICTURE"
