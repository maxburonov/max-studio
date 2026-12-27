from PIL import Image
import sys; DK=len(sys.argv)>1; import numpy as np, subprocess, base64
a=np.array(Image.open('/tmp/rt/'+('dk' if DK else 'hi')+'_mixer.png').convert('RGB')); b=np.array(Image.open('/tmp/rt/'+('dk' if DK else 'hi')+'_qfxtestpic.png').convert('RGB'))
Y0,Y1=190,1510
S=[7,8,9,10,11,12]
# clean the slot areas: each row takes the strip's own ground beside the slot
def clean(im,x0,x1,src,y0,y1): im[y0:y1,x0:x1]=im[y0:y1,src:src+1]
for i in S: clean(a,147+147*i+4,147+147*i+141,147+147*i+4,130+158,130+694)
clean(b,2,352,3,130+425,130+782)
pan=b[Y0:Y1,0:356]; lab=a[Y0:Y1,0:147]; st=a[Y0:Y1,147+147*7:147+147*13]
Image.fromarray(np.concatenate([pan,np.zeros((Y1-Y0,14,3),'uint8')+27,lab,st],1)).save('bg'+('d' if DK else 'g')+'.png')
W=356+14+147+147*6; H=Y1-Y0
MX=356+14+147
FX={7:[('Max Tape',1)],8:[('Max EQ',1),('Max Chorus',0)],9:[('Max EQ',1),('Max Compressor',1),('Max Voice',1),('Max Tape',0)],10:[('Max EQ',1),('MS Delay',1)],11:[('Max Verb',1),('Max EQ',1)],12:[('MS Delay',1)]}
SD={7:[],8:[('Reverb Bus',.6,'-14')],9:[('Reverb Bus',.64,'-12'),('Delay Bus',.42,'-20'),('Parallel',.8,'-6')],10:[('Reverb Bus',.74,'-8'),('Delay Bus',.52,'-15')],11:[],12:[('Reverb Bus',.4,'-22')]}
pw=lambda on:f'<svg class=p width=19 height=19 viewBox="0 0 12 12" fill=none stroke="#fff" stroke-opacity="{.95 if on else .45}" stroke-width=1.3><path d="M3.8 2.8a4.200 4.200 0 1 0 4.400 0M6 1v4.500"/></svg>'
def tile(n,on,x,y,w,h,v,wide): return f'<div class="t {"" if on else "off"} " style="left:{x}px;top:{y}px;width:{w}px;height:{h}px">{n}</div>'
import math
def send(n,l,d,x,y,w,h,wide):
    A=lambda t:math.radians(-225+270*t); P=lambda t,r:f"{12+r*math.cos(A(t)):.2f} {12+r*math.sin(A(t)):.2f}"
    k=f'<svg class=k width=24 height=24 viewBox="0 0 24 24" fill=none><circle cx=12 cy=12 r=7.6 fill="#6a6a6a"/><path d="M{P(0,9.6)}A9.6 9.6 0 1 1 {P(1,9.6)}" stroke="#161616" stroke-width=2.8 stroke-linecap=round /><path d="M{P(0,9.6)}A9.6 9.6 0 {int(l*270>180)} 1 {P(l,9.6)}" stroke="#ececec" stroke-width=2.8 stroke-linecap=round /><path d="M{P(l,2.4)}L{P(l,7)}" stroke="#fff" stroke-width=2.4 stroke-linecap=round /></svg>'
    return f'<div class=s style="left:{x}px;top:{y}px;width:{w}px;height:{h}px"><span>{n if wide else n.replace(" Bus","")}</span><em>{d}</em>{k}</div>'
def well(x,y,w,rows,pitch): return f'<div class=well style="left:{x}px;top:{y}px;width:{w}px;height:{rows*pitch+3}px">'+''.join(f'<u style="top:{k*pitch+1}px"></u>' for k in range(1,rows))+'</div>'
def plus(x,y,w,h): return f'<div class=a style="left:{x}px;top:{y}px;width:{w}px;height:{h}px">+</div>'
def page(v):
    o=''; P=27; off=130-Y0
    for k,i in enumerate(S):
        x=MX+147*k+5; w=134
        for top,rows,items,kind in ((157,14,FX[i],0),(557,5,SD[i],1)):
            y=top+off; o+=well(x,y,w,rows,P)
            for r,it in enumerate(items): o+=(tile(*it,x+2,y+r*P+2,w-4,P-2,v,0) if kind==0 else send(*it,x+2,y+r*P+2,w-4,P-2,0))
            o+=plus(x,y+len(items)*P+2,w,P-2) if len(items)<rows else ''
    P=27
    for lab,ly,top,rows,items,kind in (('Audio FX',440,456,5,FX[9],0),('Sends',628,642,4,SD[9],1)):
        x,w=6,342; y=top+off; o+=f'<div class=l style="left:9px;top:{ly+off-10}px">{lab}</div>'+well(x,y,w,rows,P)
        for r,it in enumerate(items): o+=(tile(*it,x+2,y+r*P+2,w-4,P-2,v,1) if kind==0 else send(*it,x+2,y+r*P+2,w-4,P-2,1))
        o+=plus(x,y+len(items)*P+2,w,P-2)
    css=('''*{box-sizing:border-box;margin:0}html{overflow:hidden}body{width:%dpx;height:%dpx;background:url(bgBGX.png);position:relative;font:14.5px "Liberation Sans",Arial;color:#fff}
div{position:absolute;white-space:nowrap}.well{background:#383838;border-radius:7px;box-shadow:inset 0 1px 2px #0005}.well u{position:absolute;left:6px;right:6px;height:1px;background:#ffffff0d}
.a{text-align:center;color:#a8a8a8;font-size:18px;line-height:24px}.l{color:#c0c0c0;font-size:14px}
.t{border-radius:5px;overflow:hidden;line-height:25px;text-align:center;font-size:14.5px}.t.w{text-align:left;padding-left:12px;line-height:28px;font-size:15.5px}.p{position:absolute;right:9px;top:4px}
.s{border-radius:5px;overflow:hidden;line-height:27px;font-size:14.500px;background:#2b2b2b}.s{background:#4a4a4a!important;line-height:25px!important}.s:after{display:none;content:'';position:absolute;left:8px;right:8px;bottom:3px;height:3px;border-radius:2px;background:#262626}.s i{position:absolute;z-index:2;left:8px;bottom:3px;height:3px;background:#e8e8e8;border-radius:2px}.s span{position:absolute;left:9px;text-shadow:0 1px 2px #0009}.k{position:absolute;right:3px;top:.5px}.s em{position:absolute;right:33px;font-style:normal;color:#dedede;font-size:13.500px}''').replace('BGX','d' if DK else 'g')%(W,H)
    css+=('.well{background:#141414}.t.off{background:#333!important;color:#8c8c8c!important}.s{background:#2a2a2a!important}.a{color:#8a8a8a}' if DK else '')
    css+={1:'.t{background:#17539c}.t.off{background:#555;color:#b4b4b4}',2:'.t{background:#4d4d4d;text-align:left;padding-left:14px;box-shadow:inset 5px 0 0 #1f7fe0}.t.off{background:#434343;color:#9c9c9c;box-shadow:inset 5px 0 0 #6a6a6a}.t.w{padding-left:16px}'}[v]
    open(f'p{v}.html','w').write(f'<!doctype html><meta charset=utf-8><style>{css}</style>{o}')
    subprocess.run(['google-chrome','--headless','--no-sandbox','--disable-gpu',f'--window-size={W},{H}',f'--screenshot=p{v}{'d' if DK else 'g'}.png',f'file:///tmp/sl/p{v}.html'],stderr=subprocess.DEVNULL)
page(1)
