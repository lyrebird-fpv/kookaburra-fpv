# SPDX-License-Identifier: GPL-2.0-only
# Packs the programs for the goggles into one file, which mod/launch.c unpacks.   python3 mod/pack.py OUT NAME=FILE[:x] ...
import lzma,struct,sys,zlib
h=b''; d=b''
for a in sys.argv[2:]:
    n,f=a.split('=',1); x=f.endswith(':x'); b=open(f[:-2] if x else f,'rb').read(); assert len(n)<32 and '/' not in n; h+=struct.pack('<32sII',n.encode(),len(b),0o755 if x else 0o644); d+=b
raw=struct.pack('<I',len(sys.argv)-2)+h+d
best=min((lzma.compress(raw,format=lzma.FORMAT_ALONE,filters=[{'id':lzma.FILTER_LZMA1,'preset':9|lzma.PRESET_EXTREME,'dict_size':1<<23,'lc':lc,'lp':lp,'pb':pb}]) for lc,lp,pb in ((3,0,2),(0,2,2),(1,2,2),(2,2,2))),key=len)
open(sys.argv[1],'wb').write(b'KOOKAPK1'+struct.pack('<II',len(raw),zlib.crc32(raw))+best); print('%s: %d files, %d KB, packed %d KB'%(sys.argv[1],len(sys.argv)-2,len(raw)//1024,(len(best)+16)//1024))
