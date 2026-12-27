# SPDX-License-Identifier: GPL-2.0-only
# A recording of the VTX test as it should look: our 32 calls in turn (802.11n packets, from test/signal_make.py) and, between them, the answers of a VTX in bind mode as AVATAR-OPENRF's own maker sends them
# (stream_test -iq bind 30 x.cf32 stream/assets VTX ffffffff).   answer_make.py OUT calls.bin answers.cf32 level_dB snr_dB [n]     level: of the answer against our calls
import sys,os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from signal_make import *
out,cf,af,lev,snr=sys.argv[1],open(sys.argv[2],'rb').read(),sys.argv[3],float(sys.argv[4]),float(sys.argv[5]); n=int(sys.argv[6]) if len(sys.argv)>6 else 40
N=int((n*7.163055+3)*40e3); y=np.zeros(N,complex); A=None if af=='-' else (np.fromfile(af,np.int8).astype(np.float32).view(np.complex64) if af.endswith('.i8') else np.fromfile(af,np.complex64)).reshape(-1,119296)
def rs(x,a,b,shift):          # resample by FFT, a -> b samples, then move by shift Hz at the new rate
    m=len(x)*b//a; X=np.fft.fft(x); h=min(len(x),m)//2; Z=np.zeros(m,complex); Z[:h]=X[:h]; Z[-h:]=X[-h:]; z=np.fft.ifft(Z)*m/len(x); return z*np.exp(2j*np.pi*shift*np.arange(m)/40e6)
for i in range(n):
    x=np.frombuffer(cf[(i%32)*17816:(i%32)*17816+17813],np.uint8); s=1+(i*37)%127; S=np.packbits(scr(s,16+8*17813)[16:].astype(np.uint8),bitorder='little'); b=(x^S).copy(); b[:22]=np.frombuffer(bytes.fromhex('40000000ffffffffffff57427505d60057427505d600'),np.uint8)[:22]
    b=bytes(b); p=pk40(b+struct.pack('<I',zlib.crc32(b)),s); o=int(round(i*7.163055*40e3))+4000; y[o:o+len(p)]+=p*np.exp(2j*np.pi*rng.random())
    if A is not None and i>=8:
        a=rs(A[i%len(A)],56,100,10e6+31e3); a*=np.sqrt(np.mean(abs(p)**2)/np.mean(abs(a)**2))*10**(lev/20); q=o+int(round((.0432+1.288)*40e3)); m=min(len(a),N-q); y[q:q+m]+=a[:m]
x=np.concatenate([y,np.zeros(-len(y)%40000,complex)]); t=np.arange(len(x))/40e6; X=np.fft.fft(x*np.exp(-2j*np.pi*(10e6-501e3)*t)); m=len(x)*27//40; h=m//2; Y=np.concatenate([X[:h],X[-(m-h):]]); y=np.fft.ifft(Y)*m/len(x); P=np.mean(abs(y[int(.2*27e3):int(.9*27e3)])**2); q=np.sqrt(P*10**(-snr/10)/2); y=y+q*(rng.normal(size=m)+1j*rng.normal(size=m)); y*=300/np.sqrt(P)
F=21152
with open(out,'wb') as f:      # as the radio does it: 6 bits, scaled for each piece of 0.78 ms
    for k in range(m//F):
        z=y[k*F:k*F+F]; pk=max(abs(z.real).max(),abs(z.imag).max()); sh=0
        while pk/(1<<sh)>31 and sh<8: sh+=1
        I=np.clip(np.floor(z.real/(1<<sh)),-32,31).astype(int)&63; Q=np.clip(np.floor(z.imag/(1<<sh)),-32,31).astype(int)&63; w=I|Q<<6; w=w[0::2]|w[1::2]<<12; f.write(struct.pack('<HHHBBHHI',0x5149,0x3150,k,9,sh,F,int(min(pk,2047)),0)); f.write(np.stack([w&255,w>>8&255,w>>16&255],1).astype(np.uint8).tobytes())
