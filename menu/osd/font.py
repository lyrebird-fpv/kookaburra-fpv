# SPDX-License-Identifier: AGPL-3.0-or-later
# The flight controller's characters for wide.c: BTFL_000.bmp (24 x 36 each, grey 7f7f7f is see-through) as 36 x 54 in the panel's own colours.
# font.bin: for each of the 256: 54 rows of 36 brightness bytes, then 27 rows of 18 pairs of colour bytes. 0 is see-through.   python3 font.py OUT
import sys,os,numpy as np
from PIL import Image
a=np.asarray(Image.open(os.path.dirname(os.path.abspath(__file__))+'/BTFL_000.bmp').convert('RGB')).astype(float); o=b''
def big(x,mode,s): return np.asarray(Image.fromarray(x.astype(np.float32),mode='F').resize(s,mode),float)
for k in range(256):
    g=a[k//16*36:k//16*36+36,k%16*24:k%16*24+24]; on=(np.abs(g-127).max(2)>6).astype(float); B=Image.BILINEAR
    A=big(on,B,(36,54)); c=[big(g[...,i]*on,B,(36,54))/np.maximum(A,1e-3) for i in range(3)]; r,G,b=[np.clip(x,0,255) for x in c]
    y=.2126*r+.7152*G+.0722*b; Y=np.where(A>.5,np.clip(np.rint(16+y*219/255),16,235),0).astype(np.uint8)
    m=A>.5; h=lambda x:(np.where(m,x,0).reshape(27,2,18,2).sum((1,3))/np.maximum(m.reshape(27,2,18,2).sum((1,3)),1)); M=m.reshape(27,2,18,2).any((1,3))
    u=np.where(M,np.clip(np.rint(128+h(b-y)/1.8556*224/255),16,240),0).astype(np.uint8); v=np.where(M,np.clip(np.rint(128+h(r-y)/1.5748*224/255),16,240),0).astype(np.uint8)
    o+=Y.tobytes()+np.stack([u,v],-1).tobytes()
open(sys.argv[1],'wb').write(o); assert len(o)==256*2916
