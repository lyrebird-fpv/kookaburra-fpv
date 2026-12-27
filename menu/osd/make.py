# SPDX-License-Identifier: AGPL-3.0-or-later
# The letters of the signal readout (wide.c), drawn once here: white with a black edge. One byte a pixel: 0 is see-through, anything else is the brightness (16 black, 235 white).
# Usage: python3 make.py > ../osd.h
import cairocffi as c, numpy as np
CH=' 0123456789-.:%?<>dmWABCDEFGHIJKLMNOPQRSTUVXYZ'; H=46; BASE=36; SIZE=32
print('/* Made by osd/make.py from DejaVu Sans Bold */\n#define OSD_H %d\nstatic const char OSD_CH[] = "%s";'%(H,CH))
W=[];D=[]
for ch in CH:
    s=c.ImageSurface(c.FORMAT_A8,8,8); x=c.Context(s); x.select_font_face('DejaVu Sans',c.FONT_SLANT_NORMAL,c.FONT_WEIGHT_BOLD); x.set_font_size(SIZE); a=x.text_extents('0' if ch.isdigit() else ch)[4]; w=(int(a+.5)+1)//2*2   # digits all as wide: nothing jumps
    def lay(edge):
        s=c.ImageSurface(c.FORMAT_A8,w+16,H); x=c.Context(s); x.select_font_face('DejaVu Sans',c.FONT_SLANT_NORMAL,c.FONT_WEIGHT_BOLD); x.set_font_size(SIZE); x.move_to(8,BASE); x.text_path(ch); x.set_line_join(c.LINE_JOIN_ROUND)
        if edge: x.set_line_width(7); x.stroke_preserve()
        x.fill(); s.flush(); return np.frombuffer(s.get_data(),np.uint8).reshape(H,s.get_stride())[:,:w+16].astype(int)
    e,t=lay(1),lay(0); W.append(w); D.append(np.where(e>110,16+t*219//255,0).astype(np.uint8))
print('static const uint8_t OSD_W[] = {%s};      /* how far to the next one; each picture is 16 wider, 8 to each side */'%','.join(map(str,W)))
print('static const uint8_t OSD_D[] = {'); 
for d in D: print(','.join(map(str,d.ravel()))+',')
print('};')
