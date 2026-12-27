# SPDX-License-Identifier: GPL-2.0-only
# The chip's own transmit-repeat code, from the copy of the goggles' memory, run in an emulator.
import sys,os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from unicorn import *; from unicorn.arm_const import *
from mem import m as DUMP
import struct
class Dead(Exception): pass
class Chip:
    def __init__(s):
        s.mu=mu=Uc(UC_ARCH_ARM,UC_MODE_THUMB|UC_MODE_MCLASS); mu.mem_map(0x100000,0xa0000); mu.mem_write(0x100000,DUMP[:0xa0000]); mu.mem_map(0x200000,0x40000); mu.mem_write(0x200000,DUMP[0xa0000:])
        mu.mem_map(0x40300000,0x50000); mu.mem_map(0x400f0000,0x10000); mu.mem_map(0x40080000,0x40000); mu.mem_map(0x70000000,0x10000); mu.mem_map(0xe0000000,0x100000); mu.mem_map(0x20000000,0x10000)
        s.log=[]; s.unmapped=set()
        def miss(mu,t,a,n,v,_): s.unmapped.add(hex(a&~0xfff)); 
        mu.hook_add(UC_HOOK_MEM_UNMAPPED,lambda mu,t,a,n,v,_: (s.unmapped.add(hex(a)),mu.mem_map(a&~0xfff,0x1000) if not 0x237000<=a<0x300000 else None,not 0x237000<=a<0x300000)[2])
        # asserts and prints: the hooks the firmware calls through 0x11fc90+0x24c, 0x109070/0x109046
        A=s.u(0x11fc90+0x24c)&~1
        s.assertfn=A
        def code(mu,a,n,_):
            if a==A: s.log.append('ASSERT line %d'%mu.reg_read(UC_ARM_REG_R2)); s.dead=True; mu.emu_stop()
            elif a in(0x109070,0x109046,0x10379c): s.log.append('log %x r2=%x r3=%x'%(mu.reg_read(UC_ARM_REG_R0),mu.reg_read(UC_ARM_REG_R2),mu.reg_read(UC_ARM_REG_R3))); mu.reg_write(UC_ARM_REG_PC,mu.reg_read(UC_ARM_REG_LR))
        import os
        for a in (0x14b088,0x14b09c)+(() if os.environ.get('QUEUE') else (0x13eee4,)): mu.hook_add(UC_HOOK_CODE,lambda mu,a,n,_: mu.reg_write(UC_ARM_REG_PC,mu.reg_read(UC_ARM_REG_LR)),begin=a,end=a)
        for a in (A,0x109070,0x109046,0x10379c): mu.hook_add(UC_HOOK_CODE,code,begin=a,end=a)
        s.dead=False
    def u(s,a): return struct.unpack('<I',s.mu.mem_read(a,4))[0]
    def w(s,a,v): s.mu.mem_write(a,struct.pack('<I',v&0xffffffff))
    def call(s,f,*r):
        mu=s.mu
        for i,v in enumerate(r): mu.reg_write([UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3][i],v)
        mu.reg_write(UC_ARM_REG_SP,0x7000ff00); mu.reg_write(UC_ARM_REG_LR,0x7000f001-0); s.dead=False
        mu.emu_start(f|1,0x7000f000,count=200000)
        if s.dead: raise Dead(s.log[-1])
        if mu.reg_read(UC_ARM_REG_PC)&~1!=0x7000f000: raise Dead('did not return, pc=%x'%mu.reg_read(UC_ARM_REG_PC))
        return mu.reg_read(UC_ARM_REG_R0)
OLD,NEW,DESC=0x40349ef8,0x40310000,0x403439a0
def state(c,i): return c.u(0x18e080+0x34+8*i)
def boot():
    c=Chip(); assert state(c,170)==10 and state(c,39)==10
    # what tx_start leaves behind: a packet descriptor, queued and counted out
    c.mu.mem_write(DESC,b'\0'*0x40); c.w(DESC+0x28,OLD); c.mu.mem_write(DESC+0x11,b'\x08'); c.mu.mem_write(DESC+0x0e,b'\x01'); c.w(DESC+0x10,17817<<16|0x800|1); c.w(DESC+0x2c,17787<<16)
    c.w(0x182d3c,DESC); c.w(0x18fa24,4500); c.mu.mem_write(0x1832c4,b'\0\0\1\0'); c.call(0x167186,DESC); return c
def done(c):  # the hardware has sent it: the interrupt's message reaches the handler
    ev=0x7000e000; c.w(ev+8,DESC); c.call(0x1671cc,0,0,ev)
if __name__=='__main__':
    c=boot(); print('started; states old/new',state(c,170),state(c,39),'unmapped',c.unmapped)
    for i in range(50): done(c)
    print('50 repeats fine; left',c.u(0x18fa24),'log',c.log[:3])
    print('-- as version 15 did it'); c.w(DESC+0x28,NEW)
    try: 
        for i in range(5): done(c)
        print('no crash?!')
    except Dead as e: print('   repeat',i+1,'->',e, c.log[-3:])
    for order in ('state first',):
        c=boot(); [done(c) for _ in range(3)]
        c.w(0x18e080+0x34+8*39,0); done(c); c.w(DESC+0x28,NEW); [done(c) for _ in range(2000)]; print('-- fixed: 2000 repeats with the signal; states',state(c,170),state(c,39))
        c.w(DESC+0x28,OLD); [done(c) for _ in range(20)]; print('   switched back, 20 repeats; states',state(c,170),state(c,39),'left',c.u(0x18fa24))
        c.w(0x18e080+0x34+8*39,10); c.log.clear()
        try:
            c.w(0x18fa24,1); done(c); print('   finished; packet pointer',hex(c.u(0x182d3c)),'states',state(c,170),state(c,39),'log',c.log)
        except Dead as e: print('   end:',e,c.log[-3:])
