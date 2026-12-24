# automatic rebuild, step 1: the song's grid, levels, key, chords, form. Nothing here knows any particular song.
import numpy as np,soundfile as sf,librosa,glob,os,json,sys
from scipy.signal import butter,sosfiltfilt
N='C C# D D# E F F# G G# A A# B'.split();nm=lambda p:N[int(p)%12]+str(int(p)//12-1)
UP='/mnt/user-data/uploads/T9--Max Studio/_sync/rb/'
class Song:
    def __init__(s,k):
        s.k=k;s.w=f'/tmp/ar/{k}/';os.makedirs(s.w,exist_ok=True);s.x={}
        for f in sorted(glob.glob(UP+k+'__*.flac')):
            n=os.path.basename(f)[len(k)+2:-5];y,s.sr=sf.read(f,dtype='float32');s.x[n]=y
        s.n=max(len(y) for y in s.x.values());s.dur=s.n/s.sr;s.mono={n:y.mean(1) for n,y in s.x.items()}
        s.m22={n:librosa.resample(y,orig_sr=s.sr,target_sr=22050) for n,y in s.mono.items()}
    def band(s,n,lo,hi):
        return sosfiltfilt(butter(4,[lo,hi] if hi else lo,'bandpass' if hi else 'highpass',fs=s.sr,output='sos'),s.mono[n])
    def hits(s,n,lo,hi,rise=6,floor=-50):
        x=s.band(n,lo,hi);h=int(s.sr*.002);m=len(x)//h;e=np.sqrt(np.mean(x[:m*h].reshape(m,h)**2,1));e=np.convolve(e,np.ones(4)/4,'same');L=20*np.log10(e+1e-6);d=L[6:]-L[:-6];o=[];i=0
        while i<len(d)-1:
            if d[i]>rise and d[i]==d[max(0,i-20):i+21].max():
                pk=L[i:i+20].max()
                if pk>floor:o.append(((i+3)*.002,pk));i+=20;continue
            i+=1
        return np.array(o).reshape(-1,2)
    def grid(s,hint=None):
        H={k:s.hits('Drums',*b) for k,b in {'kick':(35,110),'snare':(180,420),'clap':(1200,4000),'hat':(8000,None)}.items()};s.H=H
        t=np.concatenate([H[k][:,0] for k in('kick','clap','hat')]);w=np.concatenate([10**((H[k][:,1]-np.percentile(H[k][:,1],90))/30) for k in('kick','clap','hat')])
        lk=lambda per:np.abs((w*np.exp(2j*np.pi*t/per)).sum())/w.sum()
        B=np.arange(62,184,.02);S=np.array([lk(15/b) for b in B]);S8=np.array([lk(60/b) for b in B]);c=[]
        for i in np.argsort(-(S+.5*S8)):
            if all(abs(B[i]-q)>1.5 for q in c):c.append(B[i])
            if len(c)==5:break
        r=[]
        for b in c:
            f=np.arange(b-.05,b+.05,.001);b=f[np.argmax([lk(15/x) for x in f])];r.append((round(float(b),3),round(float(lk(15/b)),3),round(float(lk(60/b)),3)))
        s.cand=r;b=min(r,key=lambda q:abs(q[0]-hint))[0] if hint else max(r,key=lambda q:q[1]+.5*q[2]+(.15 if 80<=q[0]<=130 else 0))[0]
        half=[q for q in r if abs(q[0]*2-b)<.4 and q[1]>.8]
        if b>150 and half:b=half[0][0]           # a tempo over 150 whose half fits the sixteenths as well: the half
        s.bpm=round(b*2)/2 if abs(b-round(b*2)/2)<.03 else b;s.sp=60/s.bpm
        ph=np.angle((w*np.exp(2j*np.pi*t/(s.sp/4))).sum())/(2*np.pi)*(s.sp/4)
        # which sixteenth is the beat, which beat is the one
        best=None;ch=s.beatchroma0=None
        kb,sb=H['kick'],H['clap'];V=lambda h:10**((h[:,1]-np.percentile(h[:,1],90))/20)
        bass=s.m22.get('Bass');C=librosa.feature.chroma_cqt(y=sum(np.pad(v,(0,len(max(s.m22.values(),key=len))-len(v))) for n,v in s.m22.items() if 'Vocal' not in n and n not in('Drums','Percussion')),sr=22050,hop_length=512)
        for q in range(16):
            o=(ph+q*s.sp/4)%(4*s.sp);bt=lambda h:np.round((h[:,0]-o)/(s.sp/4)).astype(int)%16
            a=(V(kb)*np.isin(bt(kb),(0,)) ).sum()*1.0+(V(kb)*np.isin(bt(kb),(8,))).sum()*.5+(V(sb)*np.isin(bt(sb),(4,12))).sum()
            nb=int((s.dur-o)/(4*s.sp));M=[C[:,int((o+i*4*s.sp)*22050/512):max(1+int((o+i*4*s.sp)*22050/512),int((o+(i+1)*4*s.sp)*22050/512))].mean(1) for i in range(nb)]
            M=np.array([m/(np.linalg.norm(m)+1e-9) for m in M]);cc=np.mean(M.std(0))    # chords change on the bar: bars differ most
            s_=a/(V(kb).sum()+V(sb).sum())+3*cc
            if best is None or s_>best[0]:best=(s_,o,q)
        s.off=best[1];s.bars=int((s.dur-s.off)/(4*s.sp))
        # drift: phase per 30 s
        dr=[]
        for a in np.arange(0,s.dur-20,30):
            m=(t>=a)&(t<a+30)
            if m.sum()>30:z=(w[m]*np.exp(2j*np.pi*(t[m]-s.off)/(s.sp/4))).sum();dr.append(round(float(np.angle(z)/(2*np.pi)*s.sp/4*1000),1))
        s.drift=dr
    T=lambda s,b:s.off+b*s.sp
    def levels(s):
        s.lv={}
        for n,y in s.mono.items():
            s.lv[n]=np.array([20*np.log10(np.sqrt(np.mean(y[max(0,int(s.T(b*4)*s.sr)):int(s.T(b*4+4)*s.sr)]**2)+1e-12)+1e-6) for b in range(s.bars)])
        s.on={n:v>max(-50,np.percentile(v,90)-22) for n,v in s.lv.items()}
if __name__=='__main__':
    for k,h in(('miss',85),('gone',122)):
        s=Song(k);s.grid();s.levels();print(k,'bpm',s.bpm,'(name says',h,') off',round(s.off,3),'bars',s.bars,'cand',s.cand,'drift ms',s.drift)
        for n in s.lv:print('  ',n.ljust(15),' '.join('%3d'%v if o else ' ..' for v,o in zip(s.lv[n][::2],s.on[n][::2])))
