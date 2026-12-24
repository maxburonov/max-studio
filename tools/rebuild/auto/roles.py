# a thick part is first asked what it is: chords (when are they struck, which notes) and, above them, a tune of its own
from read import *
def roles(s,g,notes):
    n=s.bars*16;f=s.w+'_'.join(g)+'.npz';z=np.load(f);S=z['S'];ref=np.percentile(S.max(1),92)+1e-9
    Q={}
    for x in notes:Q.setdefault(int(round(x[1]*4)),[]).append(x)
    many=np.mean([len(v)>=3 for v in Q.values()]) if Q else 0
    y=s.mix(g);o=librosa.onset.onset_strength(y=y,sr=SR,hop_length=256,n_fft=1024);os_=np.zeros(n);rm_=librosa.feature.rms(y=y,hop_length=256)[0]
    for q in range(n):
        a=int((s.T(q/4)-.035)*SR/256);b=int((s.T(q/4)+.05)*SR/256);os_[q]=o[max(0,a):max(1,b)].max() if 0<=a<len(o) else 0
    if many<.3 or len(notes)/max(1,sum(s.on[g[0]]))<40:return None           # already a clean line or a sparse part
    lev=np.max([np.repeat(s.on[k],16) for k in g],0)[:n];L=s.loop*16;ch=[];tune=[];prev=None
    for a,b in s.sec:
        i=np.arange(a*16,min(n,b*16));i=i[lev[i]>0]
        if not len(i):continue
        # where the chord is struck: attack strength over the section, folded on two bars, then each place on its own evidence
        v=os_[i]/(np.percentile(os_[i],92)+1e-9);cnt=np.array([min(4,len(Q.get(int(q),[])))/4 for q in i]);w=.6*np.minimum(1,v)+.4*cnt
        fold=np.zeros(32);m=np.zeros(32)
        for q,x in zip(i,w):fold[q%32]+=x;m[q%32]+=1
        fold/=np.maximum(1,m);thr=max(.36,fold.min()+.42*(fold.max()-fold.min()))
        hit=[int(q) for q,x in zip(i,w) if (fold[q%32]>=thr and x>.24) or x>.80]
        bars_=max(1,len(i)/16)
        for h,q in enumerate(hit):
            r0,ty,sh=s.ch[min(len(s.ch)-1,q//8)];pcs=[(r0+x)%12 for x in sh]
            # which colours beyond the triad the stem really holds at this place of the loop
            seg=S[q:q+3,:].mean(0);pc=np.zeros(12)
            for p in range(24,72):pc[(p+24)%12]+=seg[p]
            pc/=pc.max()+1e-9;ex=[p for p in np.argsort(-pc) if p not in pcs and p in s.scale and pc[p]>.72][:1]
            want=pcs+[int(e) for e in ex];ce=(sum(prev)/len(prev)) if prev else 60
            # voicing: close, near the last one, between A2 and E5
            v0=sorted({min((p for p in range(50,75) if p%12==c),key=lambda p:abs(p-ce)) for c in want})
            nx=(hit[h+1]-q)/4 if h+1<len(hit) else 1
            e=rm_[int(s.T(q/4)*SR/256):int(s.T(q/4+min(nx,4))*SR/256)];k=int(np.argmax(e)) if len(e) else 0;d=next((j for j in range(k,len(e)) if e[j]<e[k]*.35),len(e))*256/SR/s.sp if len(e) else .5
            ln=max(.22,min(nx-.04,max(.5,round(d*4)/4)))
            vel=int(np.clip(62+36*min(1.15,os_[q]/(np.percentile(os_[i],92)+1e-9)),52,108))
            for j,p in enumerate(v0):ch.append([p,q/4,ln,vel-2*j])
            if s.on[g[0]][min(s.bars-1,q//16)] and np.mean([1 if s.lv[g[0]][min(s.bars-1,q//16)]>np.percentile(s.lv[g[0]],65) else 0])>.5:ch.append([v0[0]+12,q/4,ln,vel-14])
            prev=v0
    # the tune: the strongest high note at a time, when it moves on its own and is not just the chord's top
    top=[]
    for q,v in sorted(Q.items()):
        c=[x for x in v if x[0]>=66]
        if not c:continue
        x=max(c,key=lambda x:S[q:q+2,x[0]-24].max());e=S[q:q+2,x[0]-24].max();r0,ty,sh=s.ch[min(len(s.ch)-1,q//8)]
        if e>.45*S[q:q+2].max() and e>.30*ref:top.append([x[0],x[1],x[2],x[3],x[0]%12 in [(r0+k)%12 for k in sh]])
    for i,x in enumerate(top):
        w=[y for y in top if abs(y[1]-x[1])<=4]
        if len(w)>=5 and len({y[0] for y in w})>=3 and np.mean([not y[4] for y in w])>.22:tune.append(x[:4])
    for a,b in zip(tune,tune[1:]):a[2]=min(max(a[2],.22),b[1]-a[1]-.02) if b[1]>a[1] else a[2]
    return dict(chords=[[int(p),float(b),float(l),int(v)] for p,b,l,v in ch],tune=[[int(p),float(b),float(l),int(min(112,v+8))] for p,b,l,v in tune])
if __name__=='__main__':
    for k in sys.argv[1:]:
        s=Song(k);s.grid();s.levels();G=groups(s);chords(s,G);form(s);J=json.load(open(s.w+'parts.json'));P={}
        for n,p in J['P'].items():
            if n in('Bass','Drums','Other'):P[n]=p;continue
            g=n.split('+');r=roles(s,g,p);b=score(s,g,p)
            if r is None:P[n]=p;print(k,n,'kept as read',len(p),b);continue
            P[n+'|chords']=r['chords'];h=len({x[1] for x in r['chords']})
            if len(r['tune'])>=16:P[n+'|tune']=r['tune']
            allr=r['chords']+(r['tune'] if len(r['tune'])>=16 else []);print(k,n,'notes',len(p),'-> chords',len(r['chords']),f'({h/max(1,sum(s.on[g[0]])):.1f} strikes a bar)','tune',len(r['tune']),'match',b,'->',score(s,g,allr))
        J['P']=P;json.dump(J,open(s.w+'parts2.json','w'))
