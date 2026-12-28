# SPDX-License-Identifier: GPL-2.0-only
# Makes a recording with Wi-Fi packets in it, to test "kooka-core wifi". Written from the 802.11 standard on its own, not from src/wlan.h.
import numpy as np, sys, zlib, struct
from fractions import Fraction
rng=np.random.default_rng(3)
Lm=[1,1,-1,-1,1,1,-1,1,-1,1,1,1,1,1,1,-1,-1,1,1,-1,1,-1,1,1,1,1]; Lp=[1,-1,-1,1,1,-1,1,-1,1,-1,-1,-1,-1,-1,1,1,-1,-1,1,-1,1,-1,1,1,1,1]
LTF=dict(zip(list(range(-26,0))+list(range(1,27)),Lm+Lp)); HTLTF={**LTF,-28:1,-27:1,27:-1,28:-1}
S=np.sqrt(13/6)*(1+1j); STF={-24:S,-20:-S,-16:S,-12:-S,-8:-S,-4:S,4:-S,8:-S,12:S,16:S,20:S,24:S}
def scr(seed,n):
    x=[(seed>>i)&1 for i in range(7)]   # x[6]=x7 ... x[0]=x1
    o=[]
    for _ in range(n):
        b=x[6]^x[3]; o.append(b); x=[b]+x[:6]
    return np.array(o)
POL=1-2*scr(127,127)
def conv(b):
    r=[0]*6; o=[]
    for v in b:
        w=[v]+r; o+=[w[0]^w[2]^w[3]^w[5]^w[6], w[0]^w[1]^w[2]^w[3]^w[6]]; r=w[:6]
    return np.array(o)
PUN={(1,2):[1,1],(2,3):[1,1,1,0],(3,4):[1,1,1,0,0,1],(5,6):[1,1,1,0,0,1,1,0,0,1]}
def punct(c,r): p=np.array(PUN[r]*(len(c)//len(PUN[r])+1),bool)[:len(c)]; return c[p]
def inter(b,ncol,nbpsc):
    N=len(b); s=max(1,nbpsc//2); o=np.zeros(N,int)
    for k in range(N):
        i=N//ncol*(k%ncol)+k//ncol; j=s*(i//s)+(i+N-ncol*i//N)%s; o[j]=b[k]
    return o
def mapq(b,n):
    b=b.reshape(-1,n)
    g={1:{(0,):-1,(1,):1},2:{(0,0):-3,(0,1):-1,(1,1):1,(1,0):3},3:{(0,0,0):-7,(0,0,1):-5,(0,1,1):-3,(0,1,0):-1,(1,1,0):1,(1,1,1):3,(1,0,1):5,(1,0,0):7}}
    if n==1: return np.array([g[1][tuple(x)] for x in b],complex)
    k={2:2,4:10,6:42}[n]**-.5; h=n//2; return k*np.array([g[h][tuple(x[:h])]+1j*g[h][tuple(x[h:])] for x in b])
def sym(car,cp):
    f=np.zeros(64,complex)
    for k,v in car.items(): f[k%64]=v
    t=np.fft.ifft(f)*64/np.sqrt(len(car)); return np.concatenate([t[64-cp:],t]) if cp else t
def dsym(pts,ht,pil,cp):
    e=28 if ht else 26; ks=[k for k in range(-e,e+1) if k and abs(k) not in(7,21)]; d=dict(zip(ks,pts)); d.update(zip((-21,-7,7,21),pil)); return sym(d,cp)
def sigfield(bits,p,turn): return dsym(mapq(inter(conv(bits),16,1),1)*(1j if turn else 1),False,[p*v for v in(1,1,1,-1)],16)
RL={6:(11,1,(1,2)),9:(15,1,(3,4)),12:(10,2,(1,2)),18:(14,2,(3,4)),24:(9,4,(1,2)),36:(13,4,(3,4)),48:(8,6,(2,3)),54:(12,6,(3,4))}
RH=[(1,(1,2)),(2,(1,2)),(2,(3,4)),(4,(1,2)),(4,(3,4)),(6,(2,3)),(6,(3,4)),(6,(5,6))]
def lsig(rate,n):
    b=[int(c) for c in {6:'1101',9:'1111',12:'0101',18:'0111',24:'1001',36:'1011',48:'0001',54:'0011'}[rate]]+[0]+[(n>>i)&1 for i in range(12)]; b+=[sum(b)%2]+[0]*6; return b
def crc8(b):
    c=[1]*8
    for m in b:
        t=c[7]^m; c=[t,c[0]^t,c[1]^t]+c[2:7]
    return [1-v for v in c[::-1]]
def packet(rate,ht,psdu,seed,sgi=False,wide=False,cut=1.0):
    t=np.tile(sym(STF,0),3)[:160]; l=sym(LTF,0); out=[t,l[32:],l,l]
    bits,r=(RH[rate] if ht else RL[rate][1:]); nd=(52 if ht else 48); per=nd*bits*r[0]//r[1]*(1 if not wide else 1); per=108*bits*r[0]//r[1] if wide else per; n=16+8*len(psdu)+6; ns=-(-n//per)
    d=np.concatenate([np.zeros(16,int),np.unpackbits(np.frombuffer(psdu,np.uint8),bitorder='little').astype(int),np.zeros(ns*per-16-8*len(psdu),int)]); d=d^scr(seed,len(d)); d[n-6:n]=0
    c=None if wide else punct(conv(d),r).reshape(ns,-1)
    if ht:
        dur=ns*(72 if sgi else 80)+80*4; ll=-(-dur//80)*3-3
        out+=[sigfield(lsig(6,ll),POL[0],0)]; h=[(rate>>i)&1 for i in range(7)]+[int(wide)]+[(len(psdu)>>i)&1 for i in range(16)]+[1,1,1,0,0,0,0,int(sgi),0,0]; h+=crc8(h)+[0]*6
        # both header symbols share one code word
        cc=conv(h); out+=[dsym(mapq(inter(cc[k*48:k*48+48],16,1),1)*1j,False,[POL[1+k]*v for v in(1,1,1,-1)],16) for k in(0,1)]
        out+=[np.tile(sym(STF,0),2)[:80],sym(HTLTF,16)]; z=3; P=[1,1,1,-1]
    else: out+=[sigfield(lsig(rate,len(psdu)),POL[0],0)]; z=1
    if wide:   # only the header can be read in half the width: the rest is any signal of the right length
        m=int(ns*(72 if sgi else 80)*cut); out.append(np.tile(sym(LTF,16),m//80+1)[:m]*1.0); return np.concatenate(out)
    for i in range(int(ns*cut)):
        pil=[POL[(z+i)%127]*([1,1,1,-1][(j+i)%4] if ht else [1,1,1,-1][j]) for j in range(4)]; out.append(dsym(mapq(inter(c[i],13 if ht else 16,bits),bits),ht,pil,8 if (ht and sgi) else 16))
    return np.concatenate(out)
def frame(n,k):
    b=bytes([0x88,0])+bytes([0x55]*8)+b'AVATG3'+bytes([k&255,k>>8])+bytes(i%10 for i in range(n-4-18)); return b+struct.pack('<I',zlib.crc32(b))
def own(b): b=bytearray(b[:-4]); b[0x200:0x210]=b'\x41\x56\x41\x54\x41\x52\x47\x33\x2d\x4f\x57\x4e\x2d\x44\x41\x54'; return bytes(b)+struct.pack('<I',zlib.crc32(bytes(b)))
def write(path,x20,snr,off,gapless=True):
    # 20 -> 27 MS/s in the frequency domain, block by block
    n=len(x20)//2000000*2000000 or len(x20); x=np.concatenate([x20,np.zeros(-len(x20)%20000,complex)]); X=np.fft.fft(x); m=len(x)*27//20; Y=np.zeros(m,complex); h=len(x)//2; Y[:h]=X[:h]; Y[-h:]=X[-h:]; y=np.fft.ifft(Y)*m/len(x)
    y=y*np.exp(2j*np.pi*off*np.arange(m)/27e6); s=np.sqrt(27/20*10**(-snr/10)/2); y+=s*(rng.normal(size=m)+1j*rng.normal(size=m)); y=y*8+0
    F=21824
    with open(path,'wb') as f:
        for q in range(m//F):
            z=y[q*F:q*F+F]; I=np.clip(np.floor(z.real),-32,31).astype(int)&63; Q=np.clip(np.floor(z.imag),-32,31).astype(int)&63; w=(I|Q<<6); w=w[0::2]|w[1::2]<<12; b=np.stack([w&255,w>>8&255,w>>16&255],1).astype(np.uint8)
            f.write(struct.pack('<HHHBBHHI',0x5149,0x3150,q&0xffff,9,1,F,30,0)); f.write(b.tobytes())
if __name__=='__main__':
    out,mode,snr,off=sys.argv[1],sys.argv[2],float(sys.argv[3]),float(sys.argv[4])*1e3; n=int(sys.argv[5]) if len(sys.argv)>5 else 90; seed=93; parts=[np.zeros(3000,complex)]; truth=[]
    kinds=[(6,0,0),(0,1,0),(7,1,0),(7,1,1),(3,1,0),(54,0,0),(24,0,0)] if mode!='mixed' else [(r,0,0) for r in RL]+[(r,1,g) for r in range(8) for g in(0,1)]
    for k in range(n):
        r,ht,g=kinds[k%len(kinds)]
        sd={'fixed':93,'mixed':93,'counter':(5+k)%127+1,'random':int(rng.integers(1,128))}.get(mode)
        if mode in('none','long','long40','longcut'): break
        if mode=='others': p=packet(r,ht,frame(300,k),sd or 7,g)
        else: p=packet(r,ht,frame(1015,k),sd,g)
        a=np.exp(2j*np.pi*rng.random()); e=np.zeros(len(p)+8,complex); e[:len(p)]+=p; e[3:3+len(p)]+=p*(.3-.2j); e[7:7+len(p)]+=p*.12j; parts+=[e*a,np.zeros(int(rng.integers(500,3000)),complex)]; truth.append(sd)
    if mode in('long','long40','longcut'):
        parts=[np.zeros(3000,complex)]; w=mode=='long40'
        for k in range(n):
            for r,L in ((0,1011),(7,1011),(7,2304),(7,4000),(7,8000),(7,12000),(4,17813),(7,17813)):
                f=frame(L+4,k); f=own(f) if L==1011 else f; p=packet(r,1,f,93,w,w,.4 if mode=='longcut' and L>8000 else 1); parts+=[p*np.exp(2j*np.pi*rng.random()),np.zeros(int(rng.integers(500,3000)),complex)]
    if mode=='none': parts.append(np.zeros(400000,complex))
    write(out,np.concatenate(parts),snr,off); print(' '.join(map(str,truth)))
