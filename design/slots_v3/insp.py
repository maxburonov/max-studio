from PIL import Image, ImageDraw, ImageFont
import numpy as np, subprocess
W=354
def bg(n,topH):
    a=np.array(Image.open(f'/tmp/rt/{n}.png').convert('RGB').crop((0,100,W,1540)))
    strip=a[440:470,3:4].copy()
    o=a.copy(); top=a[104,8].copy()
    o[104:topH]=top                       # header ground
    g=np.repeat(a[440:441],785-topH,0)    # strip ground
    g[:,3:350]=a[440,4]; o[topH:785]=g
    return Image.fromarray(o)
F=lambda s,b=0: ImageFont.truetype('/usr/share/fonts/truetype/liberation/LiberationSans-%s.ttf'%('Bold' if b else 'Regular'),s)
P=27
def html(name,img,dark,fxY,rows,topbtn,fx,snd):
    img.save(name+'_bg.png'); H=img.height
    well,off,sbg=('#141414','#333','#2a2a2a') if dark else ('#383838','#555','#4d4d4d')
    btn='#363636' if dark else '#5e5e5e'
    h=f'''<!doctype html><meta charset=utf-8><style>*{{box-sizing:border-box;margin:0}}html{{overflow:hidden}}body{{width:{W}px;height:{H}px;background:url({name}_bg.png);position:relative;color:#eee;font:14.5px "Liberation Sans"}}div{{position:absolute;white-space:nowrap;text-align:center}}
.w{{background:{well};border-radius:7px}}.w u{{position:absolute;left:7px;right:7px;height:1px;background:#ffffff0c}}.t{{background:#17539c;border-radius:5px;line-height:25px;color:#fff}}.o{{background:{off};color:{'#8c8c8c' if dark else '#b0b0b0'}}}.s{{background:{sbg};border-radius:5px;line-height:25px;text-align:left;padding-left:9px}}.s em{{position:absolute;right:33px;font-style:normal;font-size:13.5px;color:#d0d0d0}}.s svg{{position:absolute;right:4px;top:.5px}}.l{{color:{'#8a8a8a' if dark else '#b4b4b4'};font-size:14px}}.b{{background:{btn};border-radius:7px;font-weight:bold;line-height:33px;height:33px;color:{'#c4c4c4' if dark else '#dcdcdc'}}}.p{{color:#9a9a9a;font-size:18px;line-height:24px}}</style>'''
    import math
    def well_(y,n): return f'<div class=w style="left:4px;top:{y-1}px;width:346px;height:{n*P}px">'+''.join(f'<u style="top:{k*P-1}px"></u>' for k in range(1,n))+'</div>'
    for x,w,t in topbtn: h+=f'<div class=b style="left:{x}px;top:113px;width:{w}px">{t}</div>'
    h+=f'<div class=l style="left:9px;top:{fxY-24}px">Audio FX</div><svg style="position:absolute;left:326px;top:{fxY-25}px" width=20 height=20 viewBox="0 0 12 12" fill=none stroke="#d8d8d8" stroke-width=1.3><path d="M3.8 2.8a4.2 4.2 0 1 0 4.4 0M6 1v4.5"/></svg>'
    h+=well_(fxY,rows)
    for i,(n,on) in enumerate(fx): h+=f'<div class="t {"" if on else "o"}" style="left:6px;top:{fxY+i*P}px;width:342px;height:25px">{n}</div>'
    h+=f'<div class=p style="left:6px;top:{fxY+len(fx)*P}px;width:342px">+</div>'
    h+=f'<div class=l style="left:9px;top:625px">Sends</div>'+well_(647,5)
    A=lambda t:math.radians(-225+270*t); Q=lambda t,r:f"{12+r*math.cos(A(t)):.2f} {12+r*math.sin(A(t)):.2f}"
    for i,(n,l,d) in enumerate(snd):
        k=f'<svg width=24 height=24 viewBox="0 0 24 24" fill=none><circle cx=12 cy=12 r=7.6 fill="#6a6a6a"/><path d="M{Q(0,9.6)}A9.6 9.6 0 1 1 {Q(1,9.6)}" stroke="#161616" stroke-width=2.8 /><path d="M{Q(0,9.6)}A9.6 9.6 0 {int(l*270>180)} 1 {Q(l,9.6)}" stroke="#ececec" stroke-width=2.8 /><path d="M{Q(l,2.4)}L{Q(l,7)}" stroke="#fff" stroke-width=2.4 /></svg>'
        h+=f'<div class=s style="left:6px;top:{647+i*P}px;width:342px;height:25px">{n}<em>{d}</em>{k}</div>'
    h+=f'<div class=p style="left:6px;top:{647+len(snd)*P}px;width:342px">+</div>'
    open(name+'.html','w').write(h)
    subprocess.run(['google-chrome','--headless','--no-sandbox','--disable-gpu',f'--window-size={W},{H}',f'--screenshot={name}.png',f'file:///tmp/sl/{name}.html'],stderr=subprocess.DEVNULL)
FX=[('Max EQ',1),('Max Compressor',1),('Max Voice',1),('Max Tape',0)]; SN=[('Reverb Bus',.5,'-12'),('Delay Bus',.36,'-20')]
B=[(15,102,'Freeze'),(125,102,'Bounce'),(235,104,'Template')]
html('i1',bg('n_ig',160),0,213,15,B,FX,SN)
html('i2',bg('n_id',160),1,213,15,B,FX,SN)
c=bg('n_ig',314); s=Image.open('/tmp/smart_clip.png').convert('RGB'); s=s.resize((W,round(s.height*W/s.width)),Image.LANCZOS)
print(s.size); c.paste(s.crop((0,0,W,min(s.height,303))),(0,36)); 
c2=np.array(c); c2[338:345]=c2[338:339]; c=Image.fromarray(c2)
html('i3',c,0,400,8,[],FX,SN)
o=Image.new('RGB',(3*W+80,1440-34+60),(24,24,24)); d=ImageDraw.Draw(o)
for k,(n,t) in enumerate((('i1','Trek tanlangan'),('i2','Trek, dark'),('i3','Klip tanlangan'))):
    x=20+k*(W+20); d.text((x,16),t,font=F(24,1),fill=(255,)*3); o.paste(Image.open(n+'.png').convert('RGB').crop((0,36,W,1440)),(x,56))
o.save('/home/claude/wt/next/design/inspector_v1.png')
