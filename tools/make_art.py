#!/usr/bin/env python3
"""make_art.py -- the app's icon and LiveArea pictures: original art (a small floating island of blocks at dusk), nothing from the
game. Writes sce_sys/icon0.png, livearea bg.png and startup.png (8-bit palette, as the Vita wants) and template.xml."""
import math, os, random, sys
import cairocffi as cairo
from PIL import Image
root = sys.argv[1] if len(sys.argv) > 1 else '.'

def sky(c, w, h):
    g = cairo.LinearGradient(0, 0, 0, h)
    for at, col in ((0, (0.09, 0.10, 0.28)), (0.55, (0.55, 0.28, 0.48)), (1, (0.98, 0.62, 0.36))): g.add_color_stop_rgb(at, *col)
    c.set_source(g); c.paint()
    rnd = random.Random(4)
    for _ in range(int(w * h / 5200) + 8):
        c.set_source_rgba(1, 1, 1, rnd.uniform(0.3, 0.9)); c.arc(rnd.uniform(0, w), rnd.uniform(0, h * 0.45), rnd.uniform(0.5, 1.4), 0, 7); c.fill()

def cube(c, ox, oy, s, x, y, z, col):
    """One block of an isometric grid; col is the top's colour."""
    a, b = s * 0.866, s * 0.5
    X, Y = ox + (x - y) * a, oy + (x + y) * b - z * s
    shade = lambda k: tuple(min(1, v * k) for v in col)
    for pts, k in (([(0, 0), (a, b), (0, 2 * b), (-a, b)], 1.0), ([(-a, b), (0, 2 * b), (0, 2 * b + s), (-a, b + s)], 0.72), ([(a, b), (0, 2 * b), (0, 2 * b + s), (a, b + s)], 0.52)):
        c.move_to(X + pts[0][0], Y + pts[0][1])
        for p in pts[1:]: c.line_to(X + p[0], Y + p[1])
        c.close_path(); c.set_source_rgb(*shade(k)); c.fill_preserve(); c.set_line_width(max(0.6, s * 0.03)); c.stroke()

GRASS, DIRT, STONE, WOOD, LEAF, LAMP = (0.45, 0.80, 0.35), (0.62, 0.42, 0.27), (0.56, 0.58, 0.66), (0.50, 0.33, 0.20), (0.25, 0.62, 0.36), (1.0, 0.86, 0.42)
def island(c, cx, cy, s):
    blocks = {}
    for x in range(4):
        for y in range(4): blocks[x, y, 0] = GRASS; blocks[x, y, -1] = DIRT
    for x in range(1, 3):
        for y in range(1, 4): blocks[x, y, -2] = STONE
    blocks[3, 3, -2] = STONE; blocks[2, 2, -3] = STONE
    blocks[3, 0, 1] = STONE; blocks[3, 0, 2] = LAMP
    blocks[0, 2, 1] = blocks[0, 2, 2] = WOOD
    for x, y, z in ((0, 2, 3), (1, 2, 3), (0, 1, 3), (0, 3, 3), (0, 2, 4)): blocks[x, y, z] = LEAF
    for (x, y, z), col in sorted(blocks.items(), key=lambda b: (b[0][2], b[0][0] + b[0][1])): cube(c, cx, cy, s, x, y, z, col)

def picture(w, h, s, cx, cy, title=None, size=0):
    surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h); c = cairo.Context(surf)
    sky(c, w, h); island(c, cx, cy, s)
    if title:
        c.select_font_face('DejaVu Sans', cairo.FONT_SLANT_NORMAL, cairo.FONT_WEIGHT_BOLD); c.set_font_size(size)
        e = c.text_extents(title); x, y = (w - e[2]) / 2 - e[0], h * 0.93
        c.set_source_rgba(0.05, 0.03, 0.15, 0.65); c.move_to(x + 2, y + 3); c.show_text(title)
        c.set_source_rgb(1, 0.96, 0.86); c.move_to(x, y); c.show_text(title)
    return Image.frombuffer('RGBA', (w, h), bytes(surf.get_data()), 'raw', 'BGRA', 0, 1)

def save(img, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    img.convert('RGB').quantize(colors=256, method=Image.Quantize.MEDIANCUT).save(path)
L = f'{root}/sce_sys/livearea/contents'
save(picture(128, 128, 14, 64, 52), f'{root}/sce_sys/icon0.png')
save(picture(840, 500, 38, 420, 176, 'Blockheads Vita', 44), f'{L}/bg.png')
save(picture(280, 158, 11, 140, 52, 'Blockheads Vita', 20), f'{L}/startup.png')
open(f'{L}/template.xml', 'w').write('''<?xml version="1.0" encoding="utf-8"?>
<livearea style="a1" format-ver="01.00" content-rev="1">
  <livearea-background>
    <image>bg.png</image>
  </livearea-background>
  <gate>
    <startup-image>startup.png</startup-image>
  </gate>
</livearea>
''')
