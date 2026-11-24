# Virus (A/B/C single-dump) bank study: reads .syx banks and prints parameter statistics per category.
# Only statistics are kept; patches are not copied into Max Studio. Parameter map: the public emulator project's parameter table (page A=112, B=113).
import sys,glob,collections,statistics as st
CATS=['Off','Lead','Bass','Pad','Decay','Pluck','Acoustic','Classic','Arpeggiator','Effects','Drums','Percussion','Input','Vocoder','Fav1','Fav2','Fav3']
import re
def _vlq(d,i):
    v=0
    while True:
        b=d[i];i+=1;v=(v<<7)|(b&0x7f)
        if not b&0x80:return v,i
def _mid_sysex(d):
    i=d.find(b'MTrk')+8; out=[]
    while 0<=i<len(d):
        _,i=_vlq(d,i); b=d[i]
        if b==0xF0: n,i=_vlq(d,i+1); out.append(b'\xf0'+d[i:i+n]); i+=n
        elif b==0xFF:
            t=d[i+1]; n,j=_vlq(d,i+2); i=j+n
            if t==0x2F: break
        else: i+=2 if (b&0xF0) in (0xC0,0xD0) else 3
    return out
NAMECAT=[('Drums',r'kick|snare|hat|clap|drum|tom\b|bd\b|sd\b|hh\b'),('Percussion',r'perc|conga|bongo|shaker|rim'),('Bass',r'bass|bs\b|sub|ba\b|ba '),('Lead',r'lead|ld\b|ld |solo|saw|screamer'),('Pad',r'pad|string|choir|atmos|ambient|drone|sweep'),('Pluck',r'pluck|pizz|kalimba|harp|bell|marimba|stab'),('Arpeggiator',r'arp|seq|gate'),('Effects',r'fx|riser|noise|impact|sfx|whoosh')]
def namecat(n):
    n=n.lower()
    for c,r in NAMECAT:
        if re.search(r,n): return c
    return None
def patches(path):
    d=open(path,'rb').read()
    if d[:4]==b'MThd':
        for m in _mid_sysex(d):   # f0 00 20 33 01 dev 10 bank prog [pages] chk f7
            if m[1:4]==b'\x00\x20\x33' and len(m)>8 and m[6]==0x10 and len(m)>=9+256: yield m[9:9+128],m[9+128:9+256]
        return
    yield from _syx(d)
def _syx(d):
    i=0
    while True:
        i=d.find(b'\xf0',i)
        if i<0: return
        j=d.find(b'\xf7',i)
        if j<0: return
        m=d[i:j+1]; i=j+1
        if m[1:4]==b'\x00\x20\x33' and len(m)>=9+256 and m[6]==0x10: yield m[9:9+128],m[9+128:9+256]
def name(B): return bytes(B[112:122]).decode('latin1').strip()
def main(files):
    by=collections.defaultdict(list)
    for f in files:
        for A,B in patches(f):
            c=B[123] if B[123]<len(CATS) else 0
            cat=CATS[c] if c else (namecat(name(B)) or 'Off')
            by[cat].append((A,B))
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
