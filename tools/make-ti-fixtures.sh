#!/bin/sh
# Writes ti's test images (ti/test/data) with Python's PIL and
# ImageMagick. ti/test/test_ti.cpp knows the patterns: colour
# (x*36, y*60, 255-x*20-y*10), alpha 255-(x+y)*20, grey x*30+y*12; 7x5.
ROOT=`dirname "$0"`/..
OUT="$ROOT/ti/test/data"
mkdir -p "$OUT" || exit 1
python3 - "$OUT" <<'PY'
import sys, struct
from PIL import Image
out = sys.argv[1]
W, H = 7, 5
def col(x, y): return (x*36, y*60, 255-x*20-y*10)
def alpha(x, y): return 255-(x+y)*20
def grey(x, y): return x*30+y*12
rgb = Image.new('RGB', (W, H)); rgba = Image.new('RGBA', (W, H)); g = Image.new('L', (W, H))
for y in range(H):
    for x in range(W):
        rgb.putpixel((x, y), col(x, y))
        rgba.putpixel((x, y), col(x, y) + (alpha(x, y),))
        g.putpixel((x, y), grey(x, y))
rgb.save(out + '/rgb.png')
rgba.save(out + '/rgba.png')
g.save(out + '/grey.png')
# Palette with one transparent entry: pixel (0,0).
pal = rgb.quantize(colors=256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
pal.save(out + '/pal.png', transparency=pal.getpixel((0, 0)))
pal.save(out + '/pal.gif', transparency=pal.getpixel((0, 0)), interlace=False)
pal.save(out + '/pal_interlaced.gif', transparency=pal.getpixel((0, 0)), interlace=True)
# 16 bits a sample.
Image.new('I;16', (W, H)).save(out + '/blank16.png')
rgb.save(out + '/rgb.jpg', quality=98, subsampling=0)
rgb.save(out + '/rgb_progressive.jpg', quality=98, subsampling=0, progressive=True)
g.save(out + '/grey.jpg', quality=98)
rgb.convert('CMYK').save(out + '/cmyk.jpg', quality=98)
rgb.save(out + '/rgb.tif')
rgba.save(out + '/rgba_lzw.tif', compression='tiff_lzw')
rgb.save(out + '/rgb.bmp')
rgb.save(out + '/rgb.ppm')
g.save(out + '/grey.pgm')
rgb.save(out + '/rgb.sgi')
# SGI with RLE, written by hand (PIL writes it uncompressed): RGBA.
chans = [[[ (col(x, y) + (alpha(x, y),))[c] for x in range(W)] for y in range(H - 1, -1, -1)]
         for c in range(4)]
rows = []
for c in range(4):
    for r in chans[c]:
        b = b''
        # A literal run of 3, then a repeat run for the rest, then 0.
        b += bytes([0x80 | 3]) + bytes(r[:3])
        rest = r[3:]
        for v in rest:
            b += bytes([1, v])
        b += b'\0'
        rows.append(b)
hdr = struct.pack('>hbbHHHH', 474, 1, 1, 3, W, H, 4) + struct.pack('>ii', 0, 255)
hdr += b'\0' * 4 + b'rle'.ljust(80, b'\0') + struct.pack('>i', 0)
hdr = hdr.ljust(512, b'\0')
n = H * 4
off = 512 + n * 8
starts, lens, data = [], [], b''
for b in rows:
    starts.append(off + len(data)); lens.append(len(b)); data += b
f = open(out + '/rgba_rle.sgi', 'wb')
f.write(hdr + b''.join(struct.pack('>I', s) for s in starts) +
        b''.join(struct.pack('>I', l) for l in lens) + data)
f.close()
# Rows over 8 KB in one uncompressed strip: libtiff 3.4 divides by zero
# chopping it unless told not to.
Image.new('RGB', (3000, 2), (10, 20, 30)).save(out + '/wide.tif')
# XPM by hand: one colour a pixel, two characters each, pixel (0,0)
# transparent, the colours in #RRGGBB and the keys in mixed order.
chars = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJ'
lines = ['"%d %d %d 2",' % (W, H, W * H)]
for y in range(H):
    for x in range(W):
        k = chars[y * W + x] + '.'
        if x == 0 and y == 0:
            lines.append('"%s s background c None",' % k)
        else:
            lines.append('"%s m black c #%02X%02X%02X",' % ((k,) + col(x, y)))
for y in range(H):
    lines.append('"' + ''.join(chars[y * W + x] + '.' for x in range(W)) + '",')
lines[-1] = lines[-1][:-1]
open(out + '/pal.xpm', 'w').write('/* XPM */\nstatic char *pal[] = {\n/* columns rows colors chars */\n' +
                                  '\n'.join(lines) + '\n};\n')
# A camera's JPEG: EXIF with orientation 6, exposure and GPS.
from PIL.TiffImagePlugin import IFDRational as R
ex = Image.Exif()
ex[0x010f] = 'TestCam'; ex[0x0110] = 'Model 7  '; ex[0x0112] = 6; ex[0x0131] = 'ttrv test'
e = ex.get_ifd(0x8769)
e[0x829a] = R(1, 125); e[0x829d] = R(56, 10); e[0x8827] = 200
e[0x9003] = '2001:07:04 12:31:05'; e[0x920a] = R(35, 1); e[0xa405] = 52; e[0x9209] = 1
e[0x9204] = R(-1, 3); e[0xa434] = 'Lens 35mm'
g = ex.get_ifd(0x8825)
g[1] = 'N'; g[2] = (R(60, 1), R(10, 1), R(30, 1)); g[3] = 'W'; g[4] = (R(24, 1), R(56, 1), R(0, 1))
rgb.save(out + '/exif.jpg', quality=98, subsampling=0, exif=ex)
# Cut short.
d = open(out + '/rgb.png', 'rb').read()
open(out + '/short.png', 'wb').write(d[:len(d) // 2])
PY
magick "$OUT/rgb.png" -interlace PNG "$OUT/rgb_interlaced.png"
magick "$OUT/rgb.png" -endian MSB -compress None "$OUT/rgb_msb.tif"
ls -l "$OUT"

# ILBM, PCX, paletted BMP and TIFF, written by netpbm (and ImageMagick's
# RLE8 BMP) from rgb.ppm, so ti's readers are checked against writers
# that are not ti's. q16.ppm: rgb.ppm in 16 colours, which the 4-bit
# files hold; the HAM files' expected pictures come from ilbmtoppm.
cd "$OUT" || exit 1
ppmtoilbm -maxplanes 8 -transparent rgb:00/00/ff rgb.ppm > pal.iff
ppmtoilbm -24force rgb.ppm > rgb24.iff
ppmtoilbm -hamforce rgb.ppm > ham6.iff
ppmtoilbm -hamforce -hambits 6 rgb.ppm > ham8.iff
ilbmtoppm ham6.iff > ham6_ref.ppm
ilbmtoppm ham8.iff > ham8_ref.ppm
pnmquant 16 rgb.ppm > q16.ppm
# ppmtoilbm's mask: black is shown. (0, 0) is the clear pixel.
printf 'P1\n7 5\n0 1 1 1 1 1 1\n1 1 1 1 1 1 1\n1 1 1 1 1 1 1\n1 1 1 1 1 1 1\n1 1 1 1 1 1 1\n' > mask.pbm
ppmtoilbm -maskfile mask.pbm q16.ppm > mask16.iff
rm -f mask.pbm
ppmtopcx -8bit rgb.ppm > pal.pcx
ppmtopcx -24bit rgb.ppm > rgb.pcx
ppmtopcx -planes 4 q16.ppm > pal16.pcx
ppmtopcx -packed q16.ppm > pal16p.pcx
ppmtobmp -bpp 8 rgb.ppm > pal.bmp
ppmtobmp -bpp 4 q16.ppm > pal4.bmp
magick rgb.ppm -type palette -compress RLE BMP3:pal_rle8.bmp
pnmtotiff rgb.ppm > pal.tif
