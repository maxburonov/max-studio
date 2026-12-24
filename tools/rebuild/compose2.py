# Max Studio rebuild test: parts written again from what was measured in the stems (own code). beats from bar 1 = 0
import json,random,re,mido,numpy as np
random.seed(7)
from drums import rd,hits
P={}
def add(tr,p,b,l,v): P.setdefault(tr,[]).append([int(p),round(b,4),round(l,4),int(max(1,min(127,v+random.randint(-3,3))))])
L=[('F#m',0),('F#m',1),('Bm',2),('Bm',3),('C#7',4),('C#7',5),('F#m',6),('F#m',7)]
def loop(start,nb=8):
    for c,i in L[:nb]: yield c,start-1+i,i
# ---- bass: the stem plays the off-beats only; octave of the C# as in the stem
def bass(start,nb,dbl=()):
    for c,bar,i in loop(start,nb):
        for k in range(4):
            r={'F#m':30,'Bm':35,'C#7':25}[c]
            if c=='C#7' and ((i==4 and k==2 and start>=65) or (i==4 and start==9 and k!=2) or (i==5 and k==0 and start in(9,65))): r=37
            add('Bass',r,bar*4+k+.5,.44,104 if k in(1,3) else 98)
            if k==1 and bar+1 in dbl: add('Bass',r,bar*4+1.75,.22,84);P['Bass'][-2][2]=.22
for s in(9,17,25,33,49,65,73,91,99): bass(s,{17:8,73:6,99:5,107:6}.get(s,8))
bass(41,8,dbl=range(41,49));bass(107,6,dbl=range(107,113)); bass(57,4)
P['Bass']=[n for n in P['Bass'] if not 94<=n[1]<96]
for q in range(16): add('Bass',30,105*4+q/4,.2,62+q*3)
for b in(9,25,41,65,81,107):
    if b!=81: add('Bass',30,(b-1)*4,.42,88)
# ---- off-beat stabs
V={'F#m':[54,57,61],'Bm':[54,59,62],'C#7':[53,56,61]}
VC={'F#m':[54,57,61,66,69],'Bm':[54,59,62,66,71],'C#7':[53,56,59,61,73]}
def stabs(start,nb,big):
    for c,bar,i in loop(start,nb):
        for k in range(4):
            for j,p in enumerate((VC if big else V)[c]): add('Stabs',p,bar*4+k+.5,.40,(88 if k in(1,3) else 78)+(4 if big else 0)-2*j)
for s,n,b in((9,8,0),(17,8,0),(25,8,1),(33,8,1),(41,8,0),(57,4,0),(65,8,1),(73,6,1),(91,8,1),(99,5,1),(107,8,0)): stabs(s,n,b)
# ---- bell on 2.5 and 4.5 (in the stem in every verse and chorus)
B={'F#m':[85,81],'Bm':[86,83],'C#7':[85,80]}
def bell(start,nb,only_top=False):
    for c,bar,i in loop(start,nb):
        for k in(1.5,3.5):
            for j,p in enumerate(B[c][:1 if only_top else 2]): add('Bell',p,bar*4+k,.45,86-12*j)
for s,n in((9,8),(17,8),(25,8),(33,8),(57,8),(65,8),(73,6),(91,8),(99,5)): bell(s,n)
bell(49,8,True)
# ---- hook: long A - G# - F#, then the riff in parallel fifths
def fifth(tr,p,b,l,v): add(tr,p,b,l,v); add(tr,p-7,b,l,v-10)
def hook(start):
    o=(start-1)*4
    for p,b,l,v in((81,1.5,2.0,104),(80,3.5,4.0,100),(78,7.5,3.95,100)): add('Hook lead',p,o+b,l,v)
    # D-B-C#: top voices A5 F#5 G#5 over D5 B4 C#5
    fifth('Hook lead',81,o+11.5,.23,96);fifth('Hook lead',80,o+11.75,.23,92)
    for k in range(4):
        fifth('Hook lead',81,o+12+k,.42,100);fifth('Hook lead',78,o+12.5+k,.23,92);fifth('Hook lead',80,o+12.75+k,.23,94)
    P['Hook lead']=[n for n in P['Hook lead']]
    for p,b,l,v in((81,16,.45,98),(74,16,.45,88),(83,16.5,.95,96),(80,17.5,2.0,104),(78,19.5,2.9,100),(83,22.4+.1,.9,84),(74,23.5,.95,96),(73,24.5,2.7,96)): add('Hook lead',p,o+b,l,v)
    fifth('Hook lead',80,o+27.5,.23,96);fifth('Hook lead',78,o+27.75,.23,92)
    for k in range(4):
        fifth('Hook lead',80,o+28+k,.42,100);fifth('Hook lead',76,o+28.5+k,.23,92)
        if k<3 or start!=107: fifth('Hook lead',78,o+28.75+k,.23,94)
for s in(1,41,107): hook(s)
# breakdown: only the riffs (as in the stem)
o=80*4
fifth('Hook lead',80,o+11.75,.23,84)
for k in range(4): fifth('Hook lead',81,o+12+k,.42,90);fifth('Hook lead',78,o+12.5+k,.23,82);fifth('Hook lead',80,o+12.75+k,.23,84)
fifth('Hook lead',80,o+27.5,.23,86);fifth('Hook lead',78,o+27.75,.23,82)
for k in range(4): fifth('Hook lead',80,o+28+k,.42,92);fifth('Hook lead',76,o+28.5+k,.23,84);(k<3) and fifth('Hook lead',78,o+28.75+k,.23,84)
# ---- answers of the lead synth: B-A-G# at the end of 4, A-G#-A at the end of 8
for s in(9,17,25,33,65,73,91,99):
    o=(s-1)*4;big=s>=25
    if s!=17: 
        for p,b,l,v in((83,14,.95,92),(81,15,.46,94),(80,15.5,2.2 if big else 1.6,92)): add('Answer lead',p,o+b,l,v+(4 if big else 0))
    if s not in(73,99):
        for p,b,l,v in((81,30,.95,92),(80,31,.23,90),(81,31.25,.7,94)): add('Answer lead',p,o+b,l,v)
# ---- guitar: one note + octave / fifth, 3-3-6 feel
G={0:(61,73,0),1:(61,73,0),2:(59,71,0),3:(59,71,0),4:(56,68,75),5:(56,68,75),6:(57,69,76),7:(57,69,76)}
GR={17:'0-32 1.5-28 2.25-24 2.75-33 3-31 3.5-31',18:'0-29 0.5-37 2.25-25',19:'0-30 1.5-36 2.25-25 2.75-33 3-33 3.5-34',20:'0-31 0.5f-37 1.5-30 2.25-25 3-37 3.5-32',
21:'0-26 1.5-32 2.25-24 2.75-36 3-31 3.5-38',22:'0-28 0.5-34 1.5-28 2.25-23 3-37',23:'0-26 0.5f-32 1.5f-36 2.25-25 3-35',24:'0-28 0.5f-34 2.25-28',
57:'2.25-24 3-32',58:'0-28 2.25-26',59:'2.25-24 2.75-32 3-31 3.75-38',60:'0-28 0.75-35 2.25-27 2.5-34 3-34 3.5-34'}
for b in list(range(42,48))+list(range(107,113)): GR[b]='2.25-28'
for bar,h in GR.items():
    i=(bar-1)%8 if bar<90 else (bar-107)%8;ps=[p for p in G[i] if p];hs=h.split()
    pos=[(float(re.match(r'[\d.]+',x)[0]),'f' in x,-float(x.rsplit('-',1)[1])) for x in hs]
    for k,(q,f,db) in enumerate(pos):
        nx=pos[k+1][0] if k+1<len(pos) else 4.0;v=int(np.clip(104+(db+24)*3.1,46,106))
        use=[54,66] if f else (ps if db>-31 else ps[:2])
        for j,p in enumerate(use): add('Guitar',p,(bar-1)*4+q+.012*j,min(nx-q-.03,.9),v-5*j)
# ---- intro, hook and breakdown: straight eighths
acc=(6,0,3,-1,5,0,3,1)
E8={'F#m':[57,61],'Bm':[59,62,66],'C#7':[59,61]}
def pulse(start,nb,v0,v1,tr='Pulse'):
    for c,bar,i in loop(start,nb):
        for k in range(8):
            v=v0+(v1-v0)*(i*8+k)/(nb*8)+acc[k];o=bar*4+k/2
            for j,p in enumerate(E8[c]): add(tr,p,o,.40,int(v)-2*j)
            if k%2==1: add(tr,{'F#m':54,'Bm':54,'C#7':53}[c],o,.40,int(v)-4)
            if c=='C#7' and start==107:
                if k%2==1: add(tr,73,o,.40,int(v)-6)
            elif c=='C#7':
                add(tr,71,o,.40,int(v)-2)
                if k%2==1: add(tr,83,o,.36,int(v)-12)
pulse(1,6,66,92)
for c,bar,i in loop(1):            # 7-8: the chord moves to the off-beats and leads into the verse
    if i>=6:
        for k in range(4):
            for j,p in enumerate([54,57,61,69 if i==7 else 66]): add('Stabs',p,bar*4+k+.5,.42,84+(i-6)*6-2*j)
pulse(41,8,62,72);pulse(107,8,66,74)
# plucked C# with its sixteenth echo, over the F#m bars of intro and hook
def pluck(start,bars,v):
    for i in bars:
        for q in(.5,1.0,1.5,2.5,3.0): add('Hook pluck',73,(start-1+i)*4+q,.22,v);add('Hook pluck',73,(start-1+i)*4+q+.25,.20,v-24)
for s0,v in((1,82),(41,84),(107,88)): pluck(s0,(0,1) if s0==1 else (0,1,6),v)
# breakdown keys: low octave rings, chord in eighths, pulse on top
KB={'F#m':([42,49],[54,57,61,66],85),'Bm':([47],[54,59,62,66],74),'C#7':([37,49],[53,56,61,65],83)}
for c,bar,i in loop(81):
    lo,ch,top=KB[c];o=bar*4;v0=74+(0,4,-2,2,4,8,2,4)[i]
    for p in lo: add('Piano',p,o,3.9 if i%2 else 3.95,v0+6)
    for k in range(8):
        v=v0+acc[k]
        for j,p in enumerate(ch): add('Piano',p,o+k/2,.46,v-2*j-(6 if k%2 else 0))
        add('Piano',top,o+k/2,.40,v-10)
        if c=='C#7' and k%2==0: add('Piano',37,o+k/2,.46,v-2)
for n in list(P['Hook lead'])+list(P['Answer lead']):
    if n[2]>.6: add('Hook echo',n[0],n[1]+.75,min(n[2],1.0)*.6,int(n[3]*.55));add('Hook echo',n[0],n[1]+1.5,.4,int(n[3]*.36))
    elif n[2]>.3: add('Hook echo',n[0],n[1]+.25,.2,int(n[3]*.45))
# bars 89: the last chord rings; bar 90: the C# run up into the last chorus
for p in(42,54,57,61,66): add('Piano',p,88*4,3.9,74)
for p,b in((61,1),(68,1.25),(73,1.5),(65,1.75),(68,2),(65,2.25),(68,2.5),(73,2.75),(77,3),(80,3.25),(85,3.5),(89,3.75)): add('Hook lead',p,89*4+b,.23,int(84+b*7))
for p in(49,56): add('Piano',p,89*4,1.0,78)
# ---- bars 61-64: drums are out, eighths build up
for i,c in enumerate(('C#7','C#7','F#m','F#m')):
    for k in range(8):
        for j,p in enumerate({'C#7':[61,68,73],'F#m':[61,69,73]}[c]): add('Pulse',p,(60+i)*4+k/2,.36,66+i*8+(6 if k%2==0 else 0)-3*j)
# ---- pad: voice-led, long
PD={'F#m':[42,54,57,61,66],'Bm':[47,54,59,62,66],'C#7':[49,53,56,59,65]}
def pad(start,nb,v,hi=False):
    seg=[('F#m',0,2),('Bm',2,2),('C#7',4,2),('F#m',6,2)]
    for c,i,n in seg:
        if i>=nb: continue
        for p in PD[c]+({'F#m':[73],'Bm':[74],'C#7':[73]}[c] if hi else []): add('Pad',p,(start-1+i)*4,min(n,nb-i)*4-.05,v)
for s,n,v,h in((9,8,58,0),(17,8,62,0),(25,8,76,1),(33,8,78,1),(41,8,70,0),(49,8,54,0),(57,8,62,0),(65,8,78,1),(73,8,80,1),(81,8,56,0),(91,8,84,1),(99,5,86,1),(107,8,70,0)): pad(s,n,v,h)
# ==== NEW, not in the song: a string line of long notes in choruses 2 and 3, and a 16th arp in the last chorus
for s in(33,65,73,91,99):
    o=(s-1)*4
    for p,b,l in((69,0,4),(68,4,4),(66,8,6),(71,14,2),(68,16,4),(65,20,4),(66,24,4),(69,28,3.9)): 
        if (s==73 and b>=24) or (s==99 and b>=20): continue
        add('NEW Strings',p,o+b,l-.04,82);add('NEW Strings',p-12,o+b,l-.04,72)
A16={'F#m':[66,69,73,78],'Bm':[66,71,74,78],'C#7':[65,68,71,77]}
for s,n in((91,8),(99,5)):
    for c,bar,i in loop(s,n):
        for k in range(16): add('NEW Arp',A16[c][(0,1,2,3,2,1,2,3)[k%8]],bar*4+k/4,.2,(82 if k%4==2 else 62 if k%2 else 70))
# ---- drums: pattern and accents from the stem, every section with its own hat pattern
y,sr=rd('drums')
H={k:hits(y,sr,*b) for k,b in {'body':(180,420),'clap':(1200,4000),'hat':(8000,None)}.items()}
def lv(h):
    d={}
    for b,l in H[h]: q=round(b*4);d[q]=max(d.get(q,-99),l)
    return d
hat,clap,body=lv('hat'),lv('clap'),lv('body')
def D(n,b,v): add('Drums',n,b,.2,v)
drum_bars=[b for r in((9,60),(65,78),(91,103),(107,112)) for b in range(r[0],r[1]+1)]
fills={8,24,40,64,90}
sec=lambda b: 'V' if b<25 or 49<=b<57 else 'C'
# majority hat pattern over the section, so a hit lost in the stem comes back
def hatpat(b0,b1):
    n=b1-b0+1;return [np.mean([hat.get((b-1)*16+q,-99)>-37 for b in range(b0,b1+1)]) for q in range(16)],[np.median([hat.get((b-1)*16+q,-99) for b in range(b0,b1+1) if hat.get((b-1)*16+q,-99)>-45] or [-40]) for q in range(16)]
SEC=[(9,16),(17,24),(25,32),(33,40),(41,48),(49,56),(57,60),(65,72),(73,78),(91,98),(99,103),(107,112)]
for b0,b1 in SEC:
    pr,md=hatpat(b0,b1)
    for b in range(b0,b1+1):
        o=(b-1)*4
        for k in range(4): D(36,o+k,118 if k%2==0 else 114)
        for k in(1,3):
            if not(b in fills and k==3): D(38,o+k,104);D(39,o+k,92)
        for q in range(16):
            if b in fills and q>=10: continue
            l=hat.get((b-1)*16+q,-99)
            if pr[q]>.6 or l>-31: D(42,o+q/4,int(np.clip(100+(max(l,md[q]-3)+26)*3.2,38,108)))
    if b0 not in(17,57): D(49,(b0-1)*4,104)
for k in range(8): D(39,24+k*.0+0,0) if False else None
for b in(7,):
    for k in range(4): D(39,(b-1)*4+k,60+k*4);D(36,(b-1)*4+k,70+k*4)
def fill(b,qs,base):
    for i,q in enumerate(qs): D(38,(b-1)*4+q,base+i*4);D(39,(b-1)*4+q,base-14+i*4)
fill(8,(0,1,2,2.5,3,3.25,3.5,3.75),84)
fill(24,(2.5,2.75,3,3.5,3.75),92);fill(40,(2.5,3,3.25,3.5,3.75),92);fill(64,(2.5,2.75,3,3.5,3.75),92);fill(90,(2.5,2.75,3,3.25,3.5,3.75),92)
for b in(79,80):
    for k in range(4): D(39,(b-1)*4+k,96)
fill(106,(3.5,3.75),90)
def shk(b,qs,v):
    for q in qs: D(70,(b-1)*4+q,v+(10 if q%1==.5 else 0))
shk(1,(1.5,2,3.5),58)
for b in(4,5,6,7): shk(b,(0,1,2,3),46)
for b in(81,82,83,84,85,86,87,88):
    shk(b,(.5,1,1.5,2.5,3,3.5) if b in(81,85) else (.5,1,1.5,2,2.5,3,3.5),58+(b-81)*3)
for r0,r1 in((25,40),(65,78),(91,103)):                       # NEW: quiet sixteenth shaker in the choruses
    for b in range(r0,r1+1):
        for q in range(16): D(70,(b-1)*4+q/4,(44,30,52,34)[q%4])
def dyn(b):
    bar=b/4+1
    g=1.0
    if 9<=bar<17: g=.90
    elif 17<=bar<25: g=.95
    elif 49<=bar<57: g=.88
    elif 57<=bar<61: g=.94
    elif 25<=bar<33 or 65<=bar<73: g=1.0
    elif 33<=bar<41 or 73<=bar<79: g=1.04
    elif bar>=91: g=1.06
    for e in(25,41,65,91):
        if e-2<=bar<e: g*=1+.07*(bar-(e-2))/2
    return g
for t in P:
    if t not in('Drums','Bass'):
        for n in P[t]: n[3]=int(max(1,min(127,n[3]*dyn(n[1]))))
# tidy: no doubled note, no overlap on one key
for t in P:
    s={};
    for n in sorted(P[t],key=lambda n:(n[1],-n[3])): s.setdefault((n[0],round(n[1],2)),n)
    r=sorted(s.values(),key=lambda n:(n[1],n[0]));last={}
    for n in r:
        q=last.get(n[0])
        if q and q[1]+q[2]>n[1]-.005:q[2]=max(.05,round(n[1]-q[1]-.01,4))
        last[n[0]]=n
    P[t]=r
json.dump(P,open('parts2.json','w'))
SECT=[(1,'Intro - hook'),(9,'Verse 1'),(17,'Verse 1b - guitar'),(25,'Chorus 1'),(41,'Hook'),(49,'Verse 2'),(57,'Verse 2b'),(61,'Build'),(65,'Chorus 2'),(79,'Break'),(81,'Breakdown - piano'),(91,'Chorus 3'),(107,'Outro - hook')]
PG={'Bass':38,'Stabs':81,'Bell':11,'Hook lead':80,'Answer lead':80,'Guitar':27,'Piano':0,'Pulse':81,'Hook pluck':81,'Hook echo':80,'Pad':89,'NEW Strings':48,'NEW Arp':81,'Drums':0}
def mid(names,fn,marks=True):
    T=960;m=mido.MidiFile(ticks_per_beat=T);c=mido.MidiTrack();m.tracks.append(c)
    c.append(mido.MetaMessage('set_tempo',tempo=mido.bpm2tempo(109)));c.append(mido.MetaMessage('time_signature',numerator=4,denominator=4));c.append(mido.MetaMessage('key_signature',key='F#m'))
    if marks:
        t=0
        for b,n in SECT: c.append(mido.MetaMessage('marker',text=n,time=(b-1)*4*T-t));t=(b-1)*4*T
    for i,nm in enumerate(names):
        tr=mido.MidiTrack();m.tracks.append(tr);ch=9 if nm=='Drums' else (i if i<9 else i+1)
        tr.append(mido.MetaMessage('track_name',name=nm));
        if ch!=9: tr.append(mido.Message('program_change',channel=ch,program=PG[nm]))
        ev=[]
        for p,b,l,v in P[nm]: ev+= [(round(b*T),1,p,v),(round((b+l)*T),0,p,0)]
        t=0
        for a,on,p,v in sorted(ev): tr.append(mido.Message('note_on' if on else 'note_off',note=p,velocity=v,channel=ch,time=a-t));t=a
    m.save(fn)
order=['Drums','Bass','Stabs','Bell','Hook lead','Hook echo','Hook pluck','Answer lead','Guitar','Piano','Pulse','Pad','NEW Strings','NEW Arp']
if __name__=='__main__':
    mid(order,'out2/Pourquoi tu mens - all parts.mid')
    for n in order: mid([n],f'out2/{n}.mid')
    print({n:len(P[n]) for n in order})
