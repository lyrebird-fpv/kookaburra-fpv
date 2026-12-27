# SPDX-License-Identifier: GPL-2.0-only
import struct,sys
d=open(sys.argv[1],'rb').read(); i=0; best=[];cur=[];last=None
while i+16<=len(d):
    if d[i:i+2]!=b'\x49\x51': i+=1; continue
    s,=struct.unpack('<H',d[i+4:i+6]); n,=struct.unpack('<H',d[i+8:i+10]); L=16+(n+1)//2*3
    if last is not None and ((s-last)&0xffff)>150: best=max(best,cur,key=len); cur=[]
    cur.append((i,L)); last=s; i+=L
best=max(best,cur,key=len); open(sys.argv[2],'wb').write(d[best[0][0]:best[-1][0]+best[-1][1]]); print(len(best),'frames',len(best)*.7834/1e3,'s')
