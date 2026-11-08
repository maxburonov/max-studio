# Global tracks mockup (two variants), drawn as HTML/SVG and screenshotted
import math
W=1600; HDR=250; X0=HDR; PX=60  # px per bar
bars=22
def bx(b): return X0+ (b-1)*PX

def page(variant):
    A = variant=='A'
    css = '''
    body{margin:0;background:#141414;font-family:-apple-system,"SF Pro Text","Inter","Helvetica Neue",Arial,sans-serif;color:#e6e6e6}
    .t{font-size:12px}
    '''
    o=[]
    y=0
    def rect(x,y,w,h,fill,rx=0,extra=''): o.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" {extra}/>')
    def text(x,y,s,size=12,fill="#e6e6e6",weight=400,anchor="start",ls=0): o.append(f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" font-weight="{weight}" text-anchor="{anchor}" letter-spacing="{ls}">{s}</text>')
    # top bar
    rect(0,0,W,58,"#1f1f1f"); rect(0,57,W,1,"#000")
    rect(560,8,480,42,"#0f1110",8); text(600,36,"9 . 1 . 1 .   1",20,"#eaeaea",500); text(760,36,"140",18,"#eaeaea",700); text(800,36,"BPM",9,"#888"); text(860,36,"4/4",18,"#eaeaea",700); text(930,36,"Cm",18,"#eaeaea",700)
    for i,c in enumerate(["#2f7de1"]+["#333"]*5): rect(380+i*30,15,26,26,c,6)
    # ruler
    y=58; rect(0,y,W,28,"#191919"); rect(0,y+27,W,1,"#000")
    rect(bx(1),y+2,bx(9)-bx(1),9,"#2f7de1",3); text(bx(1)+8,y+10,"CYCLE",8,"#fff",700,ls=1)
    for b in range(1,bars+1): text(bx(b)+3,y+23,str(b),10,"#9a9a9a"); rect(bx(b),y+14,1,13,"#3a3a3a")
    rect(HDR-1,58,1,1000,"#000")
    y=86
    # global header strip
    gh = 30 if A else 26
    rect(0,y,W,gh,"#202024"); rect(0,y+gh-1,W,1,"#0c0c0c")
    o.append(f'<path d="M14 {y+11} l5 6 l5 -6" stroke="#cfcfd6" stroke-width="1.8" fill="none"/>')
    text(32,y+gh/2+4,"GLOBAL",10,"#cfcfd6",700,ls=1.4)
    text(88,y+gh/2+4,"G",9,"#6c6c74",700)
    chips=[("Arrange","#9b6bff",True),("Markers","#22d3ee",True),("Signature","#34d399",True),("Tempo","#ff4d8d",True),("Chords","#4f8dff",True),("Key","#a3e635",False)]
    cx=X0+10
    for n,c,on in chips:
        w=len(n)*7+30
        rect(cx,y+5,w,gh-10,c if on else "#2a2a30",(gh-10)/2, f'fill-opacity="{0.18 if on else 1}" stroke="{c if on else "#3a3a42"}" stroke-width="1"')
        o.append(f'<circle cx="{cx+11}" cy="{y+gh/2}" r="3.5" fill="{c if on else "#55555e"}"/>')
        text(cx+20,y+gh/2+4,n,11,"#f2f2f5" if on else "#7a7a84",600)
        cx+=w+8
    text(W-20,y+gh/2+4,"drag a lane to reorder  ·  right-click: show / hide",10,"#5f5f68",400,"end")
    y+=gh
    lanes=[("Arrange","#9b6bff",30 if A else 24),("Markers","#22d3ee",24 if A else 20),("Signature","#34d399",24 if A else 20),("Tempo","#ff4d8d",64 if A else 40),("Chords","#4f8dff",30 if A else 24)]
    sec=[("Intro",1,5,"#7c5cff"),("Verse 1",5,13,"#4f8dff"),("Chorus",13,17,"#ff4d8d"),("Verse 2",17,23,"#4f8dff")]
    for name,col,h in lanes:
        # header
        rect(0,y,HDR,h,"#1d1d21")
        rect(0,y,3,h,col)
        text(16,y+h/2+4,name,12,"#d8d8de",600)
        if name=="Tempo": text(HDR-14,y+h/2+4,"140.00",11,"#ff8fb5",700,"end")
        if name=="Signature": text(HDR-14,y+h/2+4,"4/4 · Cm",11,"#7fe3bd",700,"end")
        # lane bg
        rect(X0,y,W-X0,h,"#17171a")
        for b in range(1,bars+1): rect(bx(b),y,1,h,"#222226")
        rect(0,y+h-1,W,1,"#0c0c0c")
        if name=="Arrange":
            for n,s,e,c in sec:
                rect(bx(s)+1,y+3,bx(e)-bx(s)-2,h-7,c,6,'fill-opacity="0.85"')
                text(bx(s)+10,y+h/2+4,n,11,"#fff",700)
        if name=="Markers":
            for n,b,c in [("Drop",9,"#22d3ee"),("Vox in",5,"#22d3ee"),("Break",15,"#22d3ee"),("Outro",21,"#22d3ee")]:
                x=bx(b); rect(x,y+3,2,h-6,c)
                o.append(f'<path d="M{x+2} {y+4} h{len(n)*6.5+14} l-5 {(h-8)/2} l5 {(h-8)/2} h-{len(n)*6.5+14} z" fill="{c}" fill-opacity="0.22" stroke="{c}" stroke-width="1"/>')
                text(x+8,y+h/2+4,n,10,"#c9f6ff",600)
        if name=="Signature":
            for s,b in [("4/4",1),("Cm",1),("6/8",13),("4/4",17)]:
                xx=bx(b)+(44 if s=="Cm" else 4)
                w=len(s)*7+14
                rect(xx,y+3,w,h-6,"#34d399",(h-6)/2,'fill-opacity="0.16" stroke="#34d399" stroke-width="1"')
                text(xx+w/2,y+h/2+4,s,10,"#b8f5dc",700,"middle")
        if name=="Tempo":
            pts=[(1,140),(9,140),(12.5,128),(13,140),(17,146),(20,146),(23,120)]
            lo,hi=110,155
            def ty(v): return y+6+(hi-v)/(hi-lo)*(h-12)
            d="M"+" L".join(f"{bx(b)} {ty(v)}" for b,v in pts)
            fill=d+f" L{bx(23)} {y+h-1} L{bx(1)} {y+h-1} Z"
            o.append(f'<defs><linearGradient id="tg" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ff4d8d" stop-opacity="0.35"/><stop offset="1" stop-color="#ff4d8d" stop-opacity="0.02"/></linearGradient></defs>')
            o.append(f'<path d="{fill}" fill="url(#tg)"/>')
            o.append(f'<path d="{d}" stroke="#ff4d8d" stroke-width="2" fill="none"/>')
            for b,v in pts:
                o.append(f'<circle cx="{bx(b)}" cy="{ty(v)}" r="4" fill="#17171a" stroke="#ff4d8d" stroke-width="2"/>')
            if A:
                for b,v in [(9,140),(12.5,128),(17,146),(23,120)]:
                    text(bx(b)+6,ty(v)-6,f"{v}",10,"#ffb3cd",700)
        if name=="Chords":
            ch=[("Cm","i",1,3),("Ab","VI",3,5),("Eb","III",5,7),("Bb","VII",7,9),("Cm","i",9,11),("Fm","iv",11,13),("Ab","VI",13,15),("G7","V",15,17),("Cm","i",17,19),("Ab","VI",19,21),("Bb","VII",21,23)]
            for n,r,s,e in ch:
                rect(bx(s)+2,y+3,bx(e)-bx(s)-4,h-7,"#4f8dff",5,'fill-opacity="0.22" stroke="#4f8dff" stroke-opacity="0.8" stroke-width="1"')
                text(bx(s)+10,y+h/2+4,n,12,"#e3ecff",700)
                if A: text(bx(e)-8,y+h/2+4,r,9,"#8fb0ff",600,"end")
        y+=h
    # separator to tracks
    rect(0,y,W,3,"#0a0a0a"); y+=3
    tr=[("Drums","#b0303a",50,True),("Kick","#e0323f",56,False),("Clap","#e0323f",56,False),("Synth","#00b4ff",56,False),("Vocals","#ff3d9a",56,False)]
    for n,c,h,folder in tr:
        rect(0,y,HDR,h,"#262626"); rect(0,y,6,h,c)
        text(20,y+24,n,13,"#eaeaea",600)
        for i,l in enumerate(["M","S"]): rect(20+i*26,y+32,22,17,"#3a3a3a" if not (n=="Kick" and l=="S") else "#ff7329",4); text(31+i*26,y+44,l,10,"#fff" if (n=="Kick" and l=="S") else "#ddd",700,"middle")
        rect(X0,y,W-X0,h,"#161616")
        for b in range(1,bars+1): rect(bx(b),y,1,h,"#1f1f1f")
        rect(0,y+h-1,W,1,"#0d0d0d")
        if not folder:
            for s,e in ([(1,9),(9,17)] if n!="Vocals" else [(5,13),(17,23)]):
                rect(bx(s)+1,y+3,bx(e)-bx(s)-2,h-7,c,4,'fill-opacity="0.85"')
                text(bx(s)+8,y+16,n if n!="Synth" else "Chords",10,"#fff",700)
        y+=h
    # playhead
    rect(bx(9)+18,58,1.5,y-58,"#ffffff")
    o.append(f'<path d="M{bx(9)+11} 72 h15 l-7.5 9 z" fill="#fff"/>')
    title = "A · full lanes (values, numerals)" if A else "B · compact lanes"
    text(W-20,y+26,f"Max Studio · Global tracks · variant {title}",12,"#7a7a84",500,"end")
    H=y+40
    return f'<html><head><style>{css}</style></head><body><svg width="{W}" height="{H}" xmlns="http://www.w3.org/2000/svg">{"".join(o)}</svg></body></html>', H

for v in "AB":
    html,H=page(v)
    open(f"gt_{v}.html","w").write(html)
    open(f"h_{v}.txt","w").write(str(H))
