# SPDX-License-Identifier: GPL-2.0-only
# The stand-in driver for the call test (30 s, 32 different signals): the goggles' own chip software plus the timing program, on a clock of its own. Works out what would be on the air.
import sys,os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from emu import *
import socket,time,threading,random
S=os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/npi.sock'; LOG=open(os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/chip.log','w'); R=threading.RLock(); NOW=open(os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/now','w'); OFF=int(os.environ.get('OFF','0')); TICK=int(os.environ.get('TICK','1000')); SAE=os.environ.get('SPOIL'); ISR=os.environ.get('ISR'); LOSE=int(os.environ.get('LOSE','0'))
def log(x): LOG.write(x+'\n'); LOG.flush()
try: os.unlink(S)
except FileNotFoundError: pass
CALLS=open(os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/calls.bin','rb').read(); CALLS=[CALLS[i*17816:(i+1)*17816] for i in range(len(CALLS)//17816)]; COST=int(os.environ.get('COST','2500')); PC=int(os.environ['COOK'],16)
def prbs(s,n):
    o=bytearray(n)
    for i in range(n): k=(s>>6^s>>3)&1; o[i]=k; s=(s<<1|k)&127
    return o
def pack(b): return int(''.join(map(str,reversed(b))),2)
NB=8*(17813-24); SC={}
def scr(s):
    if s not in SC: SC[s]=pack(prbs(s,16+17813*8)[16+24*8:])
    return SC[s]
def adv(s,k):
    for _ in range(k%127): s=(s<<1|((s>>6^s>>3)&1))&127
    return s
WANT=[int.from_bytes(x[24:17813],'little') for x in CALLS]
class G(Chip):
    alive=True; st=dict(rate=0,len=0,count=0); vt=5e6; seed=62; air=None; hist=[]
c=G(); c.mu.mem_map(0x1a0000,0x60000); c.mu.mem_write(0x1a0000,open(os.environ['KOOKA_CHIP']+'/wcnmodem.bin','rb').read()[0xa0000:]); ram=bytes((i*7+3)&255 for i in range(0x50000)); c.mu.mem_write(0x40300000,ram)
CL=0x40080200
def tick(mu,t,a,n,v,_): c.vt+=3; mu.mem_write(CL,struct.pack('<I',int(c.vt)&0xffffffff))
c.mu.hook_add(UC_HOOK_MEM_READ,tick,begin=CL,end=CL+3)
def nap(mu,a,n,_): t=mu.reg_read(UC_ARM_REG_R0); c.vt=(c.vt//TICK+t)*TICK+4; c.naps=getattr(c,'naps',0)+1; mu.reg_write(UC_ARM_REG_PC,mu.reg_read(UC_ARM_REG_LR))
N=c.u(0x11fc90+0x204)&~1; c.mu.hook_add(UC_HOOK_CODE,nap,begin=N,end=N)
def fire(mu,a,n,_): c.fired=(int(c.vt),mu.reg_read(UC_ARM_REG_R0)); c.starts=getattr(c,'starts',0)+1; mu.reg_write(UC_ARM_REG_PC,mu.reg_read(UC_ARM_REG_LR))
c.mu.hook_add(UC_HOOK_CODE,fire,begin=0x203ee8,end=0x203ee8)
def cook(mu,a,n,_): c.vt+=COST; c.cooks=getattr(c,'cooks',0)+1
c.mu.hook_add(UC_HOOK_CODE,cook,begin=PC,end=PC)
def one(mu,a,n,_): mu.reg_write(UC_ARM_REG_R0,1); mu.reg_write(UC_ARM_REG_PC,mu.reg_read(UC_ARM_REG_LR))
for a in (0x2353b4,0x235384): c.mu.hook_add(UC_HOOK_CODE,one,begin=a,end=a)      # the radio is free
c.mu.hook_add(UC_HOOK_CODE,lambda mu,a,n,_: mu.reg_write(UC_ARM_REG_PC,mu.reg_read(UC_ARM_REG_LR)),begin=0x23540c,end=0x23540c)
def call(f,*r):                      # as Chip.call, with room for the longer loops
    mu=c.mu
    for i,v in enumerate(r): mu.reg_write([UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3][i],v)
    mu.reg_write(UC_ARM_REG_SP,0x7000ff00); mu.reg_write(UC_ARM_REG_LR,0x7000f001); c.dead=False; c.fired=None; mu.emu_start(f|1,0x7000f000,count=3000000)
    if c.dead: raise Dead(c.log[-1])
    if mu.reg_read(UC_ARM_REG_PC)&~1!=0x7000f000: raise Dead('did not return, pc=%x'%mu.reg_read(UC_ARM_REG_PC))
    if c.fired: send(*c.fired)
    v=mu.reg_read(UC_ARM_REG_R0); return v-(1<<32) if v>>31 else v
def send(t,d):
    b=c.u(d+0x28); L=struct.unpack('<H',c.mu.mem_read(d+0x12,2))[0]; body=int.from_bytes(c.mu.mem_read(b+24,17813-24),'little'); slot=c.u(0x403147d8+28); on=body^scr(c.seed); hit=next((q+1 for q in range(len(WANT)//32) if on==WANT[32*q+slot%32]),0)
    NOW.seek(0); NOW.write('%d %.3f\n'%(hit,time.time())); NOW.flush()
    c.hist.append((t,b,L,hit,bytes(c.mu.mem_read(b,24)),slot)); c.seed=adv(c.seed,142560+(OFF if len(c.hist)==5 else 0)); c.vt=t; c.air=(t+1040,d)
def start():
    P0=c.u(0x120208)
    for pool,b,cls,size in ((P0+4,OLD,3,0x900),(P0+0x84,DESC,0,0x40)):
        c.w(b-8,0); c.mu.mem_write(b-4,bytes([cls,0x55,0,0])); a=c.call(0x13ce4c,pool,size); assert a==b,(hex(a),hex(b),c.log)
    c.mu.mem_write(DESC,b'\0'*0x40); c.w(DESC+0x28,OLD); c.mu.mem_write(DESC+0x11,b'\x08'); c.mu.mem_write(DESC+0x0e,b'\x01'); L=c.st['len']; c.w(DESC+0x10,(L+4)<<16|0x800); c.w(DESC+0x2c,(L-26)<<16)
    c.mu.mem_write(DESC+3,b'\x20'); c.w(0x182d3c,DESC); c.mu.mem_write(0x1832c4,b'\0\0\1\0'); c.seed=62; call(0x167186,DESC)
real0=time.time()
def air():
    while True:
        time.sleep(.0005)
        with R:
            t1=time.time()
            while c.alive and c.air and time.time()-t1<.01:
                t,d=c.air; c.air=None; c.vt=max(c.vt,t)+7; b3=c.mu.mem_read(d+3,1)[0]; c.mu.mem_write(d+3,bytes([b3&~0x60|0x40]))
                if LOSE and len(c.hist)==LOSE: log('the packet never came back'); continue
                ev=0x7000e000; c.w(ev+8,d)
                try: call(c.u(0x18ffa8)&~1,0,0,ev)
                except Dead as e: c.alive=False; log('CHIP STOPPED: %s after %d packets'%(e,len(c.hist)))
threading.Thread(target=air,daemon=True).start()
def nla(t,b): return struct.pack('<HH',4+len(b),t)+b+b'\0'*(-len(b)%4)
if SAE: c.w(0x176a00,1)
# The two caches: what was written to a program's place must be pushed out of the data cache and forgotten by the instruction cache before it is run.
reg={0x401e0040:2,0x401c0040:0}; stale={}; OURS=((0x176984,0x176eb0),(0x1e0790,0x1e0ac0))
def poke(a,v):
    if 0x401c0000<=a<0x401f0000:
        b,o=a&0xffff0000,a&0xffff; reg[a]=v
        if o==0x54 and os.environ.pop('INTRUDE',None): reg[b+0x50]=0x100000; reg[b+0x54]=0x100020
        if o==0x6c and v&1: reg[b+0x64]=0
        if o==0x58:
            st,e=reg[b+0x50],reg[b+0x54]; reg[b+0x64]=0 if os.environ.get('QUIET') else 1
            for x in list(stale):
                if st<=x<e:
                    if b==0x401e0000 and v==0x80000009: stale[x]=1
                    elif b==0x401c0000 and v==0x80000005 and stale[x]==1: del stale[x]
    else:
        if 0x100000<=a<0x200000 and not (0x18f000<=a<0x191000): stale[a&~31]=0
        c.w(a,v)
def peek(a,n):
    if 0x401c0000<=a<0x401f0000: return b''.join(struct.pack('<I',reg.get(x,0)) for x in range(a,a+4*n,4))
    return bytes(c.mu.mem_read(a,4*n))
def fresh():
    x=[hex(a) for a in stale if any(lo<=a+31 and a<hi for lo,hi in OURS)]
    if x: raise Dead('ran old code, %d lines, %s'%(len(x),x[0]))
def handle(sub,p):
    v=struct.unpack('<I',p[:4])[0] if len(p)>=4 else 0
    if sub==0x0b: c.st['rate']=v
    elif sub==0x11: c.st['len']=v; c.w(0x18fa28,v)
    elif sub==0x1c: c.st['count']=v; c.w(0x18fa24,v)
    elif sub==0x1e: start(); R.release(); time.sleep(.148); R.acquire()
    elif sub==0x1f: c.mu.mem_write(0x1832c6,b'\0')
    elif sub==0x13:
        k=int(os.environ.get('SHORT','9999')); p=p if len(p)<=k else p[:k]+b'\x5a'*(len(p)-k)
        a,o,l=0x7000d000,0x7000d800,0x7000dc00; c.mu.mem_write(a,struct.pack('<BBH',1,sub,len(p))+p)
        try:
            if c.u(0x18fab0)!=0x1480af: fresh()
            c.vt+=int(os.environ.get('PAUSE','0')) if p[0]==4 else 0; c.ops=getattr(c,'ops',0)+1; v=call(c.u(0x18fab0)&~1,a,o,l)
            if p[0]!=3 or v: log('program, order %d: %d'%(p[0],v))
            return v
        except Dead as e: c.alive=False; log('CHIP STOPPED in the program: %s, log %s'%(e,c.log[-3:])); return None
    elif sub==0x22:
        t,a,n=struct.unpack('<BII',p)
        if a==CL: return struct.pack('<I',int((time.time()-real0)*1e6))
        return peek(a,n)
    elif sub==0x23: t,a,v=struct.unpack('<BII',p); poke(a,v)
    else: raise SystemExit('forbidden')
    return b''
def serve(k):
    while True:
        m=k.recv(65536)
        if not m: return
        l,t,fl,seq,pid=struct.unpack_from('<IHHII',m); at={}; o=20
        while o<l: n,q=struct.unpack_from('<HH',m,o); at[q]=m[o+4:o+n]; o+=(n+3)&~3
        if t==16: r=nla(1,struct.pack('<H',29))
        else:
            h=at[2]; ty,sub,ln=struct.unpack_from('<BBH',h)
            with R: d=handle(sub,h[4:]) if c.alive else None
            if d is None: time.sleep(8); return
            s=0
            if isinstance(d,int): s,d=d,b''
            r=nla(3,struct.pack('<BBHi',2,sub,4+len(d),s)+d)
        k.send(struct.pack('<IHHII',20+len(r),t,0,seq,0)+bytes([1,1,0,0])+r)
CODE0=bytes(c.mu.mem_read(0x100000,0x80000)); FM0=bytes(c.mu.mem_read(0x1a0000,0x46000)); 
s=socket.socket(socket.AF_UNIX,socket.SOCK_SEQPACKET); s.bind(S); s.listen(4); log('ready')
import signal
def bye(*a):
    with R:
        h=c.hist[1:]; log('packets %d; stock first %s'%(len(c.hist),c.hist[:1] and (hex(c.hist[0][1]),c.hist[0][2])))
        hits=[i for i,x in enumerate(h) if x[3]]; log('carrying the signal: %d, first ones %s; buffers %s, lengths %s, starts %s'%(len(hits),hits[:4],{hex(x[1]) for x in h},{x[2] for x in h},{x[4].hex() for x in h}))
        g=[b[0]-a[0] for a,b in zip(h,h[1:])]; q=h[4:]; sl=[(b[5]-a[5],b[0]-a[0]) for a,b in zip(q,q[1:])]
        if sl: log('numbers: first %d last %d; steps %s; time per step %.3f..%.3f; whole %.3f us a period; naps %d'%(q[0][5],q[-1][5],sorted({x for x,_ in sl}),min(t/x for x,t in sl),max(t/x for x,t in sl),(q[-1][0]-q[0][0])/(q[-1][5]-q[0][5]),getattr(c,'naps',0)))
        if len(WANT)>32:
            import itertools; log('steps on the air: %s'%[(k,len(list(v))) for k,v in itertools.groupby(x[3] for x in h)]); big=[(round((b[0]-a[0])/7163.055,3),b[5]-a[5]) for a,b in zip(q,q[1:]) if b[5]-a[5]>1]; log('pauses (periods, numbers): %s'%big)
        log('bulk and other orders %d, stale lines left %d'%(getattr(c,'ops',0),len(stale)))
        log('marks %d %d, program memory %s %s, packet memory %s, current %x'%(state(c,170),state(c,39),'as before' if bytes(c.mu.mem_read(0x100000,0x80000))==CODE0 else 'CHANGED','as before' if bytes(c.mu.mem_read(0x1a0000,0x46000))==FM0 else 'CHANGED','as before' if bytes(c.mu.mem_read(0x40310000,0x30000))==ram[0x10000:0x40000] else 'CHANGED',c.u(0x182d3c)))
        log('hooks %s'%{hex(c.u(0x18ffa8+44*i)) for i in range(11)}); log('chip log %s'%c.log[-3:])
    os._exit(0)
signal.signal(signal.SIGTERM,bye)
while True: k,_=s.accept(); threading.Thread(target=serve,args=(k,),daemon=True).start()
