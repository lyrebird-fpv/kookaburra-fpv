#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Builds the programs for the Wi-Fi chip into src/beat.h and src/caller.h. Only needed after a change to beat.c or caller.c.  WCN: the goggles' wcnmodem.bin, only to know what is there before.
set -e; cd "$(dirname "$0")"; T=$(mktemp -d)
for N in beat caller; do O=-Os; [ $N = beat ] || O="${OPT:--Os}"
python3 -m ziglang cc -target thumb-freestanding-eabi -mcpu=cortex_m3 -g $O -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fno-unwind-tables -Wall -Wl,-T,link.ld -Wl,--build-id=none -Wl,-e,begin -o "$T/p.elf" $N.c
python3 - "$T/p.elf" "${WCN:?the path of wcnmodem.bin}" "$N" > ../src/$N.h <<'P'
import sys,struct
e=open(sys.argv[1],'rb').read(); sh=struct.unpack_from('<I',e,32)[0]; n,sx=struct.unpack_from('<HH',e,48); S=[struct.unpack_from('<10I',e,sh+40*i) for i in range(n)]; st=e[S[sx][4]:][:S[sx][5]]; name=lambda t,o:t[o:t.index(b'\0',o)].decode()
sec={name(st,s[0]):s for s in S}; t=sec['.text']; assert t[3]==0x176984 and not sec.get('.data',[0]*10)[5]; sy=sec['.symtab']; ss=e[S[sy[6]][4]:]; f={}
for o in range(sy[4],sy[4]+sy[5],16):
    q,v,z,i,_,_=struct.unpack_from('<IIIBBH',e,o)
    if i&15==2: f[name(ss,q)]=v
c=e[t[4]:t[4]+t[5]]; c+=b'\0'*(-len(c)%4); w=struct.unpack('<%dI'%(len(c)//4),c); assert f['begin']&1 and f['sent']&1; assert len(c)<=0x52c, len(c)
raw=open(sys.argv[2],'rb').read()
def look(at,w):
    su=0
    for q in struct.unpack_from('<%dI'%len(w),raw,at-0x100000): su=((su<<5|su>>27)&0xffffffff)^q
    return su
def arr(w): return ', '.join('0x%08x'%x for x in w)
two=''
if sec.get('.two',[0]*10)[5]:
    fm=look(0x1e0460,[0]*((0x1e5190-0x1e0460)//4))
    u=sec['.two']; c=e[u[4]:u[4]+u[5]]; c+=b'\0'*(-len(c)%4); v=struct.unpack('<%dI'%(len(c)//4),c); assert u[3]==0x1e0790 and len(c)<=0x330, len(c); two=' constexpr uint32_t AT2 = 0x1e0790, BEFORE_FM = 0x%08x, COOK = 0x%x; constexpr uint32_t CODE2[] = {%s};'%(fm,f['cook'],arr(v))
print('// SPDX-License-Identifier: GPL-2.0-only\n// Made by chip/build.sh from chip/%s.c.\n#pragma once\n#include <cstdint>\nnamespace %s { constexpr uint32_t AT = 0x176984, BEGIN = 0x%x, SENT = 0x%x, BEFORE = 0x%08x; constexpr uint32_t CODE[] = {%s};%s }'%(sys.argv[3],sys.argv[3],f['begin'],f['sent'],look(0x176984,w),arr(w),two))
P
wc -c ../src/$N.h; done
