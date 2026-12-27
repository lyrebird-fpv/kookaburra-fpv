# SPDX-License-Identifier: GPL-2.0-only
import struct,sys,re,os
from capstone import *
d=open(os.environ['KOOKA_CHIP']+'/wcnmodem.bin','rb').read(); B=0x100000
md=Cs(CS_ARCH_ARM,CS_MODE_THUMB|CS_MODE_MCLASS); md.detail=False
def u32(o): return struct.unpack_from('<I',d,o)[0]
def s(a):
    o=a-B
    if 0<=o<len(d):
        e=d.find(b'\0',o,o+120)
        if e>o+3 and all(32<=c<127 or c in(9,10,13) for c in d[o:e]): return d[o:e].decode()
def dis(a,n=200,stop=True):
    o=(a&~1)-B; c=0
    for i in md.disasm(d[o:o+n*4],a&~1):
        t=''
        m=re.search(r'\[pc, #(0x[0-9a-f]+|\d+)\]',i.op_str)
        if m and i.mnemonic.startswith('ldr'):
            p=((i.address+4)&~3)+int(m.group(1),0)
            if p-B+4<=len(d):
                v=u32(p-B); t='; =0x%x %s'%(v,repr(s(v)) if s(v) else '')
        m=re.match(r'(r\w+|ip|lr), #(0x[0-9a-f]+)',i.op_str)
        if i.mnemonic=='adr' or i.mnemonic.startswith('adr'):
            m=re.search(r'#(0x[0-9a-f]+|\d+)',i.op_str); p=((i.address+4)&~3)+int(m.group(1),0); t='; '+hex(p)+' '+repr(s(p))
        print('%x: %-8s %s %s'%(i.address,i.mnemonic,i.op_str,t)); c+=1
        if c>=n: break
def bls():
    r={}
    for o in range(0,len(d)-4,2):
        h1,h2=struct.unpack_from('<HH',d,o)
        if h1&0xf800==0xf000 and h2&0xd000 in(0xd000,0x9000):
            S=h1>>10&1;j1=h2>>13&1;j2=h2>>11&1
            imm=(S<<24)|((1^j1^S)<<23)|((1^j2^S)<<22)|((h1&0x3ff)<<12)|((h2&0x7ff)<<1)
            if S: imm-=1<<25
            r.setdefault(B+o+4+imm,[]).append(B+o)
    return r
def refs(v):
    b=struct.pack('<I',v);return [B+m.start() for m in re.finditer(re.escape(b),d)]
