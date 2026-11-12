import pytesseract, sys
from PIL import Image, ImageOps
names=['VCC','FG-S','FG-N','FG-Stress','Revival','Trimmer']
def words(img,k,step=225):
    sub=img.crop((k*step+6,6,k*step+6+214,6+570)).convert('L')
    big=sub.resize((214*4,570*4),Image.LANCZOS)
    out=[]
    for inv in (False,True):
        b=ImageOps.invert(big) if inv else big
        d=pytesseract.image_to_data(b,config='--psm 11',output_type=pytesseract.Output.DICT)
        for t,x,y,w,h,c in zip(d['text'],d['left'],d['top'],d['width'],d['height'],d['conf']):
            t=t.strip()
            if t and float(c)>55 and any(ch.isalnum() for ch in t): out.append((t.upper(),(x+w/2)/4,(y+h/2)/4,h/4))
    return out
o=Image.open('top.png'); b=Image.open('bot2.png')
for k,n in enumerate(names):
    ow=words(o,k); bw=words(b,k,226)
    print('==',n)
    used=set()
    for t,x,y,h in sorted(set(ow),key=lambda q:q[2]):
        cands=[(abs(x-x2)+abs(y-y2),x2,y2,h2) for t2,x2,y2,h2 in bw if t2==t]
        if cands:
            dd,x2,y2,h2=min(cands)
            if dd<60: print(f'{t:12s} orig ({x:5.1f},{y:5.1f}) h{h:4.1f}  ours ({x2:5.1f},{y2:5.1f}) h{h2:4.1f}  d=({x2-x:+.1f},{y2-y:+.1f})')
