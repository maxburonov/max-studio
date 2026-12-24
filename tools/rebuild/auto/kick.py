# a kick from three samples: sub (tuned), punch, click; each only in its own band, in phase where the bands meet
from sound import *
KF=sorted(glob.glob('/tmp/ar/kicks/**/*.wav',recursive=True)+glob.glob('/tmp/ar/kicks/**/*.aif',recursive=True))
def ldk(f):
    y,q=sf.read(f,always_2d=True);y=y.mean(1);y/=np.abs(y).max()+1e-9;k=np.where(np.abs(y)>.03)[0][0];y=y[max(0,k-int(.0005*q)):][:int(.9*q)]
    if q!=SRO:y=librosa.resample(y,orig_sr=q,target_sr=SRO)
    return np.pad(y,(0,max(0,int(.5*SRO)-len(y))))[:int(.9*SRO)]
bd=lambda y,lo,hi:sosfiltfilt(butter(4,[lo,hi] if lo and hi else (hi or lo),'bandpass' if lo and hi else ('lowpass' if hi else 'highpass'),fs=SRO,output='sos'),y)
def info(f):
    try:y=ldk(f)
    except Exception:return None
    e=lambda x:float((x**2).sum());sub,pu,mid,ck=(bd(y,28,85),bd(y,95,260),bd(y,260,1500),bd(y,2000,9000));t=e(y)+1e-9
    tl=y[int(.06*SRO):int(.30*SRO)];S=np.abs(np.fft.rfft(tl*np.hanning(len(tl)),2**17));fr=np.fft.rfftfreq(2**17,1/SRO);m=(fr>32)&(fr<95);f0=float(fr[m][S[m].argmax()])
    en=np.sqrt(np.convolve(sub**2,np.ones(960)/960,'same'));d=20*np.log10(en/en.max()+1e-6);k=int(en.argmax());ln=next((i-k for i in range(k,len(d)) if d[i]<-18),len(d)-k)/SRO
    a=int(.03*SRO);pk=lambda x:float(np.abs(x[:a]).max())
    return dict(f=f,n=os.path.basename(f),his='HIS_' in f or '/kk/0' in f,sub=e(sub)/t,f0=f0,ln=ln,pun=pk(pu),pcrest=pk(pu)/(np.sqrt((pu[int(.08*SRO):int(.2*SRO)]**2).mean())+1e-4),mid=e(mid)/t,ck=pk(ck),cklen=float(np.sqrt((ck[int(.03*SRO):int(.1*SRO)]**2).mean())/(pk(ck)+1e-6)))
def build(root,bpm,want_len=None):
    fn='/tmp/ar/kinfo.json'
    K=json.load(open(fn)) if os.path.exists(fn) else [x for x in Parallel(2)(delayed(info)(f) for f in KF) if x];json.dump(K,open(fn,'w'))
    L=want_len or min(.30,.62*60/bpm);st=lambda x:12*np.log2(x)
    # the note of the sub: the key's root or fifth that needs the least retuning, between 41 and 62 Hz
    tg=[440*2**((m-69)/12) for m in range(28,36) if (m-root)%12 in(0,7)]
    def sc(x):
        s_=min(tg,key=lambda q:abs(st(q/x['f0'])));return abs(st(s_/x['f0']))*.35+abs(x['ln']-L)*9-6*x['sub']-(1.2 if x['his'] else 0),s_
    A=min((x for x in K if x['sub']>.45 and x['ln']>.09),key=lambda x:sc(x)[0]);t=sc(A)[1]
    B=max((x for x in K if x['n']!=A['n']),key=lambda x:3.2*x['pun']+.05*min(30,x['pcrest'])+1.2*min(.35,x['mid'])+(.35 if x['his'] else 0))
    C=max((x for x in K if x['n'] not in(A['n'],B['n'])),key=lambda x:2.2*min(.6,x['ck'])-6*x['cklen']+(.12 if x['his'] else 0))
    a=pitch(ldk(A['f'])[:,None],SRO,st(t/A['f0']))[:,0];b=ldk(B['f']);c=ldk(C['f']);n=int(.62*SRO);z=lambda y:np.pad(y,(0,max(0,n-len(y))))[:n]
    a,b,c=bd(z(a),None,95),bd(z(b),95,2200),bd(z(c),2200,None)
    # phase: the punch is moved (up to 4 ms) and flipped until it adds to the sub where they meet
    w=int(.09*SRO);aa,best=bd(a,60,170)[:w],None;bb=bd(b,60,170)
    for s_ in range(-int(.004*SRO),int(.004*SRO),6):
        for g in(1,-1):
            v=float((aa*np.roll(bb,s_)[:w]*g).sum())
            if best is None or v>best[0]:best=(v,s_,g)
    b=np.roll(b,best[1])*best[2]
    if best[1]>0:b[:best[1]]=0
    e=np.exp(-np.maximum(0,np.arange(n)/SRO-L*.55)/(L*.38));a=a/np.abs(a).max()*1.0*e;b=b/np.abs(b).max()*1.0*np.exp(-np.arange(n)/SRO/.085);c=c/np.abs(c).max()*.85*np.exp(-np.arange(n)/SRO/.018)
    y=np.tanh(1.35*(a+b+c));y/=np.abs(y).max();y[-480:]*=np.linspace(1,0,480)
    return np.stack([y,y],1),dict(sub=(A['n'],round(A['f0'],1),'->',round(t,1)),punch=(B['n'],'shift ms',round(best[1]/SRO*1000,2),'flip' if best[2]<0 else 'same'),click=C['n'])
def bands(y):
    y=y[:,0] if y.ndim>1 else y;e=lambda lo,hi:10*np.log10((bd(y,lo,hi)[:int(.25*SRO)]**2).mean()+1e-12);p=20*np.log10(np.abs(y).max()+1e-9);return [round(e(lo,hi)-p,1) for lo,hi in((30,90),(90,250),(250,1500),(2000,9000))]
if __name__=='__main__':
    print('one sample (before)',bands(ldk('/tmp/rb/src/Audio/NW_TM_kick_bright_dawn.wav')))
    for k,r,b in(('miss',4,85),('gone',7,122)):
        y,i=build(r,b);print(k,i,'layered',bands(y));sf.write(f'/tmp/ar/{k}/kick.wav',y*.9,SRO)
