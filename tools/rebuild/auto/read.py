# step 2: chords + key, parts read by two readers and checked against the song's own repeats, drums
from song import *
from scipy.optimize import nnls
import onnxruntime as ort
SR=22050;HOP=256;BPO=36;LO=librosa.note_to_hz('C1');NB=BPO*7+24
def comb(d):
    P=np.zeros((NB,80))                       # midi 24..103
    for i in range(80):
        for h in range(1,11):
            b=i*3+BPO*np.log2(h)
            for e in(-1,0,1):
                k=int(round(b))+e
                if 0<=k<NB:P[k,i]+=d**(h-1)*np.exp(-.5*((b-k)/.8)**2)
        P[:,i]/=np.linalg.norm(P[:,i])
    return P
DD=np.concatenate([comb(.55),comb(.8),comb(.3)],1)
_o=ort.InferenceSession('/home/claude/max-studio/resources/BasicPitch.onnx',providers=['CPUExecutionProvider'])
def model(y):
    OV=30*256;W=43844;hop=W-OV;y2=np.concatenate([np.zeros(OV//2,'f'),y]);R=[[],[]];T=[];w=0
    for i in range(0,len(y2),hop):
        x=np.pad(y2[i:i+W],(0,max(0,W-len(y2[i:i+W]))))[None,:,None].astype('f');o={a.name[-1]:b[0] for a,b in zip(_o.get_outputs(),_o.run(None,{_o.get_inputs()[0].name:x}))}
        R[0].append(o['2'][15:-15]);R[1].append(o['1'][15:-15]);T.append((i+(np.arange(len(o['2'])-30)+15)*256-OV/2)/SR)
    return np.concatenate(T),np.concatenate(R[0]),np.concatenate(R[1])
def salience(s,y,div=4):
    C=np.abs(librosa.cqt(y,sr=SR,hop_length=HOP,fmin=LO,n_bins=NB,bins_per_octave=BPO,filter_scale=.7));n=s.bars*4*div;S=np.zeros((n,80))
    for i in range(n):
        t=s.T(i/div);a=int(np.ceil((t+.015)*SR/HOP));b=max(a+1,int((t+s.sp/div)*SR/HOP))
        if a>=C.shape[1]:break
        v=C[:,a:b].mean(1)
        if v.max()>1e-3:x,_=nnls(DD,v);S[i]=x[:80]+x[80:160]+x[160:]
    return S
MAJ=[6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88];MIN=[6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17]
def groups(s):
    """stems that play the same thing (a split instrument) are read together"""
    n=[k for k in s.mono if k not in('Drums','Percussion','Bass','Lead_Vocals','Backing_Vocals') and s.on[k].sum()>=4]
    F={k:librosa.onset.onset_strength(y=s.m22[k],sr=SR,hop_length=512) for k in n};G=[]
    for k in sorted(n,key=lambda k:-np.mean(s.m22[k]**2)):
        for g in G:
            a,b=F[g[0]],F[k];m=min(len(a),len(b));c=np.corrcoef(a[:m],b[:m])[0,1]
            if c>.7:g.append(k);print('   same playing:',g[0],k,round(c,2));break
        else:G.append([k])
    return G
def chords(s,G):
    y=sum(s.mix(g) for g in G) if G else 0
    c=librosa.feature.chroma_cqt(y=y,sr=SR,hop_length=512,fmin=librosa.note_to_hz('C2'),norm=None);b=librosa.feature.chroma_cqt(y=s.m22['Bass'],sr=SR,hop_length=512,fmin=librosa.note_to_hz('C1'),n_octaves=3,norm=None)
    n=s.bars*2;C=np.zeros((n,12));B=np.zeros((n,12))
    for i in range(n):
        a,z=int(s.T(i*2)*SR/512),int(s.T(i*2+2)*SR/512);C[i]=c[:,max(0,a):max(1,z)].mean(1);B[i]=b[:,max(0,a):max(1,z)].mean(1)
    t=(C.sum(0)/C.sum()+.6*B.sum(0)/B.sum());r=[(np.corrcoef(t,np.roll(m,k))[0,1],k,q) for q,m in((0,MAJ),(1,MIN)) for k in range(12)];_,s.tonic,s.minor=max(r)
    sc=(0,2,3,5,7,8,10) if s.minor else (0,2,4,5,7,9,11);s.scale={(s.tonic+x)%12 for x in sc}|({(s.tonic+11)%12} if s.minor else set())
    Q=[(r0,q,sh) for r0 in range(12) for q,sh in(('',(0,4,7)),('m',(0,3,7)))];nC=C/(np.linalg.norm(C,axis=1,keepdims=True)+1e-9);nB=B/(B.max(1,keepdims=True)+1e-9);E=np.zeros((n,24))
    for j,(r0,q,sh) in enumerate(Q):
        v=np.zeros(12);v[[(r0+x)%12 for x in sh]]=(1.1,.9,.9);v/=np.linalg.norm(v);E[:,j]=nC@v+.22*nB[:,r0]+(.10 if all((r0+x)%12 in s.scale for x in sh) else 0)
    V=E[0].copy();P=[]
    for i in range(1,n):
        st=V-(.10 if i%2==0 else .28);k=st.argmax();b0=np.where(V>=st.max(),np.arange(24),k);P.append(b0);V=np.maximum(V,st.max())+E[i]
    p=[int(V.argmax())]
    for b0 in reversed(P):p.append(int(b0[p[-1]]))
    s.ch=[Q[j] for j in reversed(p)];s.C,s.B=C,B
    w=np.zeros(12)
    for c in s.ch:
        for x in c[2]:w[(c[0]+x)%12]+=1
    r=[]
    for t0 in range(12):
        for mi,sc in((1,(0,2,3,5,7,8,10)),(0,(0,2,4,5,7,9,11))):
            home=sum((c[0]==t0)*(1 if (c[1]=='m')==bool(mi) else .3) for c in s.ch)/len(s.ch);r.append((sum(w[(t0+x)%12] for x in sc)/w.sum()+.8*home,t0,mi))
    _,s.tonic,s.minor=max(r);ct=C.sum(0);s.minor=int(ct[(s.tonic+3)%12]>ct[(s.tonic+4)%12]);s.scale={(s.tonic+x)%12 for x in((0,2,3,5,7,8,10,11) if s.minor else (0,2,4,5,7,9,11))}
    # the loop: the shortest of 2 / 4 / 8 / 16 bars that repeats well
    X=np.concatenate([nC,nB*.5],1).reshape(s.bars,-1);X=X-X.mean(0);s.loopsim={L:float(np.mean([(X[i]@X[i+L])/(np.linalg.norm(X[i])*np.linalg.norm(X[i+L])+1e-9) for i in range(s.bars-L)])) for L in(2,4,8,16)}
    bst=max(s.loopsim.values());s.loop=next(L for L in(4,8,16) if s.loopsim[L]>bst-.06)
Song.mix=lambda s,g:sum(np.pad(s.m22[k],(0,max(map(len,s.m22.values()))-len(s.m22[k]))) for k in g)
def form(s):
    """sections: where the set of playing stems changes, on 4-bar lines"""
    M=np.array([s.on[k]*1.0*(2 if k in('Drums','Bass') else 1) for k in s.on]+[np.clip((s.lv[k]+45)/25,0,1) for k in s.lv]).T;d=np.array([np.abs(M[max(0,b-4):b].mean(0)-M[b:b+4].mean(0)).sum() if 2<=b<=s.bars-2 else 0 for b in range(s.bars)])
    # the phase of the 4-bar lines: where most of the change sits
    ph=max(range(4),key=lambda q:np.sort(d[q::4])[-8:].sum());cut=[0]
    for b in range(ph,s.bars,4):
        if b-cut[-1]>=4 and d[b]>max(1.6,np.percentile(d,72)):cut.append(b)
    s.sec=[(a,b) for a,b in zip(cut,cut[1:]+[s.bars]) if b>a];s.phase=ph
def part(s,g,bass=False,name=''):
    f=s.w+'_'.join(g)+'.npz'
    y=s.mix(g)
    if os.path.exists(f):z=np.load(f);T,O,A,S=z['T'],z['O'],z['A'],z['S']
    else:T,O,A=model(y);S=salience(s,y);np.savez_compressed(f,T=T,O=O,A=A,S=S)
    n=s.bars*16;ref=np.percentile(S.max(1),92)+1e-9;lo,hi=(24,50) if bass else (36,98);b=(T-s.off)/s.sp;raw=[]
    lev=np.max([np.repeat(s.on[k],16) for k in g],0)[:n]
    for p in range(lo,hi):
        if p<21:continue
        o=O[:,p-21];a=A[:,p-21];i=np.searchsorted(b,-.1)
        while i<len(b)-4:
            if o[i]>.28 and o[i]>=o[max(0,i-3):i+4].max():
                j=i+2
                while j<len(a)-1 and a[j]>.27 and not(o[j]>.4 and j-i>8 and o[j]>=o[j-3:j+4].max()):j+=1
                q=int(round(b[i]*4))
                if 0<=q<n and lev[q]:
                    e=S[q:q+2,p-24].max()/ref;h=max([S[q:q+2,p-24-d].max()/ref for d in(12,19,24,28) if p-24-d>=0] or [0])
                    raw.append([p,b[i],max(.2,b[min(j,len(b)-1)]-b[i]),float(e),float(o[i]),float(h)])
                i=max(i+4,j-1 if j-i>8 else i+4)
            else:i+=1
    raw.sort(key=lambda r:r[1]);s.raw=raw
    # own strength of a note, then what the repeats of its section say
    n0=len(raw);own=[min(1,1.6*r[3])*.55+r[4]*.45-(.45 if r[3]<.26*r[5] else 0) for r in raw]
    grid={};L=s.loop*16
    for r,w in zip(raw,own):grid[(int(round(r[1]*4)),r[0])]=max(w,grid.get((int(round(r[1]*4)),r[0]),0))
    out=[]
    for r,w in zip(raw,own):
        q=int(round(r[1]*4));rep=[grid.get((q+k*L,r[0]),0) for k in range(-6,7) if k and 0<=q+k*L<n and lev[q+k*L]]
        # near repeats count most
        fr=np.mean([x>.22 for x in rep]) if rep else .4
        if w>.52 or (w>.24 and fr>=.45) or (w>.34 and fr>=.25):
            if r[0]%12 in s.scale or w>.62 or fr>.6:out.append([r[0],q/4,r[2],w,(r[1]*4-q)/4])
    # one place may miss a note that nearly every repeat has: put it back
    have={(int(round(x[1]*4)),x[0]) for x in out};add=0
    if n//L>=4:
        for q in range(n):
            if not lev[q]:continue
            for p in {x for k in(-2,-1,1,2) for x in [y0 for (q0,y0) in ()]}:pass
    # no more notes at once than hands can play; the strongest stay
    by={}
    for x in out:by.setdefault(x[1],[]).append(x)
    res=[]
    for t,v in by.items():
        v.sort(key=lambda x:-x[3]);keep=[]
        for x in v:
            if bass and keep:continue
            if len(keep)<6 and x[3]>.38*v[0][3]:keep.append(x)
        res+=keep
    res.sort(key=lambda x:(x[1],x[0]))
    # lengths to the sixteenth grid, a note ends when its key is struck again; bass: when the next note comes
    last={}
    for x in res:
        x[2]=max(.25,round(x[2]*4)/4)-.03
        k=0 if bass else x[0]
        if k in last and last[k][1]+last[k][2]>x[1]-.02:last[k][2]=max(.1,x[1]-last[k][1]-.03)
        last[k]=x
    mx=np.percentile([x[3] for x in res],90) if res else 1
    s.stat=(n0,len(res));return [[int(x[0]),float(x[1]),float(x[2]),int(np.clip(48+56*x[3]/mx,40,118))] for x in res]
def bassline(s):
    """one voice: pitch from pyin, starts from the level and the pitch, quiet leftovers of the kick thrown out"""
    y=librosa.resample(s.mono['Bass'],orig_sr=s.sr,target_sr=11025);H=128
    f=s.w+'bass_f0.npy'
    if os.path.exists(f):f0=np.load(f)
    else:f0=librosa.pyin(y,fmin=28,fmax=260,sr=11025,frame_length=2048,hop_length=H,fill_na=np.nan)[0];np.save(f,f0)
    ft=np.arange(len(f0))*H/11025;m=69+12*np.log2(f0/440);x=s.mono['Bass'];h=96;n=len(x)//h;e=np.sqrt((x[:n*h].reshape(n,h)**2).mean(1));e=np.convolve(e,np.ones(8)/8,'same');et=np.arange(n)*h/s.sr
    o=librosa.onset.onset_strength(y=s.m22['Bass'],sr=SR,hop_length=128,n_fft=1024);pk=librosa.util.peak_pick(o,pre_max=8,post_max=8,pre_avg=30,post_avg=30,delta=np.percentile(o,98)*.13,wait=12);t=list(pk*128/SR)
    # a new pitch without an attack is a new note too
    g=np.round(m);i=0;last=None
    while i<len(g):
        if np.isnan(g[i]):i+=1;continue
        j=i
        while j<len(g) and g[j]==g[i]:j+=1
        if j-i>=8:
            if last is not None and last!=g[i] and all(abs(ft[i]-u)>.09 for u in t):t.append(ft[i])
            last=g[i]
        i=j
    t=sorted(t);N_=[]
    for a,c in zip(t,t[1:]+[s.dur]):
        k=m[(ft>a+.025)&(ft<min(c,a+.35))];k=k[~np.isnan(k)];ev=e[(et>=a)&(et<c)]
        if len(k)<4 or len(ev)<8:continue
        top=ev[:max(8,int(.12*s.sr/h))].max();z=int(ev[:max(8,int(.12*s.sr/h))].argmax());q=np.where(ev[z:]<top*.16)[0];l=((z+q[0])*h/s.sr if len(q) else c-a)
        N_.append([int(round(np.median(k))),(a-s.off)/s.sp,l/s.sp,20*np.log10(top+1e-6)])
    out=[];db=np.array([x[3] for x in N_]);b=np.array([x[1] for x in N_])
    for i,x in enumerate(N_):
        loc=db[np.abs(b-x[1])<8];q=round(x[1]*4)/4
        if x[3]>np.percentile(loc,75)-12 and q>=0 and x[3]>-46:out.append([x[0],q,max(.25,round(x[2]*4)/4)-.03,int(np.clip(104+(x[3]-np.percentile(loc,75))*2.6,52,118))])
    o2={}
    for x in out:
        if x[1] not in o2 or x[3]>o2[x[1]][3]:o2[x[1]]=x
    out=sorted(o2.values(),key=lambda x:x[1])
    # one-off octave jumps that the repeats do not know go back to the line's own octave
    for i,x in enumerate(out):                             # a short note outside the key between two that agree is a slip
        if x[0]%12 not in s.scale and x[2]<.5:
            z=[y for y in out[max(0,i-2):i+3] if y is not x and y[0]%12 in s.scale]
            if z:x[0]=min(z,key=lambda y:(abs(y[0]-x[0]),abs(y[1]-x[1])))[0]
    for a,c in zip(out,out[1:]):a[2]=min(a[2],c[1]-a[1]-.02)
    return out
def drums(s):
    H=s.H;n=s.bars*16;P=[];lv={}
    q=lambda t:int(round((t-s.off)/s.sp*4))
    for k in('kick','snare','clap','hat'):
        v=np.full(n,-99.)
        for t,l in H[k]:
            i=q(t)
            if 0<=i<n:v[i]=max(v[i],l)
        r=np.percentile(H[k][:,1],88);lv[k]=np.clip((v-r+24)/24,0,1.15)
    # the band levels at a kick or a snare differ: a kick is low without crack, a snare has crack
    K=lv['kick'];C=lv['clap'];B=lv['snare'];Hh=lv['hat'];on=np.repeat(s.on['Drums'],16)[:n]
    isH=(Hh>.30)
    def split(L):                                          # two kinds of hit in one band: the line between them (Otsu)
        v=L[L>.12]
        if len(v)<30:return .6,0
        t=np.linspace(np.percentile(v,3),np.percentile(v,97),60);b=[(v<=x).mean()*(v>x).mean()*(v[v<=x].mean()-v[v>x].mean())**2 if (v<=x).any() and (v>x).any() else 0 for x in t];x=t[int(np.argmax(b))];return x,24*(v[v>x].mean()-v[v<=x].mean())
    beat=lambda L:np.array([L[max(0,i-1):i+2].max() if L[i]>0 else 0 for i in range(n)])
    xs,ds=split(C);xk,dk_=split(K);isS=C>(xs if ds>4 else .62);isK=K>(xk if dk_>5 else .42)
    # a kick clicks and is gone; a snare or clap still rustles 45-95 ms later: that tail tells them apart
    x=s.band('Drums',1500,5500);tl=np.full(n,-99.)
    for i in range(n):
        if C[i]>.12:
            a=int((s.T(i/4)+.045)*s.sr);z=x[max(0,a):a+int(.05*s.sr)];tl[i]=20*np.log10(np.sqrt((z**2).mean()+1e-14)) if len(z) else -99
    v=tl[tl>-90];t=np.linspace(np.percentile(v,3),np.percentile(v,97),80);b=[(v<=q).mean()*(v>q).mean()*(v[v<=q].mean()-v[v>q].mean())**2 if (v<=q).any() and (v>q).any() else 0 for q in t];cut=t[int(np.argmax(b))]
    if v[v>cut].mean()-v[v<=cut].mean()>5:isS=(tl>cut)&(C>.35)
    pos=np.arange(n)%16
    for a,b0 in s.sec:                                     # off the backbeat a snare must rustle like the section's backbeat does
        i=np.arange(a*16,min(n,b0*16));m=(pos[i]==4)|(pos[i]==12);bt=tl[i[m]];bt=bt[bt>-90]
        if len(bt)>=6:
            q=np.median(bt);isS[i[~m]]&=tl[i[~m]]>q-2.5
            if q>cut-6:isS[i[m]]|=(tl[i[m]]>q-7)&(C[i[m]]>.3)
        # four on the floor: kicks at least where most of the section has them
    s.tail=(round(float(cut),1),round(float(v[v>cut].mean()-v[v<=cut].mean()),1))
    def settle(x,w):                                      # a hit is kept when it is clear, or when the same place two bars around has it too
        o=np.zeros(n,bool)
        for a,b in s.sec:
            i=np.arange(a*16,b*16);c=np.zeros(32);m=np.zeros(32)
            for j in i:c[j%32]+=x[j]&on[j];m[j%32]+=on[j]
            f=c/np.maximum(1,m)
            for j in i:o[j]=on[j] and ((x[j] and (f[j%32]>.22 or w[j]>.85)) or f[j%32]>.58)
        return o
    k=settle(isK,K);sn=settle(isS,C);h=settle(isH,Hh)
    for j in range(n):
        t=j/4
        if k[j]:P.append([36,t,.2,int(np.clip(84+34*max(K[j],.75),60,120))])
        if sn[j]:P.append([38,t,.2,int(np.clip(60+48*max(C[j],.7),50,116))]);P.append([39,t,.2,int(np.clip(50+46*max(C[j],.7),40,110))])
        if h[j] and not(sn[j] and j%4==0 and False):P.append([42,t,.12,int(np.clip(34+66*max(Hh[j],.35),36,106))])
    for a,b in s.sec:
        x=s.band('Drums',6000,None);t=s.T(a*4);r=lambda u,l:20*np.log10(np.sqrt(np.mean(x[int(u*s.sr):int((u+l)*s.sr)]**2))+1e-7)
        if on[min(n-1,a*16)] and min(r(t+.10*1,.05),r(t+.25,.05),r(t+.5,.05))>np.median([r(s.T(z*4)+.25,.05) for z in range(a+1,min(b,a+8))] or [-99])+5:P.append([49,a*4.,1,104])
    # swing: how late the odd sixteenths of the hat are
    t=H['hat'][:,0];e=((t-s.off)/s.sp*4);d=e-np.round(e);odd=np.round(e).astype(int)%2==1;s.swing=float(np.median(d[odd])-np.median(d[~odd])) if odd.sum()>40 else 0
    return P
def score(s,g,notes,raw=False):
    y=s.mix(g);c=librosa.feature.chroma_cqt(y=y,sr=SR,hop_length=512,norm=None);r=librosa.feature.rms(y=y,hop_length=512)[0];n=s.bars*8;C=np.zeros((n,12));R=np.zeros(n);M=np.zeros((n,12))
    for i in range(n):
        a,z=int(s.T(i/2)*SR/512),int(s.T(i/2+.5)*SR/512);a=max(0,a);z=max(a+1,z);C[i]=c[:,a:z].mean(1) if a<c.shape[1] else 0;R[i]=r[a:z].mean() if a<len(r) else 0
    for x in notes:
        for i in range(max(0,int(x[1]*2)),min(n,int(np.ceil((x[1]+x[2])*2-1e-6)))):M[i,x[0]%12]+=min(1,(min(x[1]+x[2],(i+1)/2)-max(x[1],i/2))*2)
    on=R>10**(-45/20);pl=M.sum(1)>0;q=(C*M).sum(1)/(np.linalg.norm(C,axis=1)*np.linalg.norm(M,axis=1)+1e-9);s.pb=[float(q[b*8:b*8+8][on[b*8:b*8+8]&pl[b*8:b*8+8]].mean()) if (on[b*8:b*8+8]&pl[b*8:b*8+8]).any() else None for b in range(s.bars)]
    return round(float(q[on&pl].mean()),3),round(float((on&pl).sum()/max(1,on.sum())),2)
if __name__=='__main__':
    for k in sys.argv[1:]:
        s=Song(k);s.grid();s.levels();print('=====',k,s.bpm,'bars',s.bars);G=groups(s);chords(s,G);form(s)
        print('  key',N[s.tonic]+('m' if s.minor else ''),'loop',s.loop,{a:round(b,2) for a,b in s.loopsim.items()});print('  sections',[(a+1,b) for a,b in s.sec])
        for a,b in s.sec:
            print('   ',a+1,b,' | '.join(N[c[0]]+c[1] if i==0 or s.ch[2*a+i]!=s.ch[2*a+i-1] else '.' for i,c in enumerate(s.ch[2*a:2*min(b,a+8)])))
        part(s,['Bass'],True);P={'Bass':bassline(s)};print('  Bass raw/kept',s.stat,'match raw',score(s,['Bass'],s.raw),'new',score(s,['Bass'],P['Bass']))
        for g in G:
            x=part(s,g);rw=score(s,g,[r for r in s.raw if r[4]>.5]);P['+'.join(g)]=x;nw=score(s,g,x);w=[b+1 for b,v in enumerate(s.pb) if v is not None and v<.7];print('  ','+'.join(g),'raw/kept',s.stat,'match raw',rw,'new',nw,'weak bars',len(w))
        P['Drums']=drums(s);from collections import Counter;print('  Drums',Counter(x[0] for x in P['Drums']),'swing',round(s.swing,3),'tail',s.tail)
        json.dump(dict(P=P,bpm=s.bpm,off=s.off,bars=s.bars,sec=s.sec,key=[int(s.tonic),int(s.minor)],ch=[[c[0],c[1]] for c in s.ch],loop=s.loop,G=G,swing=s.swing),open(s.w+'parts.json','w'))
