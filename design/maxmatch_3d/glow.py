# Max Match 3D mockup: a soft glow around the lit parts (lamps, LEDs), added to the render. Run: python3 glow.py in.png out.png
import sys
from PIL import Image, ImageFilter, ImageChops
im = Image.open(sys.argv[1]).convert("RGB"); r, g, b = im.split()
mx = ImageChops.lighter(ImageChops.lighter(r, g), b); mn = ImageChops.darker(ImageChops.darker(r, g), b)
sat = ImageChops.subtract(mx, mn).point(lambda v: 255 if v > 150 else 0)          # saturated and bright = a light
mask = ImageChops.multiply(sat, mx.point(lambda v: 255 if v > 170 else 0))
lit = Image.composite(im, Image.new("RGB", im.size, 0), mask)
rad = im.size[0] / 2720 * 16
glow = ImageChops.add(lit.filter(ImageFilter.GaussianBlur(rad)), lit.filter(ImageFilter.GaussianBlur(rad * 3)))
ImageChops.screen(im, glow.point(lambda v: int(v * 0.55))).save(sys.argv[2])
