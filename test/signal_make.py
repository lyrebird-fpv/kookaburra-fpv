# SPDX-License-Identifier: GPL-2.0-only
# The packet that carries the goggles' signal, as an 802.11n transmitter with 40 MHz would send it (centre 5795 MHz), recorded at 5805 MHz. Written from the standard, not from src/.
import sys,numpy as np,zlib,struct; sys.argv0=sys.argv; sys.path.insert(0,__file__.rsplit('/',1)[0])
from wifi_make import *
rng=np.random.default_rng(5); D=[k for k in range(-58,59) if abs(k)>1 and abs(k) not in(11,25,53)]; Lft=Lm+[1]; 
HL=dict(zip(range(-58,59),Lm+[1]+Lp+[-1,-1,-1,1,0,0,0,-1,1,1,-1]+Lm+[1]+Lp))
def s40(car,cp):
    f=np.zeros(128,complex)
    for k,v in car.items(): f[k%128]=v*(1j if k>0 else 1)
    t=np.fft.ifft(f)*128/np.sqrt(len(car)); return np.concatenate([t[128-cp:],t]) if cp else t
def dup(car): return {**{k-32:v for k,v in car.items()},**{k+32:v for k,v in car.items()}}
def leg(pts,p): ks=[k for k in range(-26,27) if k and abs(k) not in(7,21)]; d=dict(zip(ks,pts)); d.update(zip((-21,-7,7,21),[p*v for v in(1,1,1,-1)])); return s40(dup(d),32)
def pk40(psdu,seed):
    t=np.tile(s40(dup(STF),0),4)[:320]; l=s40(dup(LTF),0); out=[t,l[64:],l,l]; n=16+8*len(psdu)+6; ns=-(-n//540); dur=ns*3.6+16
    out.append(leg(mapq(inter(conv(lsig(6,int(-(-dur//4)*3-3))),16,1),1),POL[0]))
    h=[1,1,1,0,0,0,0,1]+[(len(psdu)>>i)&1 for i in range(16)]+[1,1,1,0,0,0,0,1,0,0]; h+=crc8(h)+[0]*6; c=conv(h); out+=[leg(mapq(inter(c[k*48:k*48+48],16,1),1)*1j,POL[1+k]) for k in(0,1)]
    out+=[np.tile(s40(dup(STF),0),2)[:160],s40(HL,32)]
    d=np.concatenate([np.zeros(16,int),np.unpackbits(np.frombuffer(psdu,np.uint8),bitorder='little').astype(int),np.zeros(ns*540-16-8*len(psdu),int)])^scr(seed,ns*540); d[n-6:n]=0; c=punct(conv(d),(5,6)).reshape(ns,648)
    for i in range(ns): x=dict(zip(D,mapq(inter(c[i],18,6),6))); x.update(zip((-53,-25,-11,11,25,53),[POL[(3+i)%127]*[1,1,1,-1,-1,1][(j+i)%6] for j in range(6)])); out.append(s40(x,16))
    return np.concatenate(out)
if __name__=='__main__':
    out,pk,snr,mode=sys.argv[1],open(sys.argv[2],'rb').read(),float(sys.argv[3]),sys.argv[4]; parts=[np.zeros(4000,complex)]; seeds=[5,71,99,71,1,64,71,127] if mode!='wrong' else [5,72,99,1,64]
    if mode[:4]=='beat':        # 12 packets 3 ms apart, the first with the signal; then 20 every 7.163 ms, all with it ('beat'), or some late and some without ('beatbad')
        S=lambda s:np.packbits(scr(s,16+8*len(pk))[16:].astype(np.uint8),bitorder='little'); P=np.frombuffer(pk,np.uint8); X=P^S(71); X[:24]=P[:24]; at=0; ts=[i*3. for i in range(12)]+[36.+i*7.163 for i in range(48 if mode=="beatlong" else 20)]; bad=mode=='beatbad'; tr=mode=='beattrial'       # beattrial: three packets well before the rest
        if bad: ts[20]+=.05; ts[25]+=.4
        if tr: ts=[0.,3.,6.]+[t+40 for t in ts]
        N=int((ts[-1]+2)*40e3); y=np.zeros(N,complex); seeds=[]
        for i,t in enumerate(ts):
            s=1+(i*37)%127; q=S(s); q[:24]=0; b=bytearray((X^q).tobytes()) if (i>=12+3*tr or i==3*tr or i==0) and not (bad and i%4==3) else bytearray(pk) if s!=71 else bytearray(17813); b[22:24]=struct.pack('<H',i<<4); p=pk40(bytes(b)+struct.pack('<I',zlib.crc32(bytes(b))),s); o=int(round(t*40e3)); y[o:o+len(p)]+=p*np.exp(2j*np.pi*rng.random())
        parts+=[y]
    for i,s in enumerate(seeds):
        b=bytearray(pk); b[22:24]=struct.pack('<H',(i*37+500)<<4&0xffff)     # the chip writes its own number there
        p=pk40(bytes(b)+struct.pack('<I',zlib.crc32(bytes(b))),s); e=np.zeros(len(p)+16,complex); e[:len(p)]+=p; e[5:5+len(p)]+=p*(.2-.15j); parts+=[e*np.exp(2j*np.pi*rng.random()),np.zeros(3200,complex)]
    x=np.concatenate(parts); x=np.concatenate([x,np.zeros(-len(x)%40000,complex)]); t=np.arange(len(x))/40e6; X=np.fft.fft(x*np.exp(-2j*np.pi*(10e6-501e3)*t)); m=len(x)*27//40; h=m//2; Y=np.concatenate([X[:h],X[-(m-h):]]); y=np.fft.ifft(Y)*m/len(x); q=np.sqrt(10**(-snr/10)/2); y=y+q*(rng.normal(size=m)+1j*rng.normal(size=m)); y*=9
    if mode=='clip': y=y*6; a=np.abs(y); y=np.where(a>30,y/a*30,y)
    F=21824
    with open(out,'wb') as f:
        for k in range(m//F): z=y[k*F:k*F+F]; I=np.clip(np.floor(z.real),-32,31).astype(int)&63; Q=np.clip(np.floor(z.imag),-32,31).astype(int)&63; w=(I|Q<<6); w=w[0::2]|w[1::2]<<12; f.write(struct.pack('<HHHBBHHI',0x5149,0x3150,k,9,1,F,30,0)); f.write(np.stack([w&255,w>>8&255,w>>16&255],1).astype(np.uint8).tobytes())
