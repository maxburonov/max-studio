import math,random
from playwright.sync_api import sync_playwright
rnd=random.Random(3)
def T(x,y,s,sz=11,c='#e6e6e8',w=400,a='start',ex=''): return f'<text x="{x:.1f}" y="{y:.1f}" font-size="{sz}" fill="{c}" font-weight="{w}" text-anchor="{a}" {ex}>{s}</text>'
def R(x,y,w,h,c,r=0,ex=''): return f'<rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{r}" fill="{c}" {ex}/>'
def mix(a,b,t):
    p=lambda c:[int(c[i:i+2],16) for i in(1,3,5)]; return '#'+''.join(f'{round(x+(y-x)*t):02x}' for x,y in zip(p(a),p(b)))
RED,TEAL,VIO,BLU,GRN='#e0382f','#0fa58a','#6a3df0','#1783ee','#25b23c'
def knob(x,y,r,v,c='#e9e9ec',body='#3b3b3e',arc=None):
    a=(v-.5)*4.7; o=f'<circle cx="{x}" cy="{y}" r="{r}" fill="{body}" stroke="#0b0b0c" stroke-width="1.5"/>'
    if arc:
        A=lambda t:(x+(r+3.5)*math.sin(t),y-(r+3.5)*math.cos(t)); s,e=A(-2.35),A(a); big=1 if a+2.35>math.pi else 0; f=A(2.35)
        o+=f'<path d="M{s[0]:.1f} {s[1]:.1f} A{r+3.5} {r+3.5} 0 1 1 {f[0]:.1f} {f[1]:.1f}" fill="none" stroke="#0d0d0e" stroke-width="2.6"/><path d="M{s[0]:.1f} {s[1]:.1f} A{r+3.5} {r+3.5} 0 {big} 1 {e[0]:.1f} {e[1]:.1f}" fill="none" stroke="{arc}" stroke-width="2.6"/>'
    return o+f'<path d="M{x+r*.3*math.sin(a):.1f} {y-r*.3*math.cos(a):.1f} L{x+r*.86*math.sin(a):.1f} {y-r*.86*math.cos(a):.1f}" stroke="{c}" stroke-width="2" stroke-linecap="round"/>'
def wave(x0,x1,my,h,seed,c,op=1,hits=False):
    r=random.Random(seed); t=[];b=[];x=x0
    while x<x1:
        u=(x-x0)/62
        a=math.exp(-((u*2)%1)*6) if hits else (abs(math.sin(u*2.6+seed))*abs(math.sin(u*.83+seed*2))*1.1+.05)*(1 if (u*.5+seed*.3)%2<1.7 else .05)
        a=min(1,a)*h*(.68+.32*r.random())+.4; t.append(f'{x:.1f},{my-a:.1f}'); b.append(f'{x:.1f},{my+a:.1f}'); x+=.6
    return f'<polygon points="{" ".join(t+b[::-1])}" fill="{c}" fill-opacity="{op}"/>'
def notes(x0,x1,y,h,seed,c):
    r=random.Random(seed); o='';x=x0+3;st=(x1-x0)/((x1-x0)//15)
    while x<x1-6: l=r.choice([1,1,2,3]); o+=R(x,y+r.randint(0,6)/6*(h-3),min(l*st-2.5,x1-x-3),2.6,c,1.3); x+=l*st
    return o
def btns(x,y,ls,w=20,h=18,bg='#39393c',c='#d4d4d8',on={}):
    o=R(x,y,w*len(ls),h,bg,5)
    for i,l in enumerate(ls):
        if l in on: o+=R(x+i*w,y,w,h,on[l],5)
        elif i: o+=R(x+i*w,y+4,1,h-8,'#232325')
        o+=T(x+i*w+w/2,y+h/2+3.8,l,10.5,'#fff' if l in on else c,700,'middle')
    return o
tr=[('Lead Vocal',BLU,'a',.78,[(0,.36),(.40,.985)]),('Kick',RED,'h',.63,[(0,.49),(.5,.985)]),('Bass',VIO,'n',.62,[(.24,.49),(.5,.985)]),('Piano',GRN,'n',.55,[(0,.49),(.5,.985)]),('Backs',TEAL,'a',.5,[(.5,.985)])]
W=1000; HX=270
def grid(y,h): return R(HX,y,W-HX,h,'#141415')+''.join(R(HX+i*(W-HX)/16,y,1,h,'#fff',0,f'fill-opacity="{.10 if i%4==0 else .04}"') for i in range(16))
def tracks():
    o=R(0,0,W,1180,'#0a0a0b'); y=0
    def head(l,t,s):
        return T(16,y+27,l,20,'#fff',800)+T(42,y+27,t,16,'#fff',700)+T(W-14,y+26,s,12.5,'#9c9ca2',400,'end')
    # A : quiet - dark clips, colour only in the content
    o+=head('A','Sokin','klip qora, rang faqat to‘lqin va notada'); y+=40
    for i,(n,c,k,v,cl) in enumerate(tr):
        H=66; o+=grid(y,H)+R(0,y,HX,H,'#262628' if i==0 else '#1d1d1f')
        o+=R(14,y+18,4,30,c,2)+T(30,y+28,n,14.5,'#fff' if i==0 else '#dedee2',600)+btns(HX-54,y+14,'MS')
        o+=R(30,y+45,HX-44,3,'#3a3a3d',1.5)+R(30,y+45,(HX-44)*v,3,'#a9a9af',1.5)+f'<circle cx="{30+(HX-44)*v}" cy="{y+46.5}" r="6" fill="#ededf0"/>'
        for a,b in cl:
            x0,x1=HX+a*(W-HX)+1,HX+b*(W-HX)-1; o+=R(x0,y+3,x1-x0,H-7,mix('#1b1b1d',c,.17),5)+R(x0,y+3,3,H-7,c,1.5)+T(x0+10,y+16,n,10,mix(c,'#ffffff',.55),600)
            cc=mix(c,'#ffffff',.18); o+=wave(x0+6,x1-3,y+39,19,i+1,cc,1,k=='h') if k!='n' else notes(x0+7,x1-2,y+23,34,i+4,cc)
        y+=H; o+=R(0,y-1,W,1,'#000')
    y+=18
    # B : label
    o+=head('B','Rangli yorliq','trek boshi to‘liq rangda, klip o‘sha rangda'); y+=40
    for i,(n,c,k,v,cl) in enumerate(tr):
        H=66; d=mix(c,'#000000',.18); o+=grid(y,H)+R(0,y,HX,H,'#202022')
        o+=R(0,y,150,H-1,d)+T(12,y+20,str(i+1),11,'#fff',700,'start','opacity=".7"')+T(12,y+43,n,16,'#fff',700)
        if i==0: o+=R(150,y,HX-150,H-1,'#303033')
        o+=btns(160,y+12,'MSR',19,18,on={'S':'#f2f2f4'} if False else {})+knob(HX-24,y+32,13,v)
        o+=R(160,y+42,57,6,'#0e0e0f',3)+R(160,y+42,57*v*.9,6,'#37d058',3)
        for a,b in cl:
            x0,x1=HX+a*(W-HX)+1,HX+b*(W-HX)-1; o+=R(x0,y+2,x1-x0,H-5,d,3)
            o+=wave(x0+3,x1-3,y+32,25,i+1,'#ffffff',.93,k=='h') if k!='n' else notes(x0+4,x1-2,y+10,H-24,i+4,'#ffffff')
        y+=H; o+=R(0,y-1,W,1,'#000')
    y+=18
    # C : compact; the header is the fader
    o+=head('C','Zich','trek boshining o‘zi fader, ekranga ko‘p trek sig‘adi'); y+=40
    for i,(n,c,k,v,cl) in enumerate(tr+[('Hats',RED,'h',.44,[(.24,.49),(.5,.985)]),('Synth',GRN,'n',.5,[(.5,.985)])]):
        H=42; o+=grid(y,H)+R(4,y+2,HX-8,H-4,'#19191b',6)+R(4,y+2,(HX-8)*v,H-4,mix('#222225',c,.42),6)+R(4+(HX-8)*v-3,y+2,3,H-4,'#fff',1.5)
        o+=T(16,y+26,n,14,'#fff',600)+T(HX-66,y+26,f'{(v-.75)*40:+.1f}'.replace('-','−'),11,'#c9c9ce',400,'end')+btns(HX-58,y+12,'MS',22,18,'#343437')
        for a,b in cl:
            x0,x1=HX+a*(W-HX)+1,HX+b*(W-HX)-1; o+=R(x0,y+2,x1-x0,H-4,mix(c,'#000000',.30),6)+R(x0,y+2,x1-x0,H-4,'none',6,f'stroke="{c}" stroke-width="1.4"')
            o+=wave(x0+5,x1-5,y+21,14,i+1,mix(c,'#ffffff',.72),1,k=='h') if k!='n' else notes(x0+6,x1-3,y+8,H-18,i+4,mix(c,'#ffffff',.72))
        y+=H
    return o,y+14
ch=[('Kick',RED,['Pro-Q 4','spiff','Max Comp'],.62,.7,.5),('Bass',VIO,['Kickstart 2','Max EQ'],.55,.6,.5),('Vocal',BLU,['Max EQ','Max Comp','Max Glow','Max Voice'],.72,.8,.5),('Piano',GRN,['Max EQ'],.48,.5,.34)]
def fader(x,y,h,v,cw=22):
    fy=y+h*(1-v); o=R(x-2,y,4,h,'#0a0a0b',2)
    for k in range(9): o+=R(x-17,y+k*h/8,6,1,'#5a5a5f')
    return o+R(x-cw/2,fy-17,cw,34,'#8e8e93',4)+R(x-cw/2,fy-17,cw,15,'#a5a5aa',4)+R(x-cw/2,fy-1,cw,2.2,'#fff')
def meter(x,y,w,h,v,n=2):
    o=''
    for k in range(n):
        ww=(w-2*(n-1))/n; xx=x+k*(ww+2); vv=v-.03*k; o+=R(xx,y,ww,h,'#0a0a0b',2)+R(xx,y+h*(1-vv),ww,h*vv,'#2fc750',2)
        if vv>.74: o+=R(xx,y+h*(1-vv),ww,h*(vv-.74),'#ff5a1f',2)
    return o
def slot(x,y,w,t,c=None,h=19): return R(x,y,w,h,c or '#19191b',4)+(T(x+w/2,y+h/2+4,t,11,'#fff' if c else '#77777c',500,'middle') if t else '')
def mixer():
    o=''; X=0; H=860; Y=52
    def head(l,t,s1,s2,w): return T(X+2,20,l,20,'#fff',800)+T(X+26,20,t,16,'#fff',700)+T(X+2,40,s1,12,'#9c9ca2')
    # A: name on top, slots from the top, the fader at the bottom, the space between is quiet
    w=84; o+=head('A','Tepadan','nom tepada, slotlar undan boshlanadi','',0)
    for i,(n,c,fx,v,m,p) in enumerate(ch):
        x=X+i*(w+2); o+=R(x,Y,w,H,'#2a2a2c' if i==0 else '#1f1f21',6)+R(x,Y,w,34,c,6)+R(x,Y+20,w,14,c)+T(x+w/2,Y+22,n,13,'#fff',700,'middle')
        y=Y+44
        for f in fx: o+=slot(x+5,y,w-10,f,'#3a3a3e'); y+=22
        o+=slot(x+5,y,w-10,'+')
        yy=Y+430; 
        for s,vv in((('Reverb',.5),('Delay',.3)) if i in(2,3) else ()): o+=R(x+5,yy,w-10,19,'#19191b',4)+R(x+5,yy,(w-10)*vv,19,'#4a4a4f',4)+T(x+11,yy+13.5,s,10.5,'#e6e6e9'); yy+=22
        o+=slot(x+5,yy,w-10,'+')
        o+=knob(x+w/2,Y+536,17,p)+T(x+w/2,Y+580,f'{(v-.7)*30:+.1f}'.replace('-','−'),12,'#fff',600,'middle')
        o+=fader(x+30,Y+594,206,v)+meter(x+54,Y+594,14,206,m)+btns(x+8,Y+820,'MS',34,24)
    X+=4*(w+2)+26
    # B: the meter runs over the whole height
    w=96; o+=head('B','Baland metr','metr butun bo‘y bo‘ylab, fader kalta','',0)
    for i,(n,c,fx,v,m,p) in enumerate(ch[:4]):
        x=X+i*(w+2); o+=R(x,Y,w,H,'#2a2a2c' if i==0 else '#1f1f21',6)
        o+=meter(x+w-19,Y+10,14,H-52,m)
        for k,l in enumerate(('0','6','12','24','40')): o+=T(x+w-23,Y+22+k*(H-80)/4.6,l,9,'#6f6f75',400,'end')
        iw=w-38; y=Y+10
        for k in range(12): o+=slot(x+5,y,iw,(fx[k].replace('Max ','').replace('Kickstart 2','Kickst.') if k<len(fx) else '+' if k==len(fx) else None),mix(c,'#000000',.35) if k<len(fx) else None); y+=22
        y+=10
        for k in range(5):
            s=(('Reverb','Delay') if i in(2,3) else ()); o+=slot(x+5,y,iw,s[k] if k<len(s) else '+' if k==len(s) else None,'#3f3f43' if k<len(s) else None); y+=22
        o+=knob(x+5+iw/2,y+26,16,p)+T(x+5+iw/2,y+66,f'{(v-.7)*30:+.1f}'.replace('-','−'),12,'#fff',600,'middle')+fader(x+10+iw/2,y+82,204,v)
        o+=btns(x+5,Y+H-86,'MS',iw/2,24)
        o+=R(x,Y+H-34,w,34,c,6)+R(x,Y+H-34,w,12,c)+T(x+w/2,Y+H-12,n,13,'#fff',700,'middle')
    X+=4*(w+2)+26
    # C: console
    w=88; o+=head('C','Pult','sendlar knob bo‘ladi, haqiqiy pultdek','',0)
    o+='<defs><linearGradient id="st" x1="0" x2="1"><stop offset="0" stop-color="#36373b"/><stop offset=".5" stop-color="#2c2d30"/><stop offset="1" stop-color="#232427"/></linearGradient></defs>'
    for i,(n,c,fx,v,m,p) in enumerate(ch):
        x=X+i*(w+1); o+=R(x,Y,w,H,'url(#st)',2)+R(x,Y,1,H,'#fff',0,'fill-opacity=".10"')
        y=Y+10; o+=R(x+5,y-4,w-10,8*21+6,'#111113',5)
        for k in range(8):
            if k<len(fx): o+=T(x+w/2,y+14,fx[k],11,'#f0f0f2',500,'middle')+f'<circle cx="{x+12}" cy="{y+10}" r="2.6" fill="#35d455"/>' if False else R(x+8,y,w-16,18,'#2d2d31',3)+f'<circle cx="{x+15}" cy="{y+9}" r="2.6" fill="#35d455"/>'+T(x+22,y+13,fx[k].replace('Kickstart 2','Kickstart'),10.5,'#f0f0f2',500)
            elif k==len(fx): o+=T(x+w/2,y+13,'+',12,'#77777c',400,'middle')
            y+=21
        y+=22
        L=['Reverb','Delay','Plate','Echo']; V=[(0,0,0,0),(.0,.0,0,0),(.5,.35,.2,0),(.4,0,0,.25)][i]
        for k in range(4):
            kx=x+24+(k%2)*40; ky=y+20+(k//2)*62; o+=knob(kx,ky,13,V[k],body='#1b1b1d',arc='#e8e8ec')+T(kx,ky+31,L[k],9.5,'#a9a9af' if V[k] else '#66666b',400,'middle')
        y+=136; o+=R(x+8,y,w-16,1,'#000')+knob(x+w/2,y+34,21,p,body='#1b1b1d',arc='#e8e8ec')+T(x+w/2,y+70,'Pan',9.5,'#a9a9af',400,'middle')
        y+=84; o+=btns(x+8,y,'MSR',24,24,'#1a1a1c')
        y+=38; hh=Y+H-52-y-12; o+=fader(x+32,y+12,hh-12,v,28)+meter(x+62,y+8,13,hh-4,m)
        o+=R(x+5,Y+H-42,w-10,34,'#f1f1ee',3)+R(x+5,Y+H-42,w-10,5,c,2)+T(x+w/2,Y+H-17,n,14,'#17171a',700,'middle')
    X+=4*(w+1)
    return R(-20,-10,2000,1200,'#0a0a0b')+o,X,Y+H+12
t,th=tracks(); m,mw,mh=mixer()
def page(b,w,h,p=0): return f'<html><body style="margin:0;background:#0a0a0b"><svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="{-p} {-p} {w} {h}" font-family="Inter,Liberation Sans,Arial">{b}</svg></body></html>'
P=[('t',page(t,W,int(th)),W,int(th)),('x',page(m,int(mw)+28,int(mh)+22,14),int(mw)+28,int(mh)+22)]
with sync_playwright() as p:
    b=p.chromium.launch(executable_path='/usr/bin/google-chrome',args=['--no-sandbox']); 
    for n,h,w,hh in P:
        pg=b.new_page(viewport={'width':w,'height':hh},device_scale_factor=2); pg.set_content(h); pg.screenshot(path=f'/tmp/mk/{n}_v.png'); print(n,w,hh)
    b.close()
