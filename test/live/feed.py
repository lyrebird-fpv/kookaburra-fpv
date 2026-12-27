# SPDX-License-Identifier: GPL-2.0-only
import sys,time,struct
f,pipe,secs=sys.argv[1],sys.argv[2],float(sys.argv[3]); d=open(f,'rb').read(); drop=int(sys.argv[4]) if len(sys.argv)>4 else 0; slow=float(sys.argv[5]) if len(sys.argv)>5 else 1
fr=[];i=0
while i+16<=len(d):
    n,=struct.unpack('<H',d[i+8:i+10]); L=16+(n+1)//2*3; fr.append(d[i:i+L]); i+=L
o=open(pipe,'wb',buffering=0); t0=time.time(); t=0; k=0; import random; random.seed(1); lost=0
try:
    while t<secs:
        x=fr[k%len(fr)]; n=struct.unpack('<H',x[8:10])[0]; k+=1
        if drop and random.randrange(drop)==0: lost+=n; t+=n/27e6; continue
        h=bytearray(x[:16]); l=struct.unpack('<HH',x[12:16]); l=l[0]|l[1]<<16; l+=lost; lost=0; h[12:16]=struct.pack('<I',l); t+=(n+l)/27e6
        w=t0+t*slow-time.time()
        if w>0: time.sleep(w)
        o.write(bytes(h)+x[16:])
except BrokenPipeError: print('pipe closed')
