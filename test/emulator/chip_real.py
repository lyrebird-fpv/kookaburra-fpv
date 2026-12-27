# SPDX-License-Identifier: GPL-2.0-only
# The stand-in Wi-Fi driver, with the goggles' own chip software behind it: every repeat of a packet runs the real code.
import sys,os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from emu import *
import socket,time,threading
S=os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/npi.sock'; LOG=open(os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/chip.log','w'); R=threading.RLock(); RACE=os.environ.get('CHIP')
def log(x): LOG.write(x+'\n'); LOG.flush()
try: os.unlink(S)
except FileNotFoundError: pass
class G(Chip):
    alive=True; st=dict(rate=0,len=0,count=0); t=0; seen=[]
c=G(); ram=bytes((i*7+3)&255 for i in range(0x50000)); c.mu.mem_write(0x40300000,ram)
def canary(b): c.mu.mem_write(b-3,b'\xaa'); c.mu.mem_write(b-2,b'\x01')
def start():
    P=c.u(0x120208)
    for pool,b,cls,size in ((P+4,OLD,3,0x900),(P+0x84,DESC,0,0x40)):
        c.w(b-8,0); c.mu.mem_write(b-4,bytes([cls,0x55,0,0])); a=c.call(0x13ce4c,pool,size); assert a==b,(hex(a),hex(b),c.log)
    c.mu.mem_write(DESC,b'\0'*0x40); c.w(DESC+0x28,OLD); c.mu.mem_write(DESC+0x11,b'\x08'); c.mu.mem_write(DESC+0x0e,b'\x01'); L=c.st['len']; c.w(DESC+0x10,(L+4)<<16|0x800); c.w(DESC+0x2c,(L-26)<<16)
    c.w(0x182d3c,DESC); c.w(0x18fa24,c.st['count']); c.mu.mem_write(0x1832c4,b'\0\0\1\0'); c.call(0x167186,DESC); c.t=time.time(); log('tx %s'%c.st)
def air():
    while True:
        time.sleep(.001)
        with R:
            n=0
            while c.alive and c.u(0x182d3c) and time.time()-c.t>1.04e-3 and n<40:
                c.t+=1.04e-3; n+=1; b=c.u(DESC+0x28)
                if not c.seen or c.seen[-1][0]!=b: c.seen.append([b,0]); log('sending from %x, starts %s'%(b,bytes(c.mu.mem_read(b,12)).hex()))
                c.seen[-1][1]+=1
                try: done(c)
                except Dead as e: c.alive=False; log('CHIP STOPPED: %s after %s'%(e,c.seen))
                if c.alive and not c.u(0x182d3c): log('finished, sent %s, marks %d %d'%(c.seen,state(c,170),state(c,39)))
threading.Thread(target=air,daemon=True).start()
def nla(t,b): return struct.pack('<HH',4+len(b),t)+b+b'\0'*(-len(b)%4)
def handle(sub,p):
    v=struct.unpack('<I',p[:4])[0] if len(p)>=4 else 0
    if sub==0x0b: c.st['rate']=v
    elif sub==0x11: c.st['len']=v
    elif sub==0x1c: c.st['count']=v; c.w(0x18fa24,v)
    elif sub==0x1e: start(); R.release(); time.sleep(.148); R.acquire()
    elif sub==0x1f: c.mu.mem_write(0x1832c6,b'\0')
    elif sub==0x22: t,a,n=struct.unpack('<BII',p); return bytes(c.mu.mem_read(a,4*n))
    elif sub==0x23: t,a,v=struct.unpack('<BII',p); c.w(a,v)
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
            r=nla(3,struct.pack('<BBHi',2,sub,4+len(d),0)+d)
        k.send(struct.pack('<IHHII',20+len(r),t,0,seq,0)+bytes([1,1,0,0])+r)
s=socket.socket(socket.AF_UNIX,socket.SOCK_SEQPACKET); s.bind(S); s.listen(4); log('ready')
import atexit,signal
def bye(*a): log('packet memory %s'%('as before' if bytes(c.mu.mem_read(0x40310000,17816))==ram[0x10000:0x10000+17816] else 'CHANGED')); os._exit(0)
signal.signal(signal.SIGTERM,bye)
while True: k,_=s.accept(); threading.Thread(target=serve,args=(k,),daemon=True).start()
