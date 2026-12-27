# SPDX-License-Identifier: GPL-2.0-only
# Tests the rule for the chip's scrambler on real recordings: every packet's whole waveform is worked out beforehand from its number and compared with what was on the air.
# rule_check.py raw.ci16 list.txt packet.bin c0[,c1..]   c: scrambler steps the start is off (0: 37)
import sys,numpy as np; sys.path.insert(0,__file__.rsplit('/',1)[0]); from signal_make import *; from scipy.signal import resample_poly
raw=np.memmap(sys.argv[1],'<i2'); P=[l.split() for l in open(sys.argv[2])]; pk=open(sys.argv[3],'rb').read(); C=[int(x) for x in sys.argv[4].split(',')]; every=int(sys.argv[5]) if len(sys.argv)>5 else 1
hits=[float(p[1]) for p in P if p and p[0]=='P' and p[2]=='1']; K=[(float(p[1]),float(p[2])) for p in P if p and p[0]=='K']; t=[a for a,_ in K]; h=hits[-1]        # the last hit is number 150 of the first part
NB=4050; pb=np.unpackbits(np.frombuffer(pk[:NB],np.uint8),bitorder='little').astype(int); LONG=[scr(s,127) for s in (71,37)]
def stream(which,phase,n): return np.take(LONG[which],(np.arange(n)+phase)%127)
s71=stream(0,16,8*NB); 
def state(phase):          # seed whose stream is the one of 37, 'phase' steps on
    b=stream(1,phase,7); s=int(''.join(map(str,b)),2)
    for _ in range(7): s=(s>>1)|(((s^(s>>4))&1)<<6)
    return s
def wave(n_buf,N,c,khz):
    x=pb^s71^stream(1,(66*n_buf+16)%127,8*NB); x[:192]=pb[:192]; y=pk40(np.packbits(x.astype(np.uint8),bitorder='little').tobytes(),state((66*N+c)%127))
    y=resample_poly(y,2,1); y=y*np.exp(2j*np.pi*(-10e6+khz*1e3)/80e6*np.arange(len(y))); return resample_poly(y,27,80)
def like(at,w):
    o=int(round(at*27000)); a=int(60e-6*27e6); n=4800; best=0; w=w[a:a+n]
    q=np.array(raw[2*(o+a-60):2*(o+a+n+60)],float); q=q[0::2]+1j*q[1::2]
    if len(q)<n+120: return 0,0
    for d in range(120):
        z=(q[d:d+n]*w.conj()).reshape(-1,300); e=np.sqrt((abs(q[d:d+n])**2).sum()*(abs(w)**2).sum()); m=abs(z.sum(1)).sum()/e
        if m>best: best,bd=m,d-60
    return best,bd
if __name__=='__main__':
    A0=h-150*3; res={c:[[],[]] for c in C}; e=A0+253*3; bprev=None; k=-1; kk=0
    for at,khz in K:
        if at<A0-.5: continue
        if at<e+1.5: f=(at-A0)/3; k=round(f); part=0; n_buf,N=4+2*k,4+k
        else:
            if bprev is None: bprev=e; k=-1
            k+=round((at-bprev)/7.163); bprev=at; part=1; n_buf=N=258+k
        kk+=1
        if kk%every: continue
        for c in C: res[c][part].append((like(at,wave(n_buf,N,c,khz))[0],k))
    for c in C:
        for part in (0,1):
            m=np.array([x for x,_ in res[c][part]]); 
            if len(m): print('start %+d, part %d: %d packets, likeness middle %.2f, lowest %.2f, above 0.4: %d'%(c,part+1,len(m),np.median(m),m.min(),(m>.4).sum()))
            if len(m) and (m>.4).sum() not in(0,len(m)): print('   numbers below:',[k for x,k in res[c][part] if x<=.4][:60])
