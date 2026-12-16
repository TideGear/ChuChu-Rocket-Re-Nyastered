"""Render a dump written by boot_web.mjs with the same ta_render.py as shots.py.
usage: py -3 tools/recomp/web/render.py <build dir>/dump <out.png>"""
import os, sys
import numpy as np
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, '..'))
import ta_render

d = sys.argv[1]
ta = open(os.path.join(d, 'f.ta'), 'rb').read(); vram = open(os.path.join(d, 'vram.bin'), 'rb').read()
pal = np.frombuffer(open(os.path.join(d, 'pal.bin'), 'rb').read(), dtype=np.uint32)
pm = int(open(os.path.join(d, 'pm.txt')).read())
Image.fromarray(ta_render.render(ta, vram, pal, pm)).save(sys.argv[2])
print('ok', sys.argv[2])
