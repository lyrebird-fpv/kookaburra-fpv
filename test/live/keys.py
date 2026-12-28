# SPDX-License-Identifier: GPL-2.0-only
# plays the full-screen add-on and a thumb: counts pictures in the readout's page, presses keys, prints what the menu shows.   keys.py PAGE FIFO "SECONDS:keys ..."   o press, u d l r
import sys,time,struct,os
page,fifo,plan=sys.argv[1:4]; C=dict(o=28,u=108,d=103,l=106,r=105); t0=time.time(); todo=sorted((float(a),k) for a,k in (x.split(':') for x in plan.split())); was=None; end=todo[-1][0]+14
while time.time()-t0<end:
    time.sleep(.05)
    try: f=open(page,'r+b')
    except OSError: continue
    b=f.read(12)
    if len(b)<12: continue
    f.seek(8); f.write(struct.pack('<I',struct.unpack('<I',b[8:])[0]+1)); f.flush(); f.seek(12); L=[]
    for i in range(14): d=f.read(56); L.append((d[0],d[4:].split(b'\0')[0].decode()))
    m=[('* ' if c==1 else '! ' if c==2 else '  ')+t for c,t in L[3:] if t]; f.close()
    if m!=was: was=m; print('%.1f'%(time.time()-t0),' | '.join(m),flush=True)
    while todo and time.time()-t0>todo[0][0]:
        for k in todo.pop(0)[1]:
            with open(fifo,'wb') as q: q.write(struct.pack('<qqHHi',0,0,1,C[k],1)+struct.pack('<qqHHi',0,0,1,C[k],0))
            time.sleep(.12)
