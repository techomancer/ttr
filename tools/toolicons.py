#!/usr/bin/env python3
"""Draw the toolbar icons (data/icons/tool/*.svg) as 16x16 pixel art.

Each icon is drawn here as filled pixels; a dark outline is added around
every shape, and the result is written as an SVG of rectangles (runs of
one colour on a row), so nanosvg renders it sharp at 16, 32 and 48 pixels
and an 8-bit screen needs only a few colours. Edit the drawings here and
run:

    tools/toolicons.py            # writes data/icons/tool/*.svg
    tools/toolicons.py --sheet x.png   # also a contact sheet (ImageMagick)
"""
import math
import os
import subprocess
import sys

N = 16
PALETTE = {
    'k': '#1c1c1c',   # outline
    'w': '#ffffff',
    'l': '#d8d8d8',
    'g': '#909090',
    'd': '#505050',
    'G': '#2f8f2f',   # green, its light side
    'H': '#7fcf5f',
    'b': '#2a56a8',   # blue, its light side
    'B': '#7fb0e8',
    'y': '#f0d060',   # yellow
    'Y': '#b08a20',
    'r': '#c02828',   # red
    'R': '#f07070',
    's': '#a8d0f0',   # sky
    'h': '#4f8f3f',   # hill
    'o': '#ffd23f',   # sun
}


class Icon:
    def __init__(self):
        self.p = [['.'] * N for _ in range(N)]
        self.solid = [[False] * N for _ in range(N)]  # drawn without an outline

    def set(self, x, y, c, outline=True):
        if 0 <= x < N and 0 <= y < N:
            self.p[y][x] = c
            if not outline:
                self.solid[y][x] = True

    def rect(self, x, y, w, h, c, outline=True):
        for j in range(y, y + h):
            for i in range(x, x + w):
                self.set(i, j, c, outline)

    def rows(self, x0, y0, art, outline=True):
        for j, line in enumerate(art):
            for i, c in enumerate(line):
                if c != '.':
                    self.set(x0 + i, y0 + j, c, outline)

    def outline(self, c='k'):
        """A dark pixel on every empty pixel next to a drawn one (4-way)."""
        add = []
        for y in range(N):
            for x in range(N):
                if self.p[y][x] != '.':
                    continue
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    xx, yy = x + dx, y + dy
                    if (0 <= xx < N and 0 <= yy < N and self.p[yy][xx] not in '.k'
                            and not self.solid[yy][xx]):
                        add.append((x, y))
                        break
        for x, y in add:
            self.p[y][x] = c
        return self

    def mirror(self):
        o = Icon()
        for y in range(N):
            for x in range(N):
                o.p[y][N - 1 - x] = self.p[y][x]
        return o

    def transpose(self):
        o = Icon()
        for y in range(N):
            for x in range(N):
                o.p[x][y] = self.p[y][x]
        return o

    def recolor(self, m):
        o = Icon()
        for y in range(N):
            for x in range(N):
                o.p[y][x] = m.get(self.p[y][x], self.p[y][x])
        return o

    def svg(self, name, about):
        out = ['<?xml version="1.0" encoding="UTF-8"?>',
               '<!-- ttrv toolbar: %s. Drawn by tools/toolicons.py. -->' % about,
               '<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" '
               'viewBox="0 0 16 16" shape-rendering="crispEdges">']
        for y in range(N):
            x = 0
            while x < N:
                c = self.p[y][x]
                if c == '.':
                    x += 1
                    continue
                e = x
                while e < N and self.p[y][e] == c:
                    e += 1
                out.append('<rect x="%d" y="%d" width="%d" height="1" fill="%s"/>'
                           % (x, y, e - x, PALETTE[c]))
                x = e
        out.append('</svg>')
        return '\n'.join(out) + '\n'


def arrow_left(light, dark):
    """A fat arrow pointing left: the head's tip at x 2, the shaft to 12."""
    a = Icon()
    for y in range(3, 13):
        d = abs(y - 7.5)             # 0.5 .. 4.5
        x0 = 2 + int(d + 0.5)
        x1 = 7 if d > 2 else 12      # the head, then the shaft
        for x in range(x0, x1 + 1):
            a.set(x, y, light if y < 8 else dark)
    return a.outline()


def ring(cx, cy, r0, r1, keep, light, dark):
    """A ring's pixels between radii r0 and r1 where keep(angle) (degrees,
    0 is right, counter-clockwise), lit from the top left."""
    a = Icon()
    for y in range(N):
        for x in range(N):
            dx, dy = x + 0.5 - cx, y + 0.5 - cy
            d = math.hypot(dx, dy)
            if r0 <= d <= r1:
                ang = math.degrees(math.atan2(-dy, dx)) % 360
                if keep(ang):
                    a.set(x, y, light if dx + dy < 0 else dark)
    return a


def refresh():
    """Two arrows chasing round: the top one down on the right, the bottom
    one up on the left."""
    a = ring(8, 8, 3.4, 5.8, lambda t: 25 <= t <= 165, 'H', 'H')
    b = ring(8, 8, 3.4, 5.8, lambda t: 205 <= t <= 345, 'G', 'G')
    for y in range(N):
        for x in range(N):
            if b.p[y][x] != '.':
                a.p[y][x] = b.p[y][x]
    a.rows(10, 6, ['HHHHHH',
                   '.HHHH.',
                   '..HH..'])
    a.rows(0, 8, ['..GG..',
                  '.GGGG.',
                  'GGGGGG'])
    return a.outline()


def turn(clockwise):
    a = ring(8, 9, 3.2, 6.2, lambda t: 0 <= t <= 200, 'B', 'b')
    a.rows(0, 8, ['bbbbbbb',
                  '.bbbbb.',
                  '..bbb..',
                  '...b...'])
    a.outline()
    return a.mirror() if clockwise else a


def details():
    a = Icon()
    for y in (2, 7, 12):
        a.rect(2, y, 2, 2, 'b')
        a.rect(6, y, 9, 2, 'd', outline=False)
        a.rect(6, y + 1, 9, 1, 'g', outline=False)
    return a.outline()


def thumbs():
    a = Icon()
    for x in (1, 9):
        for y in (1, 9):
            a.rect(x + 1, y + 1, 4, 4, 'B')
            a.rect(x + 1, y + 4, 4, 1, 'h')
    return a.outline()


def picture(a, x, y, w, h):
    """A landscape: sky, sun, hill, framed."""
    a.rect(x, y, w, h, 's')
    a.rect(x + w - 4, y + 1, 2, 2, 'o', outline=False)
    for j in range(h // 2, h):
        k = j - h // 2
        a.rect(x, y + j, min(w, 2 + 2 * k), 1, 'h', outline=False)
    a.rect(x, y + h - 1, w, 1, 'h', outline=False)


def view():
    a = Icon()
    picture(a, 2, 3, 12, 10)
    return a.outline()


def fullscreen():
    a = Icon()
    a.rect(4, 4, 8, 7, 's')
    a.rect(4, 9, 8, 2, 'h', outline=False)
    a.outline()
    # the corners' arrows, out
    for x, y, dx, dy in ((0, 0, 1, 1), (15, 0, -1, 1), (0, 15, 1, -1), (15, 15, -1, -1)):
        a.set(x, y, 'k')
        a.set(x + dx, y, 'k')
        a.set(x + 2 * dx, y, 'k')
        a.set(x, y + dy, 'k')
        a.set(x, y + 2 * dy, 'k')
        a.set(x + dx, y + dy, 'k')
        a.set(x + 2 * dx, y + 2 * dy, 'k')
    return a


def fit():
    a = Icon()
    a.rect(3, 3, 10, 10, 's')
    a.rect(3, 9, 10, 4, 'h', outline=False)
    a.rect(9, 4, 2, 2, 'o', outline=False)
    a.outline()
    # brackets on the corners, in
    for x, y, dx, dy in ((0, 0, 1, 1), (15, 0, -1, 1), (0, 15, 1, -1), (15, 15, -1, -1)):
        for i in range(4):
            a.set(x + i * dx, y, 'b')
            a.set(x, y + i * dy, 'b')
    return a


def actual():
    a = Icon()
    a.rect(1, 3, 14, 10, 'w')
    a.outline()
    one = ['.k.', 'kk.', '.k.', '.k.', '.k.', 'kkk']
    a.rows(3, 5, one)
    a.rows(7, 6, ['k', '.', '.', 'k'])
    a.rows(10, 5, one)
    return a


def magnifier(sign):
    a = ring(6, 6, 0, 5.2, lambda t: True, 'w', 'w')
    for y in range(N):
        for x in range(N):
            if a.p[y][x] == 'w' and math.hypot(x + 0.5 - 6, y + 0.5 - 6) > 4.0:
                a.p[y][x] = 'g'
    for i in range(4):
        a.rect(9 + i, 10 + i, 3, 2, 'd')
    a.outline()
    a.rect(3, 5, 6, 2, 'b', outline=False)
    if sign == '+':
        a.rect(5, 3, 2, 6, 'b', outline=False)
    return a


def info():
    a = ring(8, 8, 0, 7.2, lambda t: True, 'b', 'b')
    a.outline()
    a.rect(7, 3, 2, 2, 'w', outline=False)
    a.rect(7, 6, 2, 6, 'w', outline=False)
    a.rect(6, 6, 1, 1, 'w', outline=False)
    a.rect(6, 11, 4, 1, 'w', outline=False)
    return a


def page(a, x, y, w, h):
    a.rect(x, y, w, h, 'w')
    for j in range(y + 2, y + h - 1, 2):
        a.rect(x + 2, j, w - 4, 1, 'g', outline=False)


def copy():
    a = Icon()
    page(a, 1, 1, 8, 10)
    a.outline()
    b = Icon()
    page(b, 6, 5, 8, 10)
    b.outline()
    for y in range(N):
        for x in range(N):
            if b.p[y][x] != '.':
                a.p[y][x] = b.p[y][x]
    return a


def paste():
    a = Icon()
    a.rect(2, 2, 10, 13, 'Y')
    a.outline()
    a.rect(5, 1, 4, 3, 'g')
    a.p[0][5:9] = ['k'] * 4
    b = Icon()
    page(b, 7, 6, 8, 9)
    b.outline()
    for y in range(N):
        for x in range(N):
            if b.p[y][x] != '.':
                a.p[y][x] = b.p[y][x]
    return a


def cut():
    """Scissors, drawn pixel by pixel."""
    a = Icon()
    a.rows(0, 0, ['.k..........k...',
                  'klk........klk..',
                  '.klk......klgk..',
                  '..klk....klgk...',
                  '...klk..klgk....',
                  '....klkklgk.....',
                  '.....klggk......',
                  '.....kgllk......',
                  '....kgkkllk.....',
                  '..kkrk..krkk....',
                  '.krrrrk.krrrrk..',
                  'krrk.krkrk..rrk.',
                  'krk..krkrk..krk.',
                  'krrkkrrkkrkkrrk.',
                  '.krrrrk..krrrk..',
                  '..kkkk....kkk...'], outline=False)
    return a


def delete():
    a = Icon()
    for i in range(10):
        for t in range(3):
            a.set(2 + i + t, 3 + i, 'r')
            a.set(13 - i - t, 3 + i, 'R' if i < 4 else 'r')
    return a.outline()


def sliders():
    """Settings: three sliders."""
    a = Icon()
    for y, x in ((2, 9), (7, 3), (12, 7)):
        a.rect(1, y + 1, 14, 1, 'd', outline=False)
        a.rect(x, y, 3, 3, 'B')
        a.rect(x, y + 2, 3, 1, 'b')
    return a.outline()


ICONS = [
    ('back', arrow_left('H', 'G'), 'back, a green arrow left'),
    ('forward', arrow_left('H', 'G').mirror(), 'forward, a green arrow right'),
    ('up', arrow_left('H', 'G').transpose(), 'up, a green arrow up'),
    ('refresh', refresh(), 'refresh, a green arrow round'),
    ('details', details(), 'details, rows'),
    ('thumbnails', thumbs(), 'thumbnails, four pictures'),
    ('view', view(), 'view, a picture'),
    ('fullscreen', fullscreen(), 'full screen, a picture with arrows out'),
    ('cut', cut(), 'cut, scissors'),
    ('copy', copy(), 'copy, two pages'),
    ('paste', paste(), 'paste, a clipboard'),
    ('delete', delete(), 'delete, a red cross'),
    ('settings', sliders(), 'settings, three sliders'),
    ('previous', arrow_left('B', 'b'), 'previous image, a blue arrow left'),
    ('next', arrow_left('B', 'b').mirror(), 'next image, a blue arrow right'),
    ('zoomin', magnifier('+'), 'zoom in, a magnifier with a plus'),
    ('zoomout', magnifier('-'), 'zoom out, a magnifier with a minus'),
    ('actual', actual(), 'actual size, 1:1'),
    ('fit', fit(), 'fit, a picture in corner marks'),
    ('rotleft', turn(False), 'turn left, a blue arrow round'),
    ('rotright', turn(True), 'turn right, a blue arrow round'),
    ('info', info(), 'information, an i'),
]


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    out = os.path.join(root, 'data', 'icons', 'tool')
    os.makedirs(out, exist_ok=True)
    for name, icon, about in ICONS:
        with open(os.path.join(out, name + '.svg'), 'w') as f:
            f.write(icon.svg(name, about))
    if len(sys.argv) > 2 and sys.argv[1] == '--sheet':
        files = [os.path.join(out, n + '.svg') for n, _, _ in ICONS]
        # A row of the icons on Motif's grey, 6 times the size.
        subprocess.check_call(['magick', '-background', '#c0c0c0'] + files +
                              ['-bordercolor', '#c0c0c0', '-border', '2', '+append',
                               '-filter', 'point', '-resize', '600%', sys.argv[2]])


if __name__ == '__main__':
    main()
