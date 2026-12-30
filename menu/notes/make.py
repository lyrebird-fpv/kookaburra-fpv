# SPDX-License-Identifier: AGPL-3.0-or-later
# The messages in the goggles: 1280x720 pictures, coded with x265 in such a way that they fit the VTX's own parameter sets (src/play.h), so that the goggles' decoder sees no change between them and the video.
# Usage: python3 make.py OUT_DIR [PREVIEW_DIR]. Makes notes.bin: 'AVNO', count, then for each: name (12), size (4), an access unit (sets and an IDR picture).
import cairocffi as c, subprocess, struct, sys, os, re, tempfile
HERE=os.path.dirname(os.path.abspath(__file__)); out=sys.argv[1]; prev=sys.argv[2] if len(sys.argv)>2 else None
SETS=bytes(int(x,16) for x in re.search(r'SETS\[\] = \{(.*?)\}',open(HERE+'/../../src/play.h').read())[1].split(','))
N=[('start','Starting','This takes about 20 seconds.','',0),
 ('look','Looking for your VTX','Switch it on. New to these goggles?','Then press its bind button.',0),
 ('take','VTX found','Connecting it to these goggles.','',0),
 ('back','VTX is restarting','This takes a few seconds.','',0),
 ('on','Connected','Waiting for the picture.','',0),
 ('lost','Signal lost','Searching again.','',1),
 ('over','No VTX for 10 minutes','Choose Kookaburra to look again.','',0),
 ('wifi','Wi-Fi is in use','Turn off hotspot, Screen Cast','and Wi-Fi, then try again.',1),
 ('busy','The radio is in use','Close OpenOFDM or PC Display,','then try again.',1),
 ('memory','Not enough memory free','Restart the goggles, then','try again.',1),
 ('restart','Restart the goggles','The Wi-Fi chip needs a restart.','',1),
 ('hot','Goggles too hot','The radio was switched off.','Let the goggles cool down.',1),
 ('time','30 minutes are over','The radio transmits no longer in one go.','Choose Kookaburra to go on.',0),
 ('fail','That did not work','Restart the goggles and try again.','The logs say what happened.',1)]
def draw(t,a,b,bad):
    s=c.ImageSurface(c.FORMAT_RGB24,1280,720); x=c.Context(s); x.set_source_rgb(.045,.055,.075); x.paint()
    def text(y,z,size,col,bold=False):
        x.select_font_face('DejaVu Sans',c.FONT_SLANT_NORMAL,c.FONT_WEIGHT_BOLD if bold else c.FONT_WEIGHT_NORMAL); x.set_font_size(size); e=x.text_extents(z); assert e[2]<1100,z; x.move_to(640-e[2]/2-e[0],y); x.set_source_rgb(*col); x.show_text(z)
    text(190,'KOOKABURRA',34,(.35,.80,.71)); x.rectangle(600,222,80,4); x.fill()
    text(340,t,68,(1,.62,.42) if bad else (1,1,1),True); text(430,a,38,(.80,.83,.87)); b and text(486,b,38,(.80,.83,.87)); text(620,'BACK ends this',30,(.55,.59,.65)); return s
class R:
    def __init__(s,b): s.b=b; s.p=0
    def u(s,n):
        v=0
        for _ in range(n): v=v<<1|(s.b[s.p>>3]>>(7-(s.p&7))&1); s.p+=1
        return v
    def ue(s):
        z=0
        while not s.u(1): z+=1
        return (1<<z)-1+s.u(z)
    def se(s): v=s.ue(); return (v+1)//2 if v&1 else -(v//2)
class W:
    def __init__(s): s.b=[]
    def u(s,v,n): s.b+=[v>>i&1 for i in range(n-1,-1,-1)]
    def ue(s,v): v+=1; n=v.bit_length(); s.u(0,n-1); s.u(v,n)
    def se(s,v): s.ue(2*v-1 if v>0 else -2*v)
def nals(d): return [n.rstrip(b'\0') if 0 else n for n in re.split(b'\0\0\0?\1',d)[1:]]
def plain(n): return n.replace(b'\0\0\3',b'\0\0')
def guard(n):
    o=bytearray(); z=0
    for v in n:
        if z>=2 and v<=3: o.append(3); z=0
        o.append(v); z=0 if v else z+1
    return bytes(o)
P='keyint=1:ctu=64:min-cu-size=8:max-tu-size=32:tu-intra-depth=1:tu-inter-depth=1:no-signhide=1:tskip=1:sao=1:strong-intra-smoothing=1:constrained-intra=1:aq-mode=1:qg-size=32:no-wpp=1:slices=1:frame-threads=1:pools=1:no-info=1:no-open-gop=1:bframes=0:ref=1:log2-max-poc-lsb=8:no-opt-qp-pps=1:no-deblock=0:colormatrix=bt709:rd=6:log-level=error'
recs=[]
for name,t,a,b,bad in N:
    s=draw(t,a,b,bad); bgra=bytes(s.get_data()); assert s.get_stride()==5120
    if prev: s.write_to_png(f'{prev}/{name}.png')
    d=subprocess.run(['ffmpeg','-v','error','-f','rawvideo','-pix_fmt','bgr0','-s','1280x720','-i','-','-vf','scale=out_color_matrix=bt709:out_range=tv,format=yuv420p','-c:v','libx265','-preset','slow','-crf','20','-x265-params',P,'-frames:v','1','-f','hevc','-'],input=bgra,capture_output=True,check=True).stdout
    sps=pps=sl=None
    for n in nals(d):
        k=n[0]>>1&63
        if k==33: sps=n
        elif k==34: pps=n
        elif k in(19,20): assert sl is None; sl=n
    # x265's own settings, as far as a picture of its own depends on them: they have to be the VTX's
    r=R(plain(pps)[2:]); pid,sid=r.ue(),r.ue(); dep,outp=r.u(1),r.u(1); extra=r.u(3); sign,cabac=r.u(1),r.u(1); r.ue(); r.ue(); iqp=r.se(); cip,ts,dq=r.u(1),r.u(1),r.u(1); depth=r.ue() if dq else -1; cb,cr=r.se(),r.se(); sco,wp,wb,tqb,tiles,sync=[r.u(1) for _ in range(6)]; lfs=r.u(1); dfc=r.u(1); over=dis=0
    if dfc: over=r.u(1); dis=r.u(1); (dis or (r.se(),r.se()))
    got=dict(sign=sign,cip=cip,ts=ts,dq=dq,depth=depth,cb=cb,cr=cr,sco=sco,tqb=tqb,tiles=tiles,sync=sync,dis=dis,extra=extra,outp=outp); assert got==dict(sign=0,cip=1,ts=1,dq=1,depth=1,cb=0,cr=0,sco=0,tqb=0,tiles=0,sync=0,dis=0,extra=0,outp=0),got
    body=plain(sl); r=R(body[2:]); assert r.u(1)==1; r.u(1); assert r.ue()==pid; assert r.ue()==2; sao=(r.u(1),r.u(1)); dqp=r.se()
    db=0
    if over: db=r.u(1); assert not db
    if lfs and (any(sao) or not dis): r.u(1)
    assert r.u(1)==1
    while r.p&7: assert r.u(1)==0
    data=body[2+r.p//8:]
    w=W(); w.u(1,1); w.u(0,1); w.ue(0); w.ue(2); w.u(sao[0],1); w.u(sao[1],1); w.se(26+iqp+dqp-26); w.u(1,1); w.u(1,1)          # as grey_picture in src/play.h; the VTX's PPS: QP 26, no deblocking control
    while len(w.b)&7: w.u(0,1)
    h=bytes(int(''.join(map(str,w.b[i:i+8])),2) for i in range(0,len(w.b),8)); au=SETS+b'\0\0\0\1'+bytes([19<<1,1])+guard(h+data)
    raw=lambda z:subprocess.run(['ffmpeg','-v','error','-f','hevc','-i','-','-f','rawvideo','-pix_fmt','yuv420p','-'],input=z,capture_output=True)
    A,B=raw(d),raw(au); assert not B.stderr,B.stderr; assert A.stdout==B.stdout and len(A.stdout)==1382400,name
    recs.append((name,au)); print(name,len(au),'QP',26+iqp+dqp)
open(out+'/notes.bin','wb').write(b'AVNO'+struct.pack('<I',len(recs))+b''.join(n.encode().ljust(12,b'\0')+struct.pack('<I',len(a))+a for n,a in recs))
