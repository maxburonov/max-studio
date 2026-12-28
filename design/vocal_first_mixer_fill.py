import math,random
from playwright.sync_api import sync_playwright
def T(x,y,s,sz=11,c='#e6e6e8',w=400,a='start',ex=''): return f'<text x="{x}" y="{y}" font-size="{sz}" fill="{c}" font-weight="{w}" text-anchor="{a}" {ex}>{s}</text>'
def R(x,y,w,h,c,r=0,ex=''): return f'<rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{r}" fill="{c}" {ex}/>'
def crop(img,sx,sy,w,h,x,y):
    return f'<svg x="{x}" y="{y}" width="{w}" height="{h}" viewBox="{sx} {sy} {w} {h}"><image href="{img}" width="1600" height="1000"/></svg>'
BL='#1b7bd0'; GR='#22a834'
def arrange():
    rnd=random.Random(5); o=[f'<image href="a.png" width="1600" height="1000"/>']
    X0=581; W=764; BAR=W/16
    bx=lambda b: X0+(b-13)*BAR
    o.append(R(241,124,1104,839,'#131314'))
    o.append(R(241,124,340,839,'#1d1d1e'))
    # ruler
    o.append(R(X0,124,W,42,'#1b1b1c'))
    for b in range(13,29):
        x=bx(b); big=b%2==1
        o.append(R(x,140 if big else 152,1,26 if big else 14,'#55555a'))
        if big: o.append(T(x+6,150,b,11,'#f0f0f0',600)); o.append(T(x+6,162,f'0:{int((b-13)*1.714+20.57):02d}',9.5,'#8b8b90'))
        for q in (1,2,3): o.append(R(x+q*BAR/4,161,1,5,'#3c3c40'))
    # song map (the whole song, the seen part framed)
    o.append(R(241,166,1104,24,'#1a1a1b')); o.append(T(267,182,'Song',11,'#c9c9cc'))
    secs=[('Intro',4,0),('Verse 1',12,1),('Pre',4,2),('Chorus',8,3),('Verse 2',12,1),('Pre',4,2),('Chorus',8,3),('Bridge',8,1.5),('Chorus',12,3),('Outro',4,0)]
    tot=sum(s[1] for s in secs); x=X0+2; lum={0:'#2a2a2c',1:'#343437',1.5:'#3d3d41',2:'#4b4b50',3:'#7b7b82'}; pos=0
    for n,l,k in secs:
        w=l/tot*(W-4); o.append(R(x,170,w-2,16,lum[k],3))
        if w>44: o.append(T(x+w/2-1,181.5,n,9.5,'#101011' if k==3 else '#c4c4c8',600,'middle'))
        x+=w
    a=X0+2+12/tot*(W-4); o.append(f'<rect x="{a-1:.1f}" y="168" width="{16/tot*(W-4)+1:.1f}" height="20" rx="4" fill="none" stroke="#ffffff" stroke-width="1.6"/>')
    # sections
    S=[('Verse 1',13,17,0.0,'#343437','#d6d6da'),('Pre-chorus',17,21,0.035,'#4b4b50','#ececef'),('Chorus',21,29,0.085,'#8a8a92','#0e0e0f')]
    o.append(R(241,191,1104,26,'#19191a')); o.append(T(267,208,'Sections',11,'#ececee'))
    for n,b0,b1,al,c,tc in S:
        o.append(R(bx(b0),217,(b1-b0)*BAR,746,'#ffffff',0,f'fill-opacity="{al}"'))
        o.append(R(bx(b0)+1,193,(b1-b0)*BAR-2,22,c,4)); o.append(T(bx(b0)+10,208,n,11.5,tc,700)); o.append(T(bx(b1)-10,208,f'{b1-b0} bars',9.5,tc,500,'end','opacity=".7"'))
    for b in range(13,29):
        o.append(R(bx(b),217,1,746,'#fff',0,'fill-opacity=".10"'))
        for q in (1,2,3): o.append(R(bx(b)+q*BAR/4,217,1,746,'#fff',0,'fill-opacity=".03"'))
    for b in (17,21): o.append(R(bx(b)-.5,191,1.6,772,'#fff',0,'fill-opacity=".34"'))
    # --- lead vocal
    VY=220; VH=184
    o.append(R(241,VY,340,VH,'#202021'))
    o.append(crop('a.png',268,912,312,50,268,VY+3)); o.append(R(316,VY+6,150,20,'#1f1f20'))
    o.append(R(241,VY,340,VH,'#fff',0,'fill-opacity=".06"')); o.append(R(241,VY,6,VH,BL)); o.append(T(317,VY+22,'Lead Vocal',14,'#ffffff',600)); o.append(T(257,VY+42,'1',11,'#a5a5a9',400,'middle'))
    cx=317
    for n,w,on in (('Pitch line',68,1),('Breaths',58,1),('S sounds',62,1)):
        o.append(R(cx,VY+66,w,20,'#4a4a4e' if on else '#2c2c2e',5)); o.append(T(cx+w/2,VY+80,n,10.5,'#fff',600,'middle')); cx+=w+6
    o.append(T(317,VY+113,'2 notes off',12,'#ff4d4d',700)); o.append(T(388,VY+113,'· 5 breaths · key Cm',11,'#a5a5a9'))
    o.append(R(317,VY+128,112,22,'#3a3a3d',6)); o.append(T(373,VY+143,'Next note off  ›',11,'#ececee',600,'middle'))
    for k,n in enumerate(('G4','Eb4','C4','G3')):
      if k: o.append(T(572,VY+42+k*36,n,9,'#77777c',400,'end'))
    clips=[(13.0,16.75),(17.0,20.8),(21.0,28.9)]
    offs=[(14.55,'−38'),(19.3,'+31'),(25.6,'−44')]
    scale=[-5,-3,-2,0,2,3,5,7]
    ny=lambda p: VY+146-(p+5)*8.6
    for ci,(c0,c1) in enumerate(clips):
        x0,x1=bx(c0)+1,bx(c1); cy=VY+3; ch=VH-6
        o.append(f'<clipPath id="c{ci}"><rect x="{x0:.1f}" y="{cy}" width="{x1-x0:.1f}" height="{ch}" rx="5"/></clipPath><g clip-path="url(#c{ci})">')
        o.append(R(x0,cy,x1-x0,ch,'#0f4f8d')); o.append(R(x0,cy,x1-x0,17,'#1b7bd0'))
        o.append(T(x0+8,cy+12.5,['Lead Verse','Lead Pre','Lead Chorus'][ci],10.5,'#fff',700))
        # words
        t=c0+.12; words=[]; phrase=0
        while t<c1-.3:
            if phrase>=5+rnd.randint(0,2): words.append(('b',t+.05,.2,0)); t+=.38; phrase=0; continue
            d=rnd.choice([.25,.25,.375,.5]); d=min(d,c1-.12-t)
            p=rnd.choice(scale[1:6] if ci==0 else scale[2:7] if ci==1 else scale[3:])
            words.append(('n',t,d-.03,p)); 
            if rnd.random()<.2: words.append(('s',t-.01,.06,0))
            t+=d; phrase+=1
        mid=VY+103; top=[];bot=[]
        amp0=[.55,.68,.95][ci]; px=x0
        while px<x1:
            b=13+(px-X0)/BAR; a=.02
            for k,s,d,p in words:
                if k=='n' and s<=b<=s+d: u=(b-s)/d; a=max(a,min(1,u*9)*min(1,(1-u)*5)*(.62+.38*math.sin(3.1*u+p)))
                if k=='b' and s<=b<=s+d: a=max(a,.10)
                if k=='s' and s<=b<=s+d: a=max(a,.55)
            a*=amp0*(.72+.28*rnd.random())*62; top.append(f'{px:.1f},{mid-a:.1f}'); bot.append(f'{px:.1f},{mid+a:.1f}'); px+=.6
        o.append(f'<polygon points="{" ".join(top+bot[::-1])}" fill="#4ba3ee" fill-opacity=".62"/>')
        for k,s,d,p in words:
            x=bx(s); w=d*BAR
            if k=='b':
                o.append(R(x-2,cy+17,w+4,ch-17,'#06294b',0,'fill-opacity=".75"'))
                o.append(f'<path d="M{x:.1f} {VY+169} q{w/2:.1f} -9 {w:.1f} 0" stroke="#bfe0ff" stroke-width="1.5" fill="none"/>')
            if k=='s': o.append(R(x-1,VY+164,3,9,'#ffffff',1.5))
        prev=None
        for k,s,d,p in words:
            if k=='b': prev=None
            if k!='n': continue
            off=next((c for t,c in offs if s<=t<s+d+.03),None)
            dy=0 if not off else (7 if off[0]=='−' else -7)
            y=ny(p); xa,xb=bx(s),bx(s+d); col='#ff4242' if off else '#ffffff'
            if off: o.append(R(xa-2,y-4,xb-xa+4,8,'none',4,'stroke="#fff" stroke-opacity=".65" stroke-dasharray="2.5 2"'))
            pts=[]
            n=int((xb-xa)/.8)+1
            for i in range(n+1):
                u=i/n; e=y+dy+(1.5*math.sin(u*(xb-xa)*.75)*max(0,u-.35)*1.7)-(1-min(1,u*6))*(-4)
                pts.append(f'{xa+(xb-xa)*u:.1f},{e:.1f}')
            if prev and not off and not prev[2]: o.append(f'<path d="M{prev[0]:.1f} {prev[1]:.1f} L{pts[0].replace(","," ")}" stroke="#fff" stroke-width="1.1" stroke-opacity=".55"/>')
            o.append(f'<polyline points="{" ".join(pts)}" fill="none" stroke="#06203a" stroke-opacity=".55" stroke-width="5" stroke-linecap="round"/><polyline points="{" ".join(pts)}" fill="none" stroke="{col}" stroke-width="{3 if off else 2.3}" stroke-linecap="round" stroke-linejoin="round"/>')
            if off:
                yy=y+(24 if dy>0 else -20); mx=(xa+xb)/2
                o.append(R(mx-17,yy-9,34,15,'#e02424',7.5)); o.append(T(mx,yy+2,off+' c',9.5,'#fff',700,'middle'))
            prev=(xb,y+dy,bool(off))
        o.append('</g>')
    o.append(R(241,VY+VH,1104,2,'#000'))
    # --- other tracks
    y=VY+VH+2
    rows=[('Double',BL,'Vocals','aud',[(17,20.8),(21,28.9)]),('Backs',BL,'Vocals','aud',[(21,28.9)]),('Drums',GR,'Drums','dr',[(13,17),(17,21),(21,29)]),('808',GR,'808','bass',[(15,17),(17,21),(21,29)]),
          ('Piano',GR,'Synth','ch',[(13,21),(21,29)]),('Synth',GR,'Synth','ch',[(21,29)]),('Guitar',BL,'808','aud',[(13,21),(21,28.9)]),('Pad',GR,'Synth','pad',[(17,21),(21,29)]),('Strings',GR,'Synth','pad',[(21,29)])]
    src={'Vocals':909,'Drums':351,'808':785,'Synth':847}; H=61
    for k,(n,c,s,kind,cl) in enumerate(rows):
        hh=min(H,962-y)
        if hh<20: break
        o.append(f'<clipPath id="r{k}"><rect x="241" y="{y}" width="1104" height="{hh}"/></clipPath><g clip-path="url(#r{k})">')
        o.append(R(241,y,340,H,'#212122')); o.append(crop('a.png',241,src[s],339,54 if s=='Vocals' else 61,241,y))
        if s!='Drums':
            o.append(R(316,y+7,150,22,'#212122')); o.append(T(317,y+24,n,13,'#e8e8ea')); o.append(R(249,y+20,17,22,'#212122')); o.append(T(257,y+34,k+2,11,'#a5a5a9',400,'middle')); o.append(R(478,y+7,98,14,'#212122'))
            if c==BL and s=='808': # icon colour stays with the track
                o.append(R(241,y,6,H,BL)); o.append(f'<g style="filter:hue-rotate(76deg) saturate(1.2)">'+crop('a.png',270,src[s]+8,42,46,270,y+8)+'</g>')
        else: o.append(R(249,y,4,0,'#000'))
        dim=c if c!=BL else BL
        for (b0,b1) in cl:
            x0,x1=bx(b0)+1,bx(b1)-1; o.append(R(x0,y+3,x1-x0,H-6,dim,4)); o.append(T(x0+6,y+14,n,10,'#fff',700))
            if kind=='aud':
                tp=[];bt=[];px=x0+2; my=y+36
                while px<x1-1:
                    u=(px-X0)/BAR; a=(abs(math.sin(u*5.1+k))*abs(math.sin(u*1.7+k*2))+.06)*16*(.65+.35*rnd.random())
                    if (u*1.0+k*.3)%2>1.72: a=.5
                    tp.append(f'{px:.1f},{my-a:.1f}');bt.append(f'{px:.1f},{my+a:.1f}');px+=.7
                o.append(f'<polygon points="{" ".join(tp+bt[::-1])}" fill="#d3eaff" fill-opacity=".88"/>')
            else:
                b=b0
                while b<b1-.01:
                    xx=bx(b)
                    if kind=='dr':
                        for q in range(16):
                            f=q/16*BAR
                            if q%2==0: o.append(R(xx+f+1.5,y+24,1.8,2.4,'#e3ffe6'))
                            if q in(0,6,10): o.append(R(xx+f+1.5,y+48,2.4,2.6,'#e3ffe6'))
                            if q in(4,12): o.append(R(xx+f+1.5,y+36,2.4,2.6,'#e3ffe6'))
                    elif kind=='bass':
                        for q,l,p in((0,5,0),(6,3,0),(10,5,int(b)%3)): o.append(R(xx+q/16*BAR+1.5,y+42-p*6,l/16*BAR,3,'#e3ffe6',1))
                    elif kind=='ch':
                        r=[0,-2,3,1][int(b)%4]
                        for p in(0,4,7,12): o.append(R(xx+2,y+46-(p+r)*1.5-3,BAR*.86,2,'#e3ffe6',1))
                    elif int(b-b0)%2==0:
                        r=[0,3,1,4][int((b-b0)/2)%4]
                        for p in(0,5,9): o.append(R(xx+2,y+46-(p+r)*1.8,BAR*2-5,2,'#e3ffe6',1))
                    b+=1
        o.append(R(241,y+H-1,1104,1,'#0c0c0d')); o.append('</g>'); y+=H
    o.append(R(580,124,1,839,'#000'))
    # playhead
    p=bx(22.35); o.append(R(p-.6,152,1.4,811,'#fff')); o.append(f'<path d="M{p-6} 143 h12 v9 l-6 7 l-6 -7z" fill="#d8d8dc"/>')
    o.append(R(470,33,155,27,'#0e1010')); [o.append(T(xx,54,t,22,'#f2f2f2',400,'end')) for xx,t in((489,'22'),(524,'2'),(560,'2'),(621,'1'))]; o.append(R(436,61,115,17,'#0e1010')); o.append(T(438,75,'00:00:36.600',16.5,'#d8d8da'))
    # covers of the inspector's names
    o.append(R(4,100,228,24,'#222223')); o.append(f'<circle cx="14.500" cy="110" r="4.500" fill="{BL}"/>'); o.append(T(25,114.5,'Lead Vocal',13,'#fff',700)); o.append(R(150,101,75,18,'#38383a',5)); o.append(T(187,113.5,'Audio track',10.5,'#b9b9bd',600,'middle'))
    o.append(R(4,124,228,14,'#1f1f20')); o.append(T(25,135,'3 clips',10.5,'#8b8b90')); o.append(R(4,264,228,40,'#19191a')); o.append(T(10,278,'Input',10.5,'#d0d0d3')); o.append(T(225,278,'Input 1',10.5,'#a5a5a9',400,'end')); o.append(T(10,298,'Output',10.5,'#d0d0d3')); o.append(T(225,298,'Master',10.5,'#a5a5a9',400,'end'))
    o.append(R(4,410,228,48,'#1f1f20')); o.append(T(6,421,'FX',10,'#77777c'))
    o.append(R(4,425,228,14,'#174f9e',3)); o.append(T(118,435.5,'Max EQ',10.5,'#fff',500,'middle')); o.append(R(4,441,228,14,'#174f9e',3)); o.append(T(118,451.5,'Max Comp',10.5,'#fff',500,'middle')); o.append(R(4,457,228,14,'#161617',3)); o.append(T(118,468,'+',10.5,'#88888c',400,'middle'))
    o.append(R(80,952,80,20,'#1e1e1f')); o.append(T(118,966,'Lead Vocal',11,'#fff',600,'middle'))
    return ''.join(o)
def mixer():
    o=[f'<image href="m.png" width="1600" height="1000"/>']
    N=['Drums','Kick','Clap','Hat Closed','Hat Open','Snare','Perc','808','Synth','Vocals','Vocal Ad-libs','Reverb Bus','Delay Bus']
    inst=['','Sampler']+['Sampler']*6+['4OSC','','','','']
    fx=[['Max G-Bus','Max Tape'],['Max EQ','Max Comp'],['Max EQ'],['Max EQ'],[],['Max EQ','Max A-Type','Max Comp'],[],['Max EQ','Max Glow','Max Comp'],['Max EQ','Max Glow'],['Max Breath','Max EQ','Max Comp','Max Glow','Max Voice'],['Max EQ','Max Comp'],['Max Verb','Max EQ'],['Delay']]
    snd=[[],[],[('Reverb',.45)],[],[],[('Reverb',.4)],[('Delay',.3)],[],[('Reverb',.35)],[('Reverb',.5),('Delay',.35)],[('Reverb',.6),('Delay',.5)],[],[]]
    # bumps: centre 0..1 (20 Hz..20 kHz log), width, height
    sp=[[(.2,.07,.8),(.45,.2,.5),(.8,.12,.6)],[(.17,.05,.95),(.32,.12,.35),(.62,.05,.3)],[(.55,.1,.8),(.75,.12,.5)],[(.85,.08,.85)],[(.8,.11,.8)],[(.34,.05,.6),(.6,.17,.65)],[(.48,.12,.7)],[(.14,.07,1.),(.3,.1,.4)],[(.45,.17,.7),(.65,.12,.45)],[(.42,.09,.65),(.58,.1,.8),(.78,.08,.5)],[(.6,.13,.65),(.8,.07,.45)],[(.55,.23,.55)],[(.5,.18,.5)]]
    sel=1
    f=lambda b,u: max(0,min(1,sum(h*math.exp(-((u-c)/w)**2/2) for c,w,h in b)*(1+.05*math.sin(u*70)+.035*math.sin(u*131))))
    o.append(R(0,141,98,378,'#161617'))
    for t,y in (('Spectrum',188),('Instrument',252),('Audio FX',270),('Sends',446)): o.append(T(92,y+4,t,11,'#b4b4b8',400,'end'))
    o.append('<clipPath id="mx"><rect x="98" y="0" width="1237" height="1000"/></clipPath><g clip-path="url(#mx)">')
    for i,n in enumerate(N):
        x=98+98*i; bg='#2c2c2d' if i==sel else '#212122'
        o.append(R(x+1,142,94,378,bg))
        gx,gy,gw,gh=x+4,147,88,84
        o.append(R(gx,gy,gw,gh,'#0e0e0f',4))
        for u in (.23,.565,.9): o.append(R(gx+u*gw,gy,1,gh,'#232325'))
        K=[(j/88) for j in range(89)]; base=gy+gh-2
        pts=' '.join(f'{gx+u*gw:.1f},{base-f(sp[i],u)*(gh-16):.1f}' for u in K)
        o.append(f'<g clip-path="inset(0)"><polygon points="{gx},{base} {pts} {gx+gw},{base}" fill="{"#b9b9bf" if i==sel else "#77777d"}" fill-opacity="{.95 if i==sel else .75}"/></g>')
        if i!=sel:
            q=' '.join(f'{gx+u*gw:.1f},{base-f(sp[sel],u)*(gh-16):.1f}' for u in K)
            o.append(f'<polyline points="{q}" fill="none" stroke="#fff" stroke-opacity=".38" stroke-width="1"/>')
            both=[(u,min(f(sp[i],u),f(sp[sel],u))) for u in K]
            if i==7:
                hot=[(u,v) for u,v in both if v>.38]
                pp=' '.join(f'{gx+u*gw:.1f},{base-v*(gh-16):.1f}' for u,v in hot)
                o.append(f'<polygon points="{gx+hot[0][0]*gw:.1f},{base} {pp} {gx+hot[-1][0]*gw:.1f},{base}" fill="#ff3030"/>')
                o.append(T(gx+gw-5,gy+12,'55–80 Hz',9.5,'#ff5a5a',700,'end'))
        else: o.append(f'<rect x="{gx+.5}" y="{gy+.5}" width="{gw-1}" height="{gh-1}" rx="4" fill="none" stroke="#fff" stroke-opacity=".5"/>')
        sy=lambda k,b: b+k*18
        E='#19191a' if i!=sel else '#222223'
        def slot(y,t=None,c=None):
            o.append(R(x+4,y,88,15.5,c or E,3,'' if c else 'stroke="#000" stroke-opacity=".35" stroke-width=".6"'))
            if t: o.append(T(x+48,y+11.6,t,10.5,'#fff' if c else '#8d8d92',500,'middle'))
        if inst[i]: slot(244,inst[i],'#0f7c2c')
        else: slot(244)
        for k in range(9): slot(sy(k,262),*( (fx[i][k],'#174f9e') if k<len(fx[i]) else ('+',None) if k==len(fx[i]) else (None,None)))
        for k in range(4):
            y=sy(k,438)
            if k<len(snd[i]):
                nme,v=snd[i][k]; o.append(R(x+4,y,88,15.5,'#38383b',3)); o.append(T(x+10,y+11.6,nme,10.5,'#ececee')); 
                o.append(f'<circle cx="{x+82}" cy="{y+7.8}" r="5.6" fill="#111"/><path d="M{x+82} {y+7.8} l{5*math.sin((v-.5)*4.7):.1f} {-5*math.cos((v-.5)*4.7):.1f}" stroke="#fff" stroke-width="1.6"/>')
            else: slot(y,'+' if k==len(snd[i]) else None)
        if i in(7,8): o.append(crop('m.png',98+98*6+1,520,94,20,x+1,520))
    o.append('</g>')
    o.append(R(879.5,500,1.6,40,'#0c0c0d')); o.append(R(98,427.5,1237,1,'#000',0,'fill-opacity=".5"'))
    return ''.join(o)
H='<html><body style="margin:0;background:#000"><svg id="s" xmlns="http://www.w3.org/2000/svg" width="1600" height="1000" font-family="Liberation Sans,Arial">%s</svg></body></html>'
open('a.html','w').write(H%arrange()); open('m.html','w').write(H%mixer())
with sync_playwright() as p:
    b=p.chromium.launch(executable_path='/usr/bin/google-chrome',args=['--no-sandbox','--allow-file-access-from-files']); pg=b.new_page(viewport={'width':1600,'height':1000},device_scale_factor=2)
    for n in 'am': pg.goto(f'file:///tmp/mk/{n}.html'); pg.wait_for_timeout(400); pg.screenshot(path=f'{n}_out.png')
    b.close()
