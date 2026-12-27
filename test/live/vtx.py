#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# stands in for kooka-rx: a VTX that behaves as ours did.  MHZ GAIN PIPE SECONDS STOP
import sys,time,struct,os,signal
if sys.argv[1]=='stock': print('stock'); sys.exit(0)
stop=False
def h(*a):
    global stop; stop=True
signal.signal(signal.SIGTERM,h)
def rd(f):
    d=open(f,'rb').read(); fr=[];i=0
    while i+16<=len(d):
        n,=struct.unpack('<H',d[i+8:i+10]); L=16+(n+1)//2*3; fr.append(d[i:i+L]); i+=L
    return fr
W=os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/'; S={'n':rd(os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/n.iqp')[:600],'v':rd(os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/v.iqp')[:1200],'b':rd(os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/b.iqp')}
S['a']=rd(W+'a.iqp')[:3000] if os.path.exists(W+'a.iqp') else S['v']      # a VTX in bind mode, which says its ID
o=open(sys.argv[3],'wb',buffering=0); print('kooka-rx: receiving',file=sys.stderr,flush=True); 

# VTX=bound: belongs to these goggles, answers sets 5, 6, 4, 3. VTX=bind: in bind mode from second PRESS on: answers set 1, takes over with set 2, is away for 4 s, then answers 3 and 4. GONE=a-b: switched off meanwhile (seconds).
MODE=os.environ.get('VTX','bound'); PRESS=float(os.environ.get('PRESS','15')); stuck=[float(x) for x in os.environ.get('STUCK','9999-9999').split('-')]; gone=[float(x) for x in os.environ.get('GONE','9999-9999').split('-')]; NOTE=open(os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/vtx.log','w',buffering=1)
def now():
    try: a,b=open(os.environ.get('KOOKA_WORK','/tmp/kooka-work')+'/now').read().split(); return int(a),time.time()-float(b)
    except Exception: return 0,99
t0=time.time(); t=0; r=0; state='bound' if MODE=='bound' else 'waiting'; link=0; since=0; away=0; idx=dict(n=0,v=0,b=0,a=0); last=None; hist=[]
try:
    while not stop:
        if os.path.exists(sys.argv[5]): stop=True
        T=time.time(); at=T-t0; s,old=now(); s=(s-1)%6+1 if s else 0; on=old<.8; k='n'
        if s!=(hist[-1] if hist else None) and on: hist.append(s); NOTE.write('%.1f calls of set %d\n'%(at,s))
        if state=='waiting' and MODE=='bind' and at>PRESS: state='pairing'
        if gone[0]<at<gone[1]: link=0; since=0
        elif state=='pairing':
            if on and s==1: k='a'
            if on and s==2: state='restarting'; away=T+4
        elif state=='restarting' and T>away: state='bound'
        elif state=='bound':
            if on and s in (3,4,5,6): since=since or T
            else: since=0
            if since and T-since>1: k='b' if s in (4,6) and not stuck[0]<at<stuck[1] else 'v'
        if (state,k)!=last: NOTE.write('%.1f %s sends %s\n'%(at,state,k)); last=(state,k)
        w=t0+t-T
        if w>0: time.sleep(w)
        for _ in range(8):
            x=S[k][idx[k]%len(S[k])]; idx[k]+=1; n,=struct.unpack('<H',x[8:10]); t+=n/27e6; o.write(x[:12]+b'\0\0\0\0'+x[16:])
except BrokenPipeError: print('kooka-rx: the reader is gone',file=sys.stderr)
time.sleep(1); print('radio: back to normal',file=sys.stderr,flush=True); sys.exit(r)
