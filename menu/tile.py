# SPDX-License-Identifier: AGPL-3.0-or-later
# The row's picture: the bird (docs/kookaburra-mark.svg). NC01: width, height, RGBA; 200x120 at most.   python3 tile.py OUT [PREVIEW]; python3 tile.py OUT icon: 104x104, for the lists of mods.
import cairocffi as c, struct, math, sys
icon=sys.argv[2:]==['icon']; w,h=(104,104) if icon else (168,104); s=c.ImageSurface(c.FORMAT_ARGB32,w,h); x=c.Context(s); x.set_line_cap(c.LINE_CAP_ROUND)
import cairosvg, io, os
m=c.ImageSurface.create_from_png(io.BytesIO(cairosvg.svg2png(url=os.path.join(os.path.dirname(os.path.abspath(__file__)),'../docs/kookaburra-mark.svg'),output_width=100)))
x.set_source_surface(m,2 if icon else 34,2); x.paint()
s.flush(); d=bytes(s.get_data()); p=s.get_stride(); o=bytearray(b'NC01'+struct.pack('<II',w,h))
for y in range(h):
    for X in range(w):
        b,g,r,a=d[y*p+4*X:y*p+4*X+4]; o+=bytes([min(255,v*255//a) if a else 0 for v in (r,g,b)]+[a])
open(sys.argv[1],'wb').write(o)
if len(sys.argv)>2 and not icon:
    k=c.ImageSurface(c.FORMAT_ARGB32,200,120); y=c.Context(k); y.set_source_rgb(.13,.14,.16); y.paint(); y.set_source_surface(s,16,8); y.paint(); k.write_to_png(sys.argv[2])
