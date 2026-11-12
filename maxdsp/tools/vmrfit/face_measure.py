# Max Virtual Mix Rack (306): measure one reference module face (a 214 x 570 crop of the Lab's panel picture) for
# our own drawing of it - nothing of the picture is copied, only numbers are taken:
#   knobs  : circle fit (OpenCV Hough) - centre, radius, and the cap colour (median inside 0.5 r)
#   words  : OCR (tesseract, 4x) - text, centre, height, colour (the darkest / lightest pixels of the box vs the panel)
#   panel  : the panel colour (median of the face), top / bottom shade
# usage: python3 face_measure.py <crop.png> <out.json>
import sys, json, numpy as np, cv2, pytesseract
from PIL import Image, ImageOps
img = Image.open(sys.argv[1]).convert('RGB'); A = np.array(img).astype(int); H, W = A.shape[:2]
hexc = lambda c: '#%02x%02x%02x' % tuple(int(v) for v in c)
def med(x0, y0, x1, y1):
    p = A[max(0, int(y0)):min(H, int(y1)), max(0, int(x0)):min(W, int(x1))].reshape(-1, 3); return np.median(p, 0) if len(p) else np.zeros(3)
g = cv2.medianBlur(cv2.cvtColor(A.astype(np.uint8), cv2.COLOR_RGB2GRAY), 3)
c = cv2.HoughCircles(g, cv2.HOUGH_GRADIENT, dp=1, minDist=22, param1=90, param2=26, minRadius=9, maxRadius=42)
knobs = []
for x, y, r in (c[0] if c is not None else []):
    if r > 30 and (y < 150 or y > 520): continue   # meters' bezels / corner plates
    knobs.append({'x': round(float(x), 1), 'y': round(float(y), 1), 'r': round(float(r), 1), 'cap': hexc(med(x - r * .35, y - r * .35, x + r * .35, y + r * .35))})
knobs.sort(key=lambda k: (k['y'], k['x']))
panel = med(0, 0, W, H)
words = []
big = img.resize((W * 4, H * 4), Image.LANCZOS)
seen = set()
for inv in (False, True):
    b = ImageOps.invert(big) if inv else big
    d = pytesseract.image_to_data(b.convert('L'), config='--psm 11', output_type=pytesseract.Output.DICT)
    for t, x, y, w, h, cf in zip(d['text'], d['left'], d['top'], d['width'], d['height'], d['conf']):
        t = t.strip()
        if not t or float(cf) < 60 or not any(ch.isalnum() for ch in t): continue
        cx, cy, hh = (x + w / 2) / 4, (y + h / 2) / 4, h / 4
        key = (t, round(cx / 4), round(cy / 4))
        if key in seen: continue
        seen.add(key)
        box = A[int(y / 4):int((y + h) / 4) + 1, int(x / 4):int((x + w) / 4) + 1].reshape(-1, 3)
        if not len(box): continue
        lum = box.mean(1); bg = np.median(box, 0)
        ink = box[lum >= np.percentile(lum, 85)] if inv else box[lum <= np.percentile(lum, 15)]
        if not len(ink): ink = box
        words.append({'t': t, 'x': round(cx, 1), 'y': round(cy, 1), 'h': round(hh, 1), 'w': round(w / 4, 1), 'ink': hexc(np.median(ink, 0)), 'bg': hexc(bg)})
words.sort(key=lambda w: (w['y'], w['x']))
json.dump({'panel': hexc(panel), 'top': hexc(med(20, 30, 194, 60)), 'bottom': hexc(med(20, 500, 194, 540)), 'knobs': knobs, 'words': words}, open(sys.argv[2], 'w'), indent=1)
print(len(knobs), 'knobs', len(words), 'words', 'panel', hexc(panel))
