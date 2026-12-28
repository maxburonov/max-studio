from PIL import Image, ImageDraw, ImageFont
import numpy as np, subprocess, math
F=lambda s,b=0: ImageFont.truetype('/usr/share/fonts/truetype/liberation/LiberationSans-%s.ttf'%('Bold' if b else 'Regular'),s)
W=306; TOP=590; SH=1138; H=TOP+SH; P=27
def strip(a,x0):
    s=a[207:1507,x0:x0+147]; cut=81+7*P
    return np.concatenate([s[:cut],s[cut+162:]],0)
def make(name,dark):
    t='d' if dark else 'g'
    a=np.array(Image.open(f'/tmp/rt/n_m{t}.png').convert('RGB')); i=np.array(Image.open(f'/tmp/rt/n_i{t}.png').convert('RGB'))
    o=np.zeros((H,W,3),'uint8'); o[:TOP]=i[100+204,8]; o[TOP:]=a[400,1466]
    o[TOP:,3:150]=strip(a,1467); o[TOP:,156:303]=strip(a,1762)
    Image.fromarray(o).save(name+'_bg.png')
    b,off,sbg=('#363636','#333','#2a2a2a') if dark else ('#5e5e5e','#555','#4d4d4d')
    h=f'''<!doctype html><meta charset=utf-8><style>*{{box-sizing:border-box;margin:0}}html{{overflow:hidden}}body{{width:{W}px;height:{H}px;background:url({name}_bg.png);position:relative;color:#eee;font:15px "Liberation Sans"}}div{{position:absolute;white-space:nowrap;text-align:center}}
.c{{left:5px;width:296px;border-radius:10px;background:rgba(0,0,0,.22)}}.h{{left:13px;font-weight:bold;font-size:16px}}.l{{left:14px;line-height:26px;text-align:left}}.v{{right:13px;line-height:26px;color:#cfcfcf}}
.k{{height:26px;line-height:26px;border-radius:6px;background:{b}}}.k span{{position:absolute;color:#cfcfcf}}.t{{background:#17539c;border-radius:5px;line-height:25px;height:25px;width:132px;font-size:14.5px;color:#fff}}.o{{background:{off};color:#a4a4a4}}
.s{{background:{sbg};border-radius:5px;line-height:25px;height:25px;width:132px;font-size:14.5px;text-align:left;padding-left:8px}}.s em{{position:absolute;right:31px;font-style:normal;font-size:13px;color:#d0d0d0}}.s svg{{position:absolute;right:3px;top:.5px}}</style>'''
    S=lambda v,y,w=124,r=13:f'<div class=k style="right:{r}px;top:{y}px;width:{w}px">{v}<span style="left:9px">−</span><span style="right:9px">+</span></div>'
    D=lambda v,y,w=124,r=13:f'<div class=k style="right:{r}px;top:{y}px;width:{w}px;text-align:left;padding-left:10px">{v}<svg style="position:absolute;right:8px;top:10px" width=11 height=7 viewBox="0 0 11 7" fill=none stroke="#d0d0d0" stroke-width=2><path d="M1 1l4.5 4.5L10 1"/></svg></div>'
    L=lambda t,y:f'<div class=l style="top:{y}px">{t}</div>'
    h+='<div style="left:13px;top:17px;width:13px;height:13px;border-radius:7px;background:#1f7fe0"></div><div style="left:34px;top:10px;font-weight:bold;font-size:19px">Vocals</div>'
    h+=f'<div class=k style="right:13px;top:10px;width:92px;border-radius:13px;font-size:13.5px;font-weight:bold;color:#c8c8c8">Audio track</div>'
    y=76; h+='<div class=h style="top:50px">Clip</div><div class=v style="top:47px;font-size:13.5px;color:#b0b0b0">Lead Vox 3 · 10.0 s</div>'+f'<div class=c style="top:{y}px;height:320px"></div>'
    for k,t in enumerate(('Mute','Loop','Reverse')): h+=f'<div class=k style="left:{13+k*95}px;top:{y+8}px;width:90px;font-weight:bold;font-size:14px;color:#dcdcdc">{t}</div>'
    r=lambda n:y+8+34*n
    h+=L('Quantize',r(1))+D('1/16',r(1))+L('Q-Swing',r(2))+S('0 %',r(2))+L('Transpose',r(3))+S('+2',r(3))+L('Fine tune',r(4))+S('0 ct',r(4))+L('Follow tempo',r(5))+D('On',r(5))
    h+=L('Gain',r(6))+f'<div style="left:120px;top:{r(6)+10}px;width:104px;height:6px;border-radius:3px;background:#222"></div><div style="left:120px;top:{r(6)+10}px;width:70px;height:6px;border-radius:3px;background:#dcdcdc"></div><div style="left:181px;top:{r(6)+4}px;width:18px;height:18px;border-radius:9px;background:#f0f0f0"></div><div class=v style="top:{r(6)}px">+3.0</div>'
    h+=L('Delay',r(7))+S('0 ms',r(7))+L('Fade in / out',r(8))+S('20',r(8),78,97)+S('60',r(8),78)
    y=432; h+='<div class=h style="top:406px">Track</div>'+f'<div class=c style="top:{y}px;height:148px"></div>'
    h+=L('Icon',r(0))+f'<div class=k style="right:13px;top:{r(0)}px;width:44px;background:#1f7fe0"><svg width=16 height=18 viewBox="0 0 16 18" fill=none stroke="#fff" stroke-width=1.6 style="margin-top:4px"><rect x=5 y=1 width=6 height=10 rx=3 /><path d="M2 8a6 6 0 0 0 12 0M8 14v3"/></svg></div>'
    h+=L('Freeze',r(1))+D('Off',r(1))+L('Group',r(2))+D('None',r(2))+L('Monitoring',r(3))
    for k,t in enumerate(('Auto','On','Off')): h+=f'<div class=k style="right:{13+(2-k)*42}px;top:{r(3)}px;width:{40}px;font-size:13.5px;{"background:#d8d8d8;color:#222;" if k==0 else ""}">{t}</div>'
    A=lambda t:math.radians(-225+270*t); Q=lambda t,r:f"{12+r*math.cos(A(t)):.2f} {12+r*math.sin(A(t)):.2f}"
    for k,(n,on) in enumerate((('Max EQ',1),('Max Compressor',1),('Max Voice',1),('Max Tape',0))): h+=f'<div class="t {"" if on else "o"}" style="left:11px;top:{TOP+82+k*P}px">{n}</div>'
    for k,(n,l,d) in enumerate((('Reverb',.5,'-12'),('Delay',.36,'-20'))):
        kn=f'<svg width=24 height=24 viewBox="0 0 24 24" fill=none><circle cx=12 cy=12 r=7.6 fill="#6a6a6a"/><path d="M{Q(0,9.6)}A9.6 9.6 0 1 1 {Q(1,9.6)}" stroke="#161616" stroke-width=2.8 /><path d="M{Q(0,9.6)}A9.6 9.6 0 0 1 {Q(l,9.6)}" stroke="#ececec" stroke-width=2.8 /><path d="M{Q(l,2.4)}L{Q(l,7)}" stroke="#fff" stroke-width=2.4 /></svg>'
        h+=f'<div class=s style="left:11px;top:{TOP+320+k*P}px">{n}<em>{d}</em>{kn}</div>'
    open(name+'.html','w').write(h)
    subprocess.run(['google-chrome','--headless','--no-sandbox','--disable-gpu',f'--window-size={W},{H}',f'--screenshot={name}.png',f'file:///tmp/sl/{name}.html'],stderr=subprocess.DEVNULL)
make('w1',0); make('w2',1)
o=Image.new('RGB',(2*W+60,H+70),(24,24,24)); d=ImageDraw.Draw(o)
for k,(n,t) in enumerate((('w1','Inspector'),('w2','Dark tema'))):
    x=20+k*(W+20); d.text((x,18),t,font=F(24,1),fill=(255,)*3); o.paste(Image.open(n+'.png').convert('RGB'),(x,60))
o.save('/home/claude/wt/next/design/inspector_v6.png')
