# SPDX-License-Identifier: GPL-2.0-only
# plays a VTX for the caller: writes the link file.   heard.py DIR "from-to,from-to" (s after start)
import sys,time,glob,os
r=[tuple(map(float,x.split('-'))) for x in sys.argv[2].split(',')]; t0=time.time()
while time.time()-t0<90:
    t=time.time()-t0
    if any(a<=t<b for a,b in r):
        for d in glob.glob(sys.argv[1]):
            open(d+'/link.n','w').write('%d\n'%(time.monotonic()*1000)); os.replace(d+'/link.n',d+'/link')
    time.sleep(.05)
