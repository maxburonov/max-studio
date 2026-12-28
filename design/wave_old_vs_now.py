import numpy as np, wave, colorsys
from PIL import Image, ImageDraw, ImageFont
R='/home/user/max-studio/'
def load(p):
    w=wave.open(p); n=w.getnframes(); ch=w.getnchannels(); sw=w.getsampwidth(); raw=w.readframes(n)
    if sw==2: d=np.frombuffer(raw,'<i2').astype(np.float32)/32768
    elif sw==3:
        b=np.frombuffer(raw,np.uint8).reshape(-1,3); d=(b[:,0].astype(np.int32)|(b[:,1].astype(np.int32)<<8)|(b[:,2].astype(np.int8).astype(np.int32)<<16)).astype(np.float32)/8388608
    else: d=np.frombuffer(raw,'<i4').astype(np.float32)/2147483648
    return d.reshape(-1,ch)[:,0], w.getframerate()
def cols(d,a,b,n):
    e=np.linspace(a,b,n+1).astype(int); lo=np.zeros(n); hi=np.zeros(n)
    for c in range(n):
        s=d[e[c]:max(e[c]+1,e[c+1])+1]; lo[c]=s.min(); hi[c]=s.max()
    return lo,hi
def old(lo,hi,H,zoom=1.0):   # 0.1.145 fillWaveOutline: one anti-aliased outline through the column centres
    n=len(lo); S=4; mid=H/2; half=H/2
    y=lambda v: mid-np.clip(v*zoom,-1,1)*half
    top=y(hi); bot=y(lo); m=(top+bot)/2; thin=(bot-top)<1; top=np.where(thin,m-.5,top); bot=np.where(thin,m+.5,bot)
    pts=[(0,top[0])]+[(c+.5,top[c]) for c in range(n)]+[(n,top[-1]),(n,bot[-1])]+[(c+.5,bot[c]) for c in range(n-1,-1,-1)]+[(0,bot[0])]
    im=Image.new('L',(n*S,H*S),0); ImageDraw.Draw(im).polygon([(x*S,yy*S) for x,yy in pts],fill=255)
    return np.asarray(im.resize((n,H),Image.BOX)).astype(np.float32)/255
def new(lo,hi,H,zoom=1.0):   # 0.1.172+ crisp: whole pixels, every column on its own
    n=len(lo); mid=H/2; half=H/2; a=np.zeros((H,n),np.float32)
    for c in range(n):
        t=round(mid-min(1,max(-1,hi[c]*zoom))*half); b=round(mid-min(1,max(-1,lo[c]*zoom))*half)
        if b-t<1: t=int(mid); b=t+1
        a[max(0,int(t)):min(H,int(b)),c]=1
    return a
def hsv(h,s,v): return np.array(colorsys.hsv_to_rgb(h,s,v))*255
body=np.array([0x2f,0x7d,0xe1],float); h,s,v=colorsys.rgb_to_hsv(*(body/255)); ink=hsv(h,min(.22,s*.3),.98)
def clip(mask): return (body[None,None,:]*(1-mask[...,None])+ink[None,None,:]*mask[...,None]).astype(np.uint8)
F=lambda z:ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',z)
f=lambda z:ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',z)
W,H=1800,150
dr,sr=load(R+'tracktion_engine/examples/DemoRunner/resources/drum_loop.wav'); sy,sr2=load(R+'tracktion_engine/examples/DemoRunner/resources/synth_loop.wav')
rows=[("Baraban loop, butun klip",dr,0,len(dr)),("Baraban, yaqinlashtirilgan (0.35 s)",dr,int(.02*sr),int(.37*sr)),("Sintezator, yaqinlashtirilgan (0.06 s)",sy,int(.5*sr2),int(.56*sr2))]
pad=40; out=Image.new('RGB',(pad*3+W*2, 150+len(rows)*(H+56)+470),(20,20,20)); d=ImageDraw.Draw(out)
d.text((pad,24),"Waveform chizilishi: oldingi va hozirgi",font=F(34),fill=(236,236,239))
d.text((pad,72),"Bir xil audio, bir xil o'lcham (Retina piksellarida). Kodning o'zidan qayta chizildi: 0.1.145 dagi fillWaveOutline va hozirgi (0.1.172 dan) 'crisp' rejimi.",font=f(19),fill=(150,150,158))
d.text((pad,112),"OLDINGI  (0.1.171 gacha): silliq, tekislangan kontur",font=F(22),fill=(0,210,106)); d.text((pad*2+W,112),"HOZIRGI  (0.1.172 dan): butun piksellar, har ustun alohida",font=F(22),fill=(255,90,31))
y=150; keep=None
for i,(t,sig,a,b) in enumerate(rows):
    lo,hi=cols(sig,a,b,W); z=0.95/max(abs(lo).max(),abs(hi).max())
    A=clip(old(lo.copy(),hi.copy(),H,z)); B=clip(new(lo,hi,H,z))
    d.text((pad,y),t,font=f(18),fill=(180,180,187)); y+=28
    out.paste(Image.fromarray(A),(pad,y)); out.paste(Image.fromarray(B),(pad*2+W,y)); y+=H+28
    if i==1: keep=(A,B)
d.text((pad,y),"8 marta kattalashtirilgan bo'lak (yuqoridagi ikkinchi qatordan)",font=f(18),fill=(180,180,187)); y+=28
for k,M in enumerate(keep):
    cr=Image.fromarray(M[20:70, 300:525]).resize((225*8,50*8),Image.NEAREST); out.paste(cr,(pad+k*(W+pad),y))
out.save('wave_old_vs_now.png'); print(out.size)
