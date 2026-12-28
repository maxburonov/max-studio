from sound import *
from kick import build
import sys
def rm(y,q=80):
    m=len(y)//4800;e=np.sqrt((y[:m*4800].reshape(m,4800,-1)**2).mean((1,2)));e=e[e>e.max()*.06];return np.percentile(e,q) if len(e) else 1e-6
def kit():
    A='/tmp/rb/src/Audio/'
    def sh(n,hpf=None):
        y,q=ld(n);y=pitch(y,q,0)
        if hpf:y=sosfiltfilt(butter(2,hpf,'high',fs=SRO,output='sos'),y,axis=0)
        return y/np.abs(y).max()
    return {36:(sh(A+'NW_TM_kick_bright_dawn.wav'),.98),38:(sh(A+'NW_TM_snare_shadows.wav'),.6),39:(sh('VSW1 Clap 034.wav',300),.3),42:(sh('VSW1 Closed Hihat 032.wav',5000),.42),49:(sh(A+'003_Crash_Cymbal_-_MEMOIRS_Zenhiser.wav',350),.4)}
def go(k,spots):
    s=Song(k);s.grid();s.levels();J=json.load(open(s.w+'parts2.json'));R=json.load(open(s.w+'sounds2.json'));I=inst();n=s.n;dur=n/SRO;rng=np.random.default_rng(3)
    K=kit();K[36]=(build(J['key'][0],s.bpm)[0],1.0);dr=np.zeros((n+SRO*12,2));dk=np.ones(n+SRO*12);d=1-.6*np.exp(-np.arange(int(.3*SRO))/SRO/.08)
    for p,b,l,v in J['P']['Drums']:
        y,g=K[p];i=int(s.T(b)*SRO)
        if i<0:continue
        dr[i:i+len(y)]+=y*g*(v/118)**1.7
        if p==36:dk[i:i+len(d)]=np.minimum(dk[i:i+len(d)],d)
    fz=lambda x:np.pad(x,((0,max(0,n-len(x))),(0,0)))[:n];dr=dr[:n]*rm(fz(s.x['Drums']))/rm(dr[:n])*1.05;dk=dk[:n,None];ir=rng.standard_normal((int(1.6*SRO),2))*np.exp(-np.arange(int(1.6*SRO))/SRO/.38)[:,None];ir=np.stack([sosfilt(butter(2,[320,7000],'bandpass',fs=SRO,output='sos'),ir[:,i]) for i in(0,1)],1);ir/=np.sqrt((ir**2).sum(0))
    dry=np.zeros((n,2));wet=np.zeros((n,2));o0=int(max(0,s.off)*SRO)
    for m,(name,snd) in enumerate(R.items()):
        g=name.split('|')[0].split('+');y=0
        for q,(sn,h) in enumerate(snd):
            u=play(I[sn],J['P'][name],s.sp,dur,rel=.05 if name=='Bass' else .14,tag=k+'r');u=u/rm(u)*np.sqrt(h)
            if len(snd)>1 and name!='Bass':u=u*np.array([[1.12,.88],[.88,1.12]][q])
            y=y+u;y=np.concatenate([np.zeros((o0,2)),y])[:n]
        if name!='Bass':y=sosfilt(butter(2,140,'high',fs=SRO,output='sos'),y,axis=0)
        # the level follows the stem, section by section
        ref=sum(fz(s.x[q]) for q in g);y*=rm(ref)/rm(y)*({'tune':.55}.get((name.split('|')+[''])[1],1));gain=np.ones(s.bars)
        for a,b in J['sec']:
            i,j=int(max(0,s.T(a*4))*SRO),int(s.T(b*4)*SRO);r1,r2=np.sqrt((ref[i:j]**2).mean())+1e-6,np.sqrt((y[i:j]**2).mean())+1e-6;gain[a:b]=np.clip(r1/r2,.35,1.8)
        gt=np.interp(np.arange(n)/SRO,[s.T(b*4+2) for b in range(s.bars)],gain);y*=gt[:,None]
        y*=1-(.85 if name=='Bass' else .3)*(1-dk);pan=0 if name=='Bass' else (-.25,.25,.1,-.1,.3)[m%5];y=y*np.array([np.cos((pan+1)*np.pi/4),np.sin((pan+1)*np.pi/4)])*1.41;dry+=y;wet+=y*(0 if name=='Bass' else .2)
    music=dry+dr+np.stack([fftconvolve(wet[:,i],ir[:,i])[:n] for i in(0,1)],1);v=sum(fz(s.x[q]) for q in s.x if 'Vocal' in q);o=sum(fz(x) for x in s.x.values());om=o-v
    f=lambda x:np.sqrt((x**2).mean());g=f(o)/f(music+v);lim=lambda x:np.where(np.abs(x)<.8,x,np.sign(x)*(.8+.2*np.tanh((np.abs(x)-.8)/.2)));a=(music+v)*g
    C=[librosa.feature.chroma_cqt(y=librosa.resample(q.mean(1),orig_sr=SRO,target_sr=22050),sr=22050) for q in(music,om)];q=(C[0]*C[1]).sum(0)/(np.linalg.norm(C[0],axis=0)*np.linalg.norm(C[1],axis=0)+1e-9);print(k,'music chroma likeness',round(float(np.nanmean(q)),3),'peak',round(float(np.abs(a).max()),2))
    e=lambda x:librosa.onset.onset_strength(y=librosa.resample(x.mean(1),orig_sr=SRO,target_sr=22050),sr=22050,hop_length=128);x,y=e(music),e(om);m=min(len(x),len(y));print('   rhythm corr',round(float(np.corrcoef(x[:m],y[:m])[0,1]),2))
    old=sf.read(s.w+'new_v1.wav')[0]
    sf.write(s.w+'new.wav',lim(a),SRO,subtype='PCM_24');z=lambda b:int(max(0,s.T((b-1)*4))*SRO);ab=[];gap=np.zeros((int(.6*SRO),2));w=int(.03*SRO)
    def cut(x,a1,b1):
        y=x[z(a1):z(b1)].copy();r=np.linspace(0,1,w)[:,None];y[:w]*=r;y[-w:]*=r[::-1];return y
    for a1,b1 in spots:ab+=[cut(old,a1,b1),gap,cut(lim(a),a1,b1),gap,gap]
    sf.write(s.w+'ab.wav',np.concatenate(ab),SRO,subtype='PCM_24')
for a in sys.argv[1:]:go(a,{'miss':[(1,9),(36,44),(52,60)],'gone':[(1,9),(45,53),(93,101),(109,117)]}[a])
