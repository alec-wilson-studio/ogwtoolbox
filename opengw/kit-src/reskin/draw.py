# Drawing helpers for the reskin pack: float RGBA canvases, shapes as signed distances (so a 1 px hairline is a true 1 px), and a DDS writer.
# Nothing here reads a game file. Colours are the kit's (the video kit's BRIEF.md, Kit.h).
import struct
import numpy as np

def rgb(h): h = h.lstrip('#'); return np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)], float) / 255
GOLD, GOLD_HI, GOLD_LO = rgb('c9a24d'), rgb('e6c877'), rgb('7d6430')
CREAM, CREAM_LO = rgb('e9e2cf'), rgb('cfc6ae')
GROUND, PLATE, NIGHT_HI, NIGHT_LO = rgb('0a0809'), rgb('040304'), rgb('1a1124'), rgb('100b15')
WINE, GREEN, FROST = rgb('7d2632'), rgb('4f8a4a'), rgb('9fb6c9')

class Canvas:
    """RGBA floats 0..1, straight alpha. (x, y) are pixel centres: pixel i covers i .. i+1."""
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.px = np.zeros((h, w, 4))
        self.y, self.x = np.mgrid[0:h, 0:w] + 0.5
    def paint(self, cover, colour, alpha=1.0):
        """Source-over: colour (rgb, or an (h, w, 3) field) at cover * alpha."""
        a = np.clip(cover, 0, 1) * alpha
        col = np.broadcast_to(np.asarray(colour, float), (self.h, self.w, 3))
        out_a = a + self.px[..., 3] * (1 - a)
        safe = np.where(out_a > 0, out_a, 1)
        self.px[..., :3] = (col * a[..., None] + self.px[..., :3] * (self.px[..., 3] * (1 - a))[..., None]) / safe[..., None]
        self.px[..., 3] = out_a
    def tint(self, cover, colour, alpha=1.0):
        """Colour only where there is already something: the alpha plane is left alone."""
        a = (np.clip(cover, 0, 1) * alpha)[..., None]
        self.px[..., :3] = np.asarray(colour, float) * a + self.px[..., :3] * (1 - a)
    def set_alpha(self, cover, alpha):
        """Alpha plane set to alpha where cover is 1 (blended at the edges)."""
        c = np.clip(cover, 0, 1); self.px[..., 3] = self.px[..., 3] * (1 - c) + alpha * c
    def bytes_bgra(self):
        q = np.clip(np.rint(self.px * 255), 0, 255).astype(np.uint8)
        return q[..., [2, 1, 0, 3]].tobytes()
    def image(self):
        from PIL import Image
        return Image.fromarray(np.clip(np.rint(self.px * 255), 0, 255).astype(np.uint8), 'RGBA')

def box(c, x0, y0, x1, y1, r=0.0):
    """Signed distance to the rounded box x0..x1, y0..y1 (negative inside)."""
    cx, cy, hx, hy = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2
    qx, qy = np.abs(c.x - cx) - hx + r, np.abs(c.y - cy) - hy + r
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r
def circle(c, cx, cy, r): return np.hypot(c.x - cx, c.y - cy) - r
def seg(c, ax, ay, bx, by):
    """Distance to the segment a-b."""
    px, py, dx, dy = c.x - ax, c.y - ay, bx - ax, by - ay
    t = np.clip((px * dx + py * dy) / (dx * dx + dy * dy), 0, 1)
    return np.hypot(px - t * dx, py - t * dy)
def diamond(c, cx, cy, r): return np.abs(c.x - cx) + np.abs(c.y - cy) - r
def fill(d): return np.clip(0.5 - d, 0, 1)                      # inside the shape, antialiased
def line(d, at=0.0, w=1.0): return np.clip(w / 2 + 0.5 - np.abs(d + at), 0, 1)   # a rule w px wide, `at` px inside the edge
def stroke(d, w=1.0): return np.clip(w / 2 + 0.5 - d, 0, 1)     # for seg(): a stroke w px wide
def vgrad(c, top, bottom, y0=None, y1=None):
    y0 = 0 if y0 is None else y0; y1 = c.h if y1 is None else y1
    t = np.clip((c.y - y0) / max(y1 - y0, 1e-6), 0, 1)[..., None]
    return np.asarray(top, float) * (1 - t) + np.asarray(bottom, float) * t

def write_dds(path, c):
    """Uncompressed 32-bit A8R8G8B8, one level: what the client's own interface textures are."""
    hdr = struct.pack('<4s7I44x', b'DDS ', 124, 0x100F, c.h, c.w, c.w * 4, 0, 0)
    hdr += struct.pack('<2I4s5I', 32, 0x41, b'\0\0\0\0', 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000)
    hdr += struct.pack('<5I', 0x1000, 0, 0, 0, 0)
    assert len(hdr) == 128
    with open(path, 'wb') as f: f.write(hdr + c.bytes_bgra())
