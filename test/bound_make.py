# SPDX-License-Identifier: GPL-2.0-only
# A recording of the bind test as it should look, thinned out as keep.h does it: one short piece a second and a long one at the end.  bound_make.py OUT calls.bin any.cf32 us.cf32 video.cf32 CASE [seconds of the long piece]
# calls.bin: kooka-core wifi-calls calls.bin VTX. The answers: stream_test -iq bind|link|video of AVATAR-OPENRF.  CASE: good (takes our ID in step 2, silent 5 s, answers us, then video); stays (never takes it); lost (takes it and is never heard again); none (no VTX at all); novideo (answers us to the end); late (good, but the recording begins in step 3, and the radio's count starts afresh once)
import sys,os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from signal_make import *
out,cf,case=sys.argv[1],open(sys.argv[2],'rb').read(),sys.argv[6]; long=float(sys.argv[7]) if len(sys.argv)>7 else 1.2; T=7.163055; F=21152; FMS=F/27e3
ld=lambda p:np.memmap(p,np.complex64,'r').reshape(-1,119296); ANY,US,VID=map(ld,sys.argv[3:6])
def rs(x,a,b,shift):
    m=len(x)*b//a; X=np.fft.fft(x); h=min(len(x),m)//2; Z=np.zeros(m,complex); Z[:h]=X[:h]; Z[-h:]=X[-h:]; z=np.fft.ifft(Z)*m/len(x); return z*np.exp(2j*np.pi*shift*np.arange(m)/40e6)
ST=[.35,12.7,15.1,30.5]        # s after the start of the recording
if case=='late': ST=[-20.,-8.,-6.,1.5]      # as version 23 does it: the recording begins in step 3
def call(k):
    t=k*T/1e3; s=max([i for i in range(4) if ST[i]<=t],default=-1); return s,k%32
def answer(k):
    t=k*T/1e3; s,_=call(k)
    if s<0 or case=='none' or t<.6: return None
    if case=='late': return VID[k%len(VID)] if t>2.9 else US[k%len(US)]
    if s==0 or case=='stays': return ANY[k%len(ANY)]
    if t<ST[1]+.4: return ANY[k%len(ANY)]
    if case=='lost' or t<18.: return None
    return VID[(k-int(33/T*1e3))%len(VID)] if s==3 and t>32 and case!='novideo' else US[k%len(US)]
Nz=None
def piece(t0,ms):          # samples from t0 (ms) on, at 27 MS/s
    global Nz
    N=int(ms*40e3)//40000*40000+40000; y=np.zeros(N+400000,complex); lead=200000      # 5 ms before and after
    for k in range(int((t0-14)/T),int((t0+ms+3)/T)+2):
        s,n=call(k)
        if s<0: continue
        o=int(round((k*T-t0)*40e3))+lead; i=32*s+n; x=np.frombuffer(cf[i*17816:i*17816+17813],np.uint8); sd=1+(k*37)%127; S=np.packbits(scr(sd,16+8*17813)[16:].astype(np.uint8),bitorder='little'); b=(x^S).copy(); b[:22]=np.frombuffer(bytes.fromhex('40000000ffffffffffff57427505d60057427505d600'),np.uint8)[:22]
        b=bytes(b); p=pk40(b+struct.pack('<I',zlib.crc32(b)),sd)*np.exp(2j*np.pi*rng.random()); put(y,o,p); P=np.mean(abs(p)**2); Nz=Nz or P; a=answer(k)
        if a is not None: a=rs(np.asarray(a),56,100,10e6+31e3); put(y,o+int(round((.0432+1.288)*40e3)),a*np.sqrt(P/np.mean(abs(a)**2)))
    t=np.arange(len(y))/40e6; X=np.fft.fft(y*np.exp(-2j*np.pi*(10e6-501e3)*t)); m=len(y)*27//40; h=m//2; Y=np.concatenate([X[:h],X[-(m-h):]]); z=np.fft.ifft(Y)*m/len(y); z=z[135000:]; P=Nz or 1.; q=np.sqrt(P*10**-2.4/2); z=z+q*(rng.normal(size=len(z))+1j*rng.normal(size=len(z))); return z*300/np.sqrt(P)
def put(y,o,p):
    a=max(0,o); b=min(len(y),o+len(p))
    if b>a: y[a:b]+=p[a-o:b-o]
with open(out,'wb') as f:
    def write(first,n,off=0):
        global Nz
        z=piece(first*FMS,n*FMS)
        for j in range(n):
            w=z[j*F:j*F+F]; k=first+j-off; pk=max(abs(w.real).max(),abs(w.imag).max()); sh=0
            while pk/(1<<sh)>31 and sh<8: sh+=1
            I=np.clip(np.floor(w.real/(1<<sh)),-32,31).astype(int)&63; Q=np.clip(np.floor(w.imag/(1<<sh)),-32,31).astype(int)&63; v=I|Q<<6; v=v[0::2]|v[1::2]<<12; f.write(struct.pack('<HHHBBHHI',0x5149,0x3150,k&0xffff,9,sh,F,int(min(pk,2047)),0)); f.write(np.stack([v&255,v>>8&255,v>>16&255],1).astype(np.uint8).tobytes())
    Nz=None; piece(1000,8)
    if case=='late':
        for s in range(0,9): write(int(s*1e3/FMS)+1,22,-60000 if s<2 else 0)
        write(int(9e3/FMS)+1,int(long*1e3/FMS))
    else:
        for s in range(0,43): write(int(s*1e3/FMS)+1,22)
        write(int(43e3/FMS)+1,int(long*1e3/FMS))
