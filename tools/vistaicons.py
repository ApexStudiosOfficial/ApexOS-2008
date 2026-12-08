"""vistaicons.py - ApexOS 2008's icons, drawn in the manner of Windows Vista's (its own drawings, not Vista's):
richer, more lifelike objects in a gentle three-quarter view, glossy where they're glass or plastic, lit from
above, with soft edges (no dark outlines), a bright rim of light along the top and a long, soft shadow.

The most-seen icons are drawn afresh here: the computer (a widescreen monitor), folders (tilted, with paper
inside), documents, the drives, the Garbage Bin (clear glass), the network, the browser, users, the shield,
media, mail, printers and the message box's four. The rest are xpicons.py's drawings, re-finished the Vista
way (softer edges, a gloss and a deeper shadow). The names are xpicons.py's, so the sets line up one for one.
"""
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
import xpicons
from xpicons import WHITE, mix, light

INK = (40, 50, 70)


def soft(c, t=0.28):
    """a Vista edge: only a little darker than the colour it edges"""
    return mix(c, (30, 40, 60), t)


class Pen(xpicons.Pen):
    """xpicons' pen, with soft edges"""

    def poly(self, pts, c0, c1=None, edge='auto', angle=90, alpha=255):
        super().poly(pts, c0, c1, soft(c1 or c0) if edge == 'auto' else edge, angle, alpha)

    def rrect(self, x0, y0, x1, y1, r, c0, c1=None, edge='auto', angle=90, alpha=255):
        super().rrect(x0, y0, x1, y1, r, c0, c1, soft(c1 or c0) if edge == 'auto' else edge, angle, alpha)

    def ellipse(self, x0, y0, x1, y1, c0, c1=None, edge='auto', angle=90, alpha=255):
        super().ellipse(x0, y0, x1, y1, c0, c1, soft(c1 or c0) if edge == 'auto' else edge, angle, alpha)

    def gloss(self, x0, y0, x1, y1, r=2, alpha=150):
        """glass: a bright band over the top half, fading downwards"""
        u = self.u
        m = Image.new('L', (self.N, self.N), 0)
        ImageDraw.Draw(m).rounded_rectangle([x0 * u, y0 * u, x1 * u, (y0 + (y1 - y0) * 0.48) * u], r * u, fill=255)
        self._fill(m, WHITE, mix(WHITE, (200, 220, 255), 0.4), 90, alpha)

    def glow(self, cx, cy, r, color, alpha=160):
        N, u = self.N, self.u
        y, x = np.mgrid[0:N, 0:N].astype(np.float32)
        d = np.sqrt((x - cx * u) ** 2 + (y - cy * u) ** 2) / (r * u)
        a = np.clip(1 - d, 0, 1) ** 2 * alpha
        layer = np.zeros((N, N, 4), np.float32)
        layer[..., :3] = color
        layer[..., 3] = a
        self.im.alpha_composite(Image.fromarray(np.clip(layer, 0, 255).astype(np.uint8), 'RGBA'))


def shadowed(im):
    """Vista's shadow: long and soft, straight down"""
    N = im.size[0]
    a = im.split()[3].filter(ImageFilter.GaussianBlur(N / 48 * 1.8))
    sh = Image.new('RGBA', im.size, (0, 0, 0, 0))
    off = int(round(N / 48 * 1.6))
    sh.paste(Image.new('RGBA', im.size, (10, 20, 40, 255)), (int(off * 0.3), off), a.point(lambda v: int(v * 0.45)))
    sh.alpha_composite(im)
    return sh


def refinish(im):
    """an XP drawing made Vista: a little brighter and richer, with a gloss across the top"""
    N = im.size[0]
    arr = np.asarray(im).astype(np.float32)
    rgb, a = arr[..., :3], arr[..., 3:4]
    lum = rgb.mean(axis=2, keepdims=True)
    rgb = np.clip(lum + (rgb - lum) * 1.18, 0, 255)                       # a little more colour
    y = np.mgrid[0:N, 0:N][0].astype(np.float32)[..., None] / N
    rgb = np.clip(rgb + (1 - np.clip(y * 2.2, 0, 1)) * 34, 0, 255)       # light from above
    return Image.fromarray(np.concatenate([rgb, a], axis=2).astype(np.uint8), 'RGBA')


# ======================================================================== pieces
SCREEN = ((30, 60, 130), (10, 20, 60))
AURORA = ((120, 220, 90), (40, 140, 200))
TAN = ((250, 226, 160), (226, 186, 96))
TAN_BACK = ((232, 196, 120), (196, 152, 70))


def _lcd(p, x0, y0, x1, y1, stand=True, content=None):
    """a widescreen monitor: a black glossy bezel, a deep blue screen with a sweep of light, a silver stand"""
    cx = (x0 + x1) / 2
    if stand:
        p.poly([(cx - 3, y1 - 1), (cx + 3, y1 - 1), (cx + 4.5, y1 + 4), (cx - 4.5, y1 + 4)], (200, 206, 216), (140, 148, 162))
        p.ellipse(cx - 11, y1 + 2.5, cx + 11, y1 + 6.5, (236, 238, 244), (160, 168, 182))
    p.rrect(x0, y0, x1, y1, 2.2, (70, 74, 84), (16, 18, 24))
    sx0, sy0, sx1, sy1 = x0 + 2, y0 + 2, x1 - 2, y1 - 2.6
    p.rect(sx0, sy0, sx1, sy1, SCREEN[0], SCREEN[1], None)
    if content: content(p, sx0, sy0, sx1, sy1)
    else:
        w, h = sx1 - sx0, sy1 - sy0
        p.poly([(sx0, sy0 + h * 0.75), (sx0 + w * 0.5, sy0 + h * 0.45), (sx1, sy0 + h * 0.2), (sx1, sy0 + h * 0.42), (sx0 + w * 0.55, sy0 + h * 0.68), (sx0, sy1)],
               AURORA[0], AURORA[1], None, 0, 200)
    p.gloss(x0 + 0.5, y0 + 0.5, x1 - 0.5, y1, 2, 90)


def _folder(p, front=None, back=None, inside=None):
    """Vista's folder: a manila folder turned a little, its back up, paper peeking out, the front leaning forward"""
    front = front or TAN
    back = back or TAN_BACK
    p.poly([(4, 10), (17, 10), (20, 13.5), (43, 13.5), (43, 37), (4, 37)], back[0], back[1])
    if inside: inside(p)
    else:
        p.poly([(9, 8), (36, 8), (38, 30), (9, 30)], WHITE, (226, 230, 238), (180, 186, 196))
        p.poly([(11, 11), (40, 11.5), (41, 32), (11, 32)], (250, 250, 252), (220, 226, 236), (180, 186, 196))
    p.poly([(7, 19), (46, 19), (42, 41), (3, 41)], front[0], front[1], angle=100)
    p.poly([(7, 19), (46, 19), (45.4, 22), (6.4, 22)], WHITE, WHITE, None, 90, 110)


def _page(p, x, y, w, h, fold=7, lines=6, fill=WHITE, tint=(120, 150, 210)):
    p.poly([(x, y), (x + w - fold, y), (x + w, y + fold), (x + w, y + h), (x, y + h)], fill, mix(fill, (214, 222, 236), 0.9), (170, 180, 198))
    p.poly([(x + w - fold, y), (x + w - fold, y + fold), (x + w, y + fold)], (250, 252, 255), (200, 210, 226), (170, 180, 198))
    for k in range(lines):
        yy = y + fold + 3 + k * 3.2
        if yy > y + h - 3: break
        p.line([(x + 3.5, yy), (x + w - 3.5 - (k % 3) * 3, yy)], tint, 0.8)


def _glossy_disc(p, x0, y0, x1, y1, base, ring=(255, 255, 255)):
    p.ball(x0, y0, x1, y1, base, None)
    p.gloss(x0 + (x1 - x0) * 0.12, y0 + (y1 - y0) * 0.06, x1 - (x1 - x0) * 0.12, y1 - (y1 - y0) * 0.1, (x1 - x0) / 2.6, 150)
    p.arc(x0, y0, x1, y1, 0, 360, soft(base, 0.4), 0.9)


def _person(p, x, y, shirt, hair, sc=1.0, skin=(250, 210, 170)):
    p.rrect(x - 8.5 * sc, y + 7 * sc, x + 8.5 * sc, y + 22 * sc, 7 * sc, light(shirt, 0.3), shirt)
    p.gloss(x - 7 * sc, y + 7.5 * sc, x + 7 * sc, y + 20 * sc, 5 * sc, 70)
    p.ball(x - 6 * sc, y - 5 * sc, x + 6 * sc, y + 7.5 * sc, skin, None)
    p.poly([(x - 6.4 * sc, y), (x - 5.4 * sc, y - 5 * sc), (x, y - 7 * sc), (x + 5.4 * sc, y - 5 * sc), (x + 6.4 * sc, y), (x + 3 * sc, y - 3 * sc), (x - 3 * sc, y - 3 * sc)],
           light(hair, 0.2), hair, None)


# ======================================================================== the icons
def computer(N):
    p = Pen(N)
    _lcd(p, 3, 6, 45, 34)
    return p.im


def folder(N, inside=None):
    p = Pen(N)
    _folder(p, inside=inside)
    return p.im


def _emblem(N, draw, inside=None):
    p = Pen(N)
    _folder(p, inside=inside)
    draw(p)
    return p.im


def f_documents(N):
    return folder(N, lambda p: (_page(p, 10, 3, 22, 27, 6, 6), _page(p, 15, 6, 22, 26, 6, 6)))


def f_desktop(N):
    return _emblem(N, lambda p: _lcd(p, 22, 23, 45, 37, False))


def f_downloads(N):
    def e(p):
        _glossy_disc(p, 27, 25, 45, 43, (60, 170, 60))
        p.poly([(33.5, 28.5), (38.5, 28.5), (38.5, 34), (41.5, 34), (36, 40), (30.5, 34), (33.5, 34)], WHITE, (230, 240, 230), None)
    return _emblem(N, e)


def f_music(N):
    def e(p):
        p.ellipse(25, 33, 33, 40, (90, 140, 230), (30, 70, 180))
        p.ellipse(35, 31, 43, 38, (90, 140, 230), (30, 70, 180))
        p.poly([(31, 36), (33, 36), (33, 23), (43, 21), (43, 34), (41, 34), (41, 25), (33, 27), (33, 37)], (90, 140, 230), (30, 70, 180))
    return _emblem(N, e)


def f_pictures(N):
    def inside(p):
        p.rrect(9, 6, 39, 30, 1, WHITE, (230, 234, 240), (170, 176, 190))
        p.rect(11, 8, 37, 27, (110, 180, 250), (220, 240, 255), None)
        p.poly([(11, 27), (19, 17), (26, 24), (30, 20), (37, 27)], (110, 190, 80), (40, 130, 40), None)
        p.ellipse(31, 10, 35, 14, (255, 230, 120), (250, 190, 40), None)
    return folder(N, inside)


def f_videos(N):
    def e(p):
        p.rrect(24, 25, 45, 40, 1.5, (60, 64, 72), (20, 22, 28))
        for k in range(5):
            p.rect(25.5 + k * 4, 26, 27.5 + k * 4, 27.6, (230, 230, 230), None, None)
            p.rect(25.5 + k * 4, 37.4, 27.5 + k * 4, 39, (230, 230, 230), None, None)
        p.rect(26, 29, 43, 36, (90, 160, 240), (30, 80, 180), None)
    return _emblem(N, e)


def f_options(N):
    def e(p):
        xpicons._gear(p, 36, 33, 9, (170, 176, 190))
    return _emblem(N, e)


def document(N, lines=True):
    p = Pen(N)
    _page(p, 9, 3, 30, 40, 9, 9 if lines else 0)
    return p.im


def notepad(N):
    p = Pen(N)
    _page(p, 10, 6, 28, 37, 0, 9, (252, 252, 240), (140, 160, 200))
    p.rrect(9, 3, 39, 9, 1.2, (120, 170, 240), (40, 90, 190))
    for k in range(5):
        p.ellipse(12 + k * 5.5, 1.5, 15 + k * 5.5, 6, (230, 232, 238), (160, 166, 180))
    return p.im


def cmd(N):
    p = Pen(N)
    p.rrect(4, 7, 44, 41, 2, (70, 74, 84), (20, 22, 28))
    p.rect(6, 12, 42, 39, (8, 8, 10), (24, 26, 32), None)
    p.rect(4.6, 7.6, 43.4, 11.5, (110, 150, 220), (40, 80, 170), None)
    p.text(8, 15, 'C:\\', (200, 210, 220), 1.0)
    p.rect(26, 20, 30, 21.2, (200, 210, 220), None, None)
    p.gloss(4.5, 7.5, 43.5, 41, 2, 50)
    return p.im


def hdd(N):
    p = Pen(N)
    p.poly([(3, 24), (14, 15), (45, 15), (45, 27), (35, 36), (3, 36)], (226, 230, 238), (150, 158, 172))
    p.poly([(3, 24), (14, 15), (45, 15), (35, 24)], (250, 252, 255), (210, 216, 226))
    p.rect(5, 27, 32, 33, (110, 116, 128), (70, 74, 84), None)
    p.ellipse(28, 29, 31, 32, (120, 255, 110), (40, 180, 40), None)
    p.glow(29.5, 30.5, 4, (120, 255, 110), 120)
    return p.im


def cd(N):
    p = Pen(N)
    N0 = p.N
    p.ellipse(4, 4, 44, 44, (236, 238, 244), (186, 190, 200), (150, 156, 170))
    u = p.u
    y, x = np.mgrid[0:N0, 0:N0].astype(np.float32)
    ang = np.arctan2(y - 24 * u, x - 24 * u)
    d = np.sqrt((x - 24 * u) ** 2 + (y - 24 * u) ** 2) / u
    ring = (d > 7) & (d < 19.5)
    hue = (ang / (2 * math.pi) + 0.5) * 6
    rgb = np.stack([np.clip(np.abs(hue - 3) - 1, 0, 1), np.clip(2 - np.abs(hue - 2), 0, 1), np.clip(2 - np.abs(hue - 4), 0, 1)], -1) * 255
    lay = np.zeros((N0, N0, 4), np.float32)
    lay[..., :3] = rgb
    lay[..., 3] = ring * (np.abs(np.sin(ang * 2)) ** 3) * 90
    p.im.alpha_composite(Image.fromarray(lay.astype(np.uint8), 'RGBA'))
    p.ellipse(17, 17, 31, 31, (210, 214, 222), (180, 186, 196), (150, 156, 170))
    p.ellipse(21, 21, 27, 27, WHITE, WHITE, (150, 156, 170))
    p.gloss(9, 7, 39, 40, 14, 80)
    return p.im


def floppy_drive(N):
    p = Pen(N)
    p.rrect(8, 5, 40, 43, 2, (70, 110, 200), (20, 50, 130))
    p.rect(14, 5, 34, 18, (226, 230, 238), (170, 178, 192), None)
    p.rect(27, 7, 31, 16, (90, 96, 108), None, None)
    p.rrect(12, 24, 36, 41, 1, WHITE, (226, 230, 240), None)
    p.gloss(8, 5, 40, 43, 2, 70)
    return p.im


def usb(N):
    p = Pen(N)
    p.rrect(6, 16, 34, 32, 4, (240, 242, 246), (170, 176, 190))
    p.rrect(32, 19, 44, 29, 1, (220, 224, 232), (160, 166, 180))
    p.rect(36, 21, 38, 23, (90, 96, 108), None, None)
    p.rect(36, 25, 38, 27, (90, 96, 108), None, None)
    p.ellipse(9, 22, 13, 26, (120, 255, 110), (40, 180, 40), None)
    p.gloss(6, 16, 34, 32, 4, 110)
    return p.im


def zipf(N):
    def e(p):
        for k in range(8):
            p.rect(23, 20 + k * 2.6, 26, 21.4 + k * 2.6, (160, 166, 180), None, None)
        p.rrect(21.5, 39, 27.5, 44, 1, (226, 230, 238), (150, 158, 172))
    return _emblem(N, e)


def garbage(N, full=False):
    """the Garbage Bin, clear blue glass with a mesh, like Vista's"""
    p = Pen(N)
    p.poly([(9, 10), (39, 10), (35, 44), (13, 44)], (200, 225, 255), (120, 170, 230), (120, 160, 210), 90, 170)
    for k in range(7):
        x = 12 + k * 4.2
        p.line([(x, 12), (14.5 + k * 3.2, 43)], (150, 190, 240), 0.5)
    if full:
        _page(p, 15, 5, 14, 14, 3, 2)
        p.poly([(22, 3), (34, 6), (31, 15), (19, 13)], (255, 252, 230), (230, 224, 196), (180, 176, 160))
    p.ellipse(8, 7, 40, 13, (230, 240, 255), (160, 196, 240), (120, 160, 210), 90, 220)
    p.gloss(10, 10, 38, 44, 3, 110)
    return p.im


def speaker(N):
    p = Pen(N)
    p.rrect(6, 17, 16, 31, 1.5, (226, 230, 238), (150, 158, 172))
    p.poly([(15, 17), (27, 7), (27, 41), (15, 31)], (230, 234, 242), (150, 158, 172))
    p.gloss(6, 7, 27, 41, 2, 90)
    for k, r in enumerate((6, 11, 16)):
        p.arc(27 - r, 24 - r, 27 + r, 24 + r, -40, 40, (60, 120, 220), 1.6)
    return p.im


def display(N):
    p = Pen(N)
    _lcd(p, 3, 6, 45, 34)
    p.poly([(36, 28), (44, 20), (46, 22), (38, 30)], (250, 210, 90), (220, 150, 30))
    return p.im


def picture(N):
    p = Pen(N)
    p.rrect(4, 9, 44, 39, 1, WHITE, (226, 230, 238), (170, 176, 190))
    p.rect(7, 12, 41, 34, (110, 180, 250), (220, 240, 255), None)
    p.poly([(7, 34), (17, 22), (25, 30), (31, 24), (41, 34)], (110, 190, 80), (40, 130, 40), None)
    p.ellipse(33, 14, 38, 19, (255, 236, 130), (250, 190, 40), None)
    p.gloss(4, 9, 44, 39, 1, 60)
    return p.im


def cpanel(N):
    p = Pen(N)
    _lcd(p, 3, 6, 45, 34, True, lambda p, x0, y0, x1, y1: [
        (p.rect(x0 + 4 + k * 9, y0 + 3, x0 + 6 + k * 9, y1 - 3, (120, 140, 180), None, None),
         p.rrect(x0 + 1.8 + k * 9, y0 + 6 + (k * 7) % 12, x0 + 8.2 + k * 9, y0 + 10 + (k * 7) % 12, 1, (250, 220, 120), (230, 160, 40)))
        for k in range(4)])
    return p.im


def users(N):
    p = Pen(N)
    _person(p, 32, 13, (60, 150, 80), (90, 60, 40), 0.85)
    _person(p, 18, 15, (60, 110, 210), (60, 40, 20), 1.0)
    return p.im


def shield(N, check=False):
    p = Pen(N)
    outline = [(24, 3), (42, 8), (40.5, 27), (24, 45), (7.5, 27), (6, 8)]
    p.poly(outline, (250, 230, 150), (210, 160, 50))
    inner = [(24, 6.5), (39, 10.5), (37.5, 26.5), (24, 41.5), (10.5, 26.5), (9, 10.5)]
    p.poly(inner, (90, 160, 250), (20, 60, 170), None, 110)
    p.gloss(9, 6.5, 39, 41.5, 4, 120)
    if check: p.line([(15, 24), (21, 31), (33, 16)], WHITE, 3.2)
    return p.im


def browser(N):
    """Thundershock: a globe with a golden bolt across it"""
    p = Pen(N)
    xpicons._globe(p, 6, 6, 42, 42)
    p.gloss(9, 7, 39, 41, 14, 90)
    p.poly([(28, 2), (17, 23), (25, 23), (18, 46), (34, 19), (26, 19), (33, 2)], (255, 236, 120), (240, 160, 20))
    return p.im


def network(N):
    p = Pen(N)
    p.line([(14, 34), (14, 40), (34, 40), (34, 34)], (60, 170, 60), 2)
    _lcd(p, 1, 8, 25, 26)
    _lcd(p, 23, 8, 47, 26)
    return p.im


def media(N):
    """a glossy blue disc with a play mark and an orange ring"""
    p = Pen(N)
    p.ellipse(3, 3, 45, 45, (255, 190, 80), (220, 110, 20))
    _glossy_disc(p, 7, 7, 41, 41, (40, 100, 210))
    p.poly([(19, 14), (35, 24), (19, 34)], WHITE, (220, 230, 245), None)
    return p.im


def mail(N):
    p = Pen(N)
    p.poly([(4, 16), (24, 4), (44, 16), (44, 40), (4, 40)], (250, 250, 252), (210, 216, 226))
    _page(p, 10, 8, 28, 20, 0, 4)
    p.poly([(4, 16), (24, 30), (44, 16), (44, 40), (4, 40)], (236, 240, 248), (190, 198, 214))
    p.poly([(4, 40), (24, 26), (44, 40)], (246, 248, 252), (206, 212, 224))
    p.ellipse(30, 26, 46, 42, (110, 190, 250), (30, 110, 210))
    p.text(35.5, 30, '1', WHITE, 1.0)
    return p.im


def printer(N):
    p = Pen(N)
    _page(p, 14, 3, 20, 16, 0, 3)
    p.rrect(4, 15, 44, 35, 3, (110, 116, 128), (40, 44, 52))
    p.rrect(4, 15, 44, 22, 3, (200, 206, 216), (140, 148, 162))
    p.rect(12, 30, 36, 33, (20, 22, 26), None, None)
    _page(p, 13, 32, 22, 12, 0, 2)
    p.ellipse(37, 25, 40, 28, (120, 255, 110), (40, 180, 40), None)
    p.gloss(4, 15, 44, 35, 3, 70)
    return p.im


def cards(N):
    p = Pen(N)
    for k, (dx, ang) in enumerate(((-6, -14), (6, 14))):
        q = Pen(N)
        q.rrect(14, 6, 34, 40, 2.5, WHITE, (232, 236, 244), (170, 176, 190))
        q.text(16.5, 9, 'A', (200, 20, 40) if k else (20, 20, 30), 0.9)
        cx, cy = 24, 24
        if k:
            q.ellipse(19, 18, 25, 24, (240, 60, 70), (190, 20, 30), None)
            q.ellipse(23, 18, 29, 24, (240, 60, 70), (190, 20, 30), None)
            q.poly([(19.3, 22), (28.7, 22), (24, 30)], (240, 60, 70), (190, 20, 30), None)
        else:
            q.poly([(24, 16), (30, 24), (24, 32), (18, 24)], (60, 60, 70), (10, 10, 16), None)
        q.gloss(14, 6, 34, 40, 2.5, 60)
        im = q.im.rotate(-ang, Image.BICUBIC, center=(cx * q.u, 40 * q.u), translate=(dx * q.u, 0))
        p.im.alpha_composite(im)
    return p.im


def msg(N, kind):
    """the message box's: a glossy red X, an amber triangle, a blue i and a blue ?"""
    p = Pen(N)
    if kind == 'warn':
        p.poly([(24, 3), (46, 42), (2, 42)], (255, 226, 100), (236, 160, 20))
        p.gloss(10, 6, 38, 40, 2, 90)
        p.rrect(21.5, 14, 26.5, 31, 2, (50, 40, 20), (20, 16, 10), None)
        p.ellipse(21.5, 33, 26.5, 38, (50, 40, 20), (20, 16, 10), None)
        return p.im
    base = {'error': (220, 40, 40), 'info': (40, 110, 220), 'question': (40, 110, 220)}[kind]
    _glossy_disc(p, 3, 3, 45, 45, base)
    if kind == 'error':
        p.line([(15, 15), (33, 33)], WHITE, 5)
        p.line([(33, 15), (15, 33)], WHITE, 5)
    elif kind == 'info':
        p.ellipse(21, 9, 27, 15, WHITE, WHITE, None)
        p.rrect(21, 19, 27, 38, 1.5, WHITE, (230, 236, 246), None)
    else:
        p.arc(16, 9, 32, 25, 190, 400, WHITE, 4.6)
        p.line([(24, 25), (24, 30)], WHITE, 4.6)
        p.ellipse(21.5, 33, 26.5, 38, WHITE, WHITE, None)
    return p.im


REDRAWN = {
    'PC': computer, 'FOLDER': folder, 'FDOCS': f_documents, 'FDESK': f_desktop, 'FDOWN': f_downloads, 'FMUSIC': f_music,
    'FPICS': f_pictures, 'FVIDS': f_videos, 'FOLDOPT': f_options, 'DOC': lambda N: document(N, False), 'TXT': document,
    'NOTE': notepad, 'CMD': cmd, 'HDD': hdd, 'CD': cd, 'FLOPPY': floppy_drive, 'USBDRV': usb, 'ZIP': zipf,
    'GARBAGE': garbage, 'GARBFULL': lambda N: garbage(N, True), 'SPEAKER': speaker, 'DISPLAY': display,
    'PICTURE': picture, 'CPANEL': cpanel, 'USERS': users, 'SHIELD': shield, 'SECURE': lambda N: shield(N, True),
    'BROWSER': browser, 'NETWORK': network, 'MEDIA': media, 'MAIL': mail, 'PRINTER': printer, 'CARDS': cards,
    'MBERROR': lambda N: msg(N, 'error'), 'MBWARN': lambda N: msg(N, 'warn'),
    'MBINFO': lambda N: msg(N, 'info'), 'MBQUEST': lambda N: msg(N, 'question'),
}


def draw(name, size):
    N = max(192, size * 4)
    if name in REDRAWN: return shadowed(REDRAWN[name](N))
    return shadowed(refinish(xpicons.ICONS[name](N)))


if __name__ == '__main__':
    import sys
    names = list(xpicons.ICONS)
    cols = 10
    sheet = Image.new('RGBA', (cols * 60, ((len(names) + cols - 1) // cols) * 60), (255, 255, 255, 255))
    for i, n in enumerate(names):
        im = draw(n, 48).resize((48, 48), Image.LANCZOS)
        sheet.alpha_composite(im, ((i % cols) * 60 + 6, (i // cols) * 60 + 6))
    sheet.resize((sheet.width * 2, sheet.height * 2), Image.LANCZOS).save(sys.argv[1] if len(sys.argv) > 1 else 'vista.png')
