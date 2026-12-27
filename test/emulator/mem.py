# SPDX-License-Identifier: GPL-2.0-only
import struct,sys,os
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from fw import d as F
m=open(os.environ['KOOKA_CHIP']+'/wifi-chip.bin','rb').read()
def rd(a,n):
    if 0x100000<=a<0x1a0000: o=a-0x100000
    elif 0x200000<=a<0x237000: o=0xa0000+a-0x200000
    else: return None
    return m[o:o+n]
u=lambda a:struct.unpack('<I',rd(a,4))[0] if rd(a,4) else None
h=lambda a:struct.unpack('<H',rd(a,2))[0]
