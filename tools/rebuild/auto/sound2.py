# two sounds per role: the pair (and its balance) whose bands add up nearest to the stem; no bells on chords
from sound import *
def mel(y):
    y=y.mean(1) if y.ndim>1 else y;S=FB@np.abs(librosa.stft(y,n_fft=2048,hop_length=960))**2;return S.mean(1),np.sqrt(S.sum(0))
def pair(s,g,notes,role,bars=4):
    bass=role=='bass';nn=np.array([sum(b*4<=x[1]<(b+bars)*4 for x in notes) for b in range(s.bars-bars)]);w=np.array([s.lv[g[0]][b:b+bars].mean() for b in range(s.bars-bars)]);w[nn<4]=-99;b0=int(np.argmax(w));a,z=int(s.T(b0*4)*s.sr),int(s.T((b0+bars)*4)*s.sr)
    tm,te=mel(sum(np.pad(s.mono[k],(0,s.n-len(s.mono[k])))[a:z] for k in g));tm=tm/tm.sum();nt=[[p,b-b0*4,l,v] for p,b,l,v in notes if b0*4<=b<(b0+bars)*4];med=np.median([x[0] for x in nt])
    F={b_(r):r for r in LIB};C=[]
    for n,z_ in inst().items():
        if (n.startswith('BASS') or 'bass' in n)!=bass:continue
        r=F.get(n.replace('BASS ',''))
        if role=='chords' and r is not None and (r['t20']<.28 or r['cent']>7*440*2**((r['midi']-69)/12) or (r['corr']<.2)):continue   # short or glassy = a bell when many play
        if role=='chords' and re.search('guitar|brass|strings',n):continue
        if role!='chords' and not bass and re.search('pad|slow',n):continue
        if not isinstance(z_,int) and min(abs(q[1]-med) for q in z_)>11:continue
        C.append((n,z_))
    def one(i,n,z_):
        try:m,e=mel(play(z_,nt,s.sp,bars*4*s.sp,tag=f'{s.k}p{i}'))
        except Exception:return None
        if not np.isfinite(m).all() or m.sum()<1e-9:return None
        k=min(len(e),len(te));return n,m/m.sum(),float(np.corrcoef(e[:k],te[:k])[0,1])
    R=[x for x in Parallel(2,prefer='threads')(delayed(one)(i,*c) for i,c in enumerate(C)) if x];db=lambda m:np.maximum(10*np.log10(m/m.max()+1e-9),-45);T=db(tm);wt=np.where(T>-32,1,.35);wt/=wt.sum()
    d=lambda m:float((wt*np.abs(db(m)-T)).sum());best=[]
    body=lambda n:bool(re.search('Piano|e-piano|pad|piano',n)) or (n in F and F[n]['t20']>=.8)
    for i,(n,m,c) in enumerate(R):
        best.append((d(m)+6*(1-c),n,None,1.0))
        for n2,m2,c2 in R[i+1:]:
            if role=='chords' and not(body(n) or body(n2)):continue      # one of the two carries the body
            for h in(.25,.5,.75):best.append((d(h*m+(1-h)*m2)+6*(1-(h*c+(1-h)*c2))+.25,n,n2,h))
    best.sort(key=lambda x:x[0]);one_=min((x for x in best if x[2] is None),key=lambda x:x[0]);return (next(x for x in best if x[2]) if role=='chords' and any(x[2] for x in best) else best[0]),one_
if __name__=='__main__':
    for k in sys.argv[1:]:
        s=Song(k);s.grid();s.levels();J=json.load(open(s.w+'parts2.json'));old=json.load(open(s.w+'sounds.json'));R={}
        for n,p in J['P'].items():
            if n in('Drums','Other') or len(p)<16:continue
            nm_,role=(n.split('|')+[''])[:2];g=nm_.split('+')
            if n=='Bass':role='bass'
            if not role:R[n]=[[old[n],1.0]];continue            # a part that already works keeps its sound
            b,o=pair(s,g,p,role);R[n]=[[b[1],b[3]]]+([[b[2],1-b[3]]] if b[2] else []);print(k,n,round(b[0],2),R[n],'| best single',round(o[0],2),o[1])
        json.dump(R,open(s.w+'sounds2.json','w'))
