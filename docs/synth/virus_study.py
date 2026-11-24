# Virus (A/B/C single-dump) bank study: reads .syx banks and prints parameter statistics per category.
# Only statistics are kept; patches are not copied into Max Studio. Parameter map: the public emulator project's parameter table (page A=112, B=113).
import sys,glob,collections,statistics as st
CATS=['Off','Lead','Bass','Pad','Decay','Pluck','Acoustic','Classic','Arpeggiator','Effects','Drums','Percussion','Input','Vocoder','Fav1','Fav2','Fav3']
def patches(path):
    d=open(path,'rb').read(); i=0
    while i+267<=len(d):
        if d[i]==0xF0 and d[i+1:i+4]==b'\x00\x20\x33' and d[i+6]==0x10:
            p=d[i+9:i+9+256]; yield p[:128],p[128:]; i+=267
        else: i+=1
def name(B): return bytes(B[112:122]).decode('latin1').strip()
def main(files):
    by=collections.defaultdict(list)
    for f in files:
        for A,B in patches(f):
            c=B[123] if B[123]<len(CATS) else 0
            by[CATS[c]].append((A,B))
    print('patches per category:',{k:len(v) for k,v in sorted(by.items(),key=lambda x:-len(x[1]))})
    P=[('Osc1 shape',17),('Osc1 wave',19),('Osc2 shape',22),('Osc2 detune',26),('Osc balance',33),('Sub vol',34),('Noise vol',37),('Cutoff',40),('Reso',42),('FiltEnv amt',44),('Key follow',46),('Flt A',54),('Flt D',55),('Flt S',56),('Flt R',58),('Amp A',59),('Amp D',60),('Amp S',61),('Amp R',63),('LFO1 rate',67),('Unison mode',97),('Unison detune',98),('Chorus mix',105),('Delay/Rev mode',112),('FX send',113),('Delay time',114),('Delay fb',115),('Rev decay',116)]
    for cat in ['Lead','Bass','Pad','Pluck','Decay','Acoustic','Drums','Percussion']:
        L=by.get(cat,[]); 
        if len(L)<10: continue
        print(f'\n== {cat} ({len(L)})  median [p25..p75]')
        out=[]
        for n,i in P:
            v=sorted(a[i] for a,b in L); out.append(f'{n} {v[len(v)//2]} [{v[len(v)//4]}..{v[3*len(v)//4]}]')
        print('; '.join(out))
        fm=collections.Counter(a[51] for a,b in L); print('filter1 mode counts',dict(fm))
        un=collections.Counter(a[97] for a,b in L); print('unison mode',dict(un))
if __name__=='__main__': main(sorted(sum((glob.glob(a) for a in sys.argv[1:]),[])))
