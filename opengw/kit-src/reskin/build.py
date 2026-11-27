#!/usr/bin/env python3
"""Builds the kit's reskin pack: opengw/kit/gmod/kit-reskin.zip.

    python3 opengw/kit-src/reskin/build.py            # writes the zip, and preview/*.png beside this file
    python3 opengw/kit-src/reskin/build.py --check D  # also compares each texture's size with the client's own, from a texture dump folder D

Every texture here is drawn from nothing by the code below (draw.py): no pixel comes from a game file. What is kept from the client's
own texture is only what the client's layout needs: the size, where the edges sit, and which parts are see-through. The name of each
file is the one gMod looks for: GW.EXE_0x<CRC32 of the client's texture>.dds.
"""
import os, sys, zipfile
import numpy as np
from draw import *

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'kit', 'gmod', 'kit-reskin.zip')

# ---- the look, in one place ---------------------------------------------------------------------------------------------------------
BODY_A = 0.88                      # how solid a window's ground is (the client's own is 0.83)
RULE2_A = 0.30                     # the half-strength second rule
WASH = NIGHT_HI * 0.75 + GROUND * 0.25
def night(c, depth=22):
    """The window ground: near-black, a violet-night wash fading down from the top edge over `depth` px."""
    return vgrad(c, WASH, GROUND, 0, depth)

def plate(c, x0, y0, x1, y1, colour, alpha, r=2.0, rule=GOLD, rule_a=1.0, second=RULE2_A, shadow=0.45):
    """A ruled plate: soft 2 px shade outside, the fill, a 1 px rule on its edge, a half-strength rule 3 px inside."""
    d = box(c, x0, y0, x1, y1, r)
    if shadow: c.paint(np.clip(1 - d / 2.5, 0, 1) * (d > -1), PLATE, shadow)
    c.px[..., 3] = np.where(d < 0.5, c.px[..., 3] * (1 - fill(d)), c.px[..., 3])   # the fill replaces the shade under it
    c.paint(fill(d), colour, alpha)
    if rule is not None: c.paint(line(d, 0.5) * fill(d - 0.5), rule, rule_a)
    if second: c.paint(line(d, 3.5), rule if rule is not None else GOLD, second)
    return d

TEX = {}
def tex(crc, w, h, what):
    def reg(fn): TEX[crc] = (w, h, what, fn); return fn
    return reg

# ---- window chrome -------------------------------------------------------------------------------------------------------------------
@tex('D84CFDA9', 128, 128, 'window body, open at the top (the title bar sits there), a size grip bottom right')
def body_grip(c):
    plate(c, 9, -12, 119, 118, night(c), BODY_A)
    for gx, gy in ((112.5, 112.5), (112.5, 108.5), (108.5, 112.5)):   # the grip: three small gold lozenges in the corner
        c.paint(fill(diamond(c, gx, gy, 1.3)), GOLD, 0.95)

@tex('68342D82', 128, 128, 'window body, open at the top, no grip')
def body(c):
    plate(c, 9, -12, 119, 118, night(c), BODY_A)

@tex('A45D8891', 128, 128, 'four-sided frame (the dialog box, the party list)')
def frame(c):
    plate(c, 9, 5, 119, 118, night(c, 30), BODY_A)

@tex('3F251691', 128, 128, 'four-sided frame of the pop-up menu (the stock one has a ring at its foot for the Menu button: left out)')
def menu(c):
    plate(c, 0, 0, 124, 111, night(c, 30), 0.93, shadow=0)

@tex('F820FC56', 128, 32, 'title bar: a black head plate, drawn in from the ends so it sits flush on the body below')
def title(c):
    plate(c, 9, 11, 119, 40, PLATE, 0.95, second=0)
    c.paint((np.abs(c.y - 31.5) <= 0.5) * (c.x > 9) * (c.x < 119), GOLD, 1.0)   # the rule under the head

# ---- frames inside a window --------------------------------------------------------------------------------------------------------------
@tex('36C424D1', 32, 32, 'hollow frame round a list (quest list, trainer list): one quiet rule')
def list_frame(c):
    d = box(c, 1, 1, 31, 31, 2)
    c.paint(line(d, 0.5) * fill(d - 0.5), GOLD_LO, 0.9)

@tex('DE624C8E', 32, 32, 'frame of a tab page: a rule across the top, the sides fading out downward')
def tab_page(c):
    d = box(c, 1, 1, 31, 60, 2)
    fade = np.where(c.y < 3, 1.0, np.clip(1 - (c.y - 3) / 26.0, 0, 1))
    c.paint(line(d, 0.5) * fill(d - 0.5) * fade, GOLD_LO, 0.9)

@tex('9F932B27', 32, 32, 'tab, not chosen')
def tab_idle(c):
    d = box(c, 4, 6, 28, 60, 2)
    fade = np.clip((31.5 - c.y) / 7.0, 0, 1)
    c.paint(fill(d) * fade, PLATE, 0.6)
    c.paint(line(d, 0.5) * fill(d - 0.5) * fade, GOLD_LO, 0.75)

@tex('A8456DB9', 32, 32, 'tab, chosen')
def tab_chosen(c):
    d = box(c, 4, 1, 28, 60, 2)
    c.paint(fill(d), vgrad(c, NIGHT_HI * 1.5, NIGHT_LO, 1, 32), 0.95)
    c.paint(line(d, 0.5) * fill(d - 0.5), GOLD, 1.0)

# ---- the small buttons on a window's title bar ---------------------------------------------------------------------------------------
def glyph_x(c, cx, cy, col, a=1.0):
    s = np.minimum(seg(c, cx - 2.5, cy - 2.5, cx + 2.5, cy + 2.5), seg(c, cx - 2.5, cy + 2.5, cx + 2.5, cy - 2.5))
    c.paint(stroke(s, 1.3), col, a)
def glyph_pin(c, cx, cy, col, down, a=1.0):
    """A map pin: a lozenge head on a stem. down: stuck in, upright (the window stays put); else leaning."""
    if down: head, stem = diamond(c, cx, cy - 1.5, 2.6), seg(c, cx, cy + 1, cx, cy + 4.5)
    else: head, stem = diamond(c, cx + 1.5, cy - 1.5, 2.6), seg(c, cx - 0.5, cy + 0.5, cx - 3.5, cy + 3.5)
    c.paint(stroke(stem, 1.0), col, a)
    c.paint(fill(head), col, a)
    if not down: c.paint(fill(diamond(c, cx + 1.5, cy - 1.5, 1.2)), PLATE, 1.0)   # hollow head: not pinned

@tex('5D9E8C9C', 128, 16, 'window buttons, 14 px cells at a 16 px pitch: close (idle, hover, pressed), pin (idle, hover), pinned (idle, hover)')
def win_buttons(c):
    cells = [('x', 0), ('x', 1), ('x', 2), ('pin', 0), ('pin', 1), ('pinned', 0), ('pinned', 1)]
    for i, (kind, state) in enumerate(cells):
        x0 = 16 * i
        ground = [PLATE, NIGHT_HI, GOLD_LO * 0.5][state]; rule = [GOLD_LO, GOLD, GOLD][state]; ink = [CREAM_LO, GOLD_HI, CREAM][state]
        plate(c, x0, 0, x0 + 14, 14, ground, 1.0, r=1.5, rule=rule, second=0, shadow=0)
        if kind == 'x': glyph_x(c, x0 + 7, 7, ink)
        else: glyph_pin(c, x0 + 7, 7, ink, kind == 'pinned')

# ---- dialog buttons -------------------------------------------------------------------------------------------------------------------
@tex('460798DC', 32, 32, 'dialog button plate (idle): a ruled, faintly darker cell')
def dialog_button(c):
    plate(c, 1, 1, 31, 31, PLATE, 0.28, r=2, rule=GOLD_LO, rule_a=0.9, second=0, shadow=0)

# ---- slots, bars, buttons --------------------------------------------------------------------------------------------------------------
@tex('1B9D6483', 64, 64, 'an empty skill slot on the bar')
def skill_slot(c):
    plate(c, 4, 4, 60, 60, PLATE, 0.62, r=2, rule=GOLD_LO, rule_a=0.9, second=0, shadow=0)

@tex('540759B0', 64, 64, 'the plate the skill bar sits on')
def skill_bar(c):
    plate(c, 5, 1, 59, 61, PLATE, 0.88, r=2, second=0, shadow=0.4)

@tex('DD995623', 32, 32, 'the frame round a bar (health, energy, experience): hollow, thick ends')
def bar_frame(c):
    d = box(c, 1, 1, 31, 31, 2); hole = box(c, 7, 3, 25, 29, 0)
    ring = fill(d) * (1 - fill(hole))
    c.paint(ring, PLATE, 0.92)
    c.paint(line(d, 0.5) * fill(d - 0.5), GOLD, 1.0)

@tex('2E05F0E0', 128, 128, 'item slot, four states in 64 px quadrants: empty, under the pointer, greyed, refused')
def item_slot(c):
    states = [(0, 0, PLATE, GOLD_LO, 1.0), (64, 0, NIGHT_HI * 1.6, GOLD, 1.0), (0, 64, PLATE, GOLD_LO, 0.4), (64, 64, WINE * 0.6, rgb('b0505c'), 1.0)]
    for qx, qy, ground, rule, ra in states:
        m = (c.x >= qx) & (c.x < qx + 64) & (c.y >= qy) & (c.y < qy + 64)
        sub = Canvas(c.w, c.h)
        d = box(sub, qx + 2, qy + 26, qx + 50, qy + 63, 2)
        rise = np.clip((sub.y - (qy + 26)) / 37.0, 0, 1)            # a tray: clear at the top, solid at the foot, as the client's own
        sub.paint(fill(d) * (0.22 + 0.55 * rise), ground, 1.0)
        sub.paint(line(d, 0.5) * fill(d - 0.5) * np.clip(0.45 + 1.2 * rise, 0, 1), rule, ra)
        c.px[m] = sub.px[m]

def push_button(c, y0, y1, ground, a, rule, ra):
    plate(c, 3, y0, 29, y1, ground, a, r=2, rule=rule, rule_a=ra, second=0, shadow=0.3)
@tex('D5B137F3', 32, 32, 'push button, idle')
def button_idle(c): push_button(c, 2, 29, PLATE, 0.92, GOLD, 0.9)
@tex('E730F7C3', 32, 32, 'push button, the lower kind (Goodbye, Abandon)')
def button_low(c): push_button(c, 4, 25, PLATE, 0.92, GOLD, 0.9)
# The greyed push button (D7AE3331 in a dump) is left out: gMod does not swap it (takes rsp1, rsv1), so a greyed button stays stock.

# ---- dialog button icons: only with --icons-from -------------------------------------------------------------------------------------------
# The accept and decline marks live in one sheet with two dozen other marks this pack does not redraw. A pack must carry the whole
# sheet, so the default zip leaves it alone. --icons-from <texture dump dir> takes the sheet from your own dump, clears the four
# cells and draws ours: a zip for your own machine, not for the repository (it then holds the client's other marks).
ICONS = ('3CC0F8B7', 256, 128)
def draw_icons(c):
    for i in range(4):
        m = (c.x >= 32 * i) & (c.x < 32 * i + 32) & (c.y < 32); c.px[m] = 0
        cx, cy, hot = 32 * i + 15.5, 13.0, i % 2 == 1
        sub = Canvas(c.w, c.h)
        if i < 2:   # accept: a tick
            s_ = np.minimum(seg(sub, cx - 8, cy + 1, cx - 3, cy + 6.5), seg(sub, cx - 3, cy + 6.5, cx + 8.5, cy - 7))
            sub.paint(stroke(s_ - 0.0, 3.6), PLATE, 0.55); sub.paint(stroke(s_, 2.2), GOLD_HI if hot else GOLD, 1.0)
        else:       # decline: a ring and a bar
            ring = np.abs(circle(sub, cx, cy, 8.5)); bar = seg(sub, cx - 6, cy - 6, cx + 6, cy + 6)
            s_ = np.minimum(ring, bar)
            sub.paint(stroke(s_, 3.4), PLATE, 0.55); sub.paint(stroke(s_, 1.9), rgb('d0707a') if hot else rgb('b0505c'), 1.0)
        c.px[m] = sub.px[m]

# ---- build ----------------------------------------------------------------------------------------------------------------------------
def main():
    check = sys.argv[sys.argv.index('--check') + 1] if '--check' in sys.argv else None
    only = None
    if '--only' in sys.argv: only = set(sys.argv[sys.argv.index('--only') + 1].split(','))
    skip = set(sys.argv[sys.argv.index('--skip') + 1].split(',')) if '--skip' in sys.argv else set()
    out = sys.argv[sys.argv.index('--out') + 1] if '--out' in sys.argv else OUT
    os.makedirs(os.path.join(HERE, 'preview'), exist_ok=True); os.makedirs(os.path.dirname(out), exist_ok=True)
    for f in os.listdir(os.path.join(HERE, 'preview')):   # a preview of a texture no longer in the pack goes
        if f[:8] not in TEX and f.endswith('.png') and not f.startswith('icons-'): os.remove(os.path.join(HERE, 'preview', f))
    tmp = os.path.join(HERE, 'preview', '_dds'); os.makedirs(tmp, exist_ok=True); names = []
    for crc, (w, h, what, fn) in sorted(TEX.items()):
        if (only and crc not in only) or crc in skip: continue
        c = Canvas(w, h); fn(c)
        name = 'GW.EXE_0x%s.dds' % crc
        write_dds(os.path.join(tmp, name), c); c.image().save(os.path.join(HERE, 'preview', '%s_%dx%d.png' % (crc, w, h))); names.append(name)
        if check:
            import glob
            hit = glob.glob(os.path.join(check, crc + '_*.dds')) + glob.glob(os.path.join(check, crc + '_*.png'))
            want = os.path.basename(hit[0]).split('_')[1].split('.')[0] if hit else None
            print('%s %dx%d %s' % (crc, w, h, 'size ok' if want == '%dx%d' % (w, h) else 'NOT IN THE DUMP' if not want else 'SIZE DIFFERS: the client has ' + want))
    if '--icons-from' in sys.argv:
        import glob
        from PIL import Image
        src = glob.glob(os.path.join(sys.argv[sys.argv.index('--icons-from') + 1], ICONS[0] + '_*'))
        assert src, 'no %s in that dump' % ICONS[0]
        c = Canvas(ICONS[1], ICONS[2]); c.px[:] = np.asarray(Image.open(src[0]).convert('RGBA'), float) / 255; draw_icons(c)
        name = 'GW.EXE_0x%s.dds' % ICONS[0]; write_dds(os.path.join(tmp, name), c); names.append(name)
        c.image().crop((0, 0, 128, 32)).save(os.path.join(HERE, 'preview', 'icons-our-four-cells.png'))
        print('with the dialog icon sheet from your dump: a zip for this machine only')
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
        for n in names:
            info = zipfile.ZipInfo(n, (2026, 12, 2, 0, 0, 0)); info.compress_type = zipfile.ZIP_DEFLATED   # a fixed date: the same sources give the same zip
            z.writestr(info, open(os.path.join(tmp, n), 'rb').read())
            os.remove(os.path.join(tmp, n))
    os.rmdir(tmp)
    print('%d textures -> %s' % (len(names), os.path.normpath(out)))

if __name__ == '__main__': main()
