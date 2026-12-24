from read import *
import subprocess,struct,re
from scipy.signal import fftconvolve,sosfilt
from joblib import Parallel,delayed
LIB=json.load(open('/tmp/rb/feat.json'));SRO=48000
FL={os.path.basename(f):f for f in glob.glob('/tmp/rb/lib/**/*.wav',recursive=True)}
def ld(n):
    y,q=sf.read(FL.get(n,n),always_2d=True);y=y/np.abs(y).max();k=np.where(np.abs(y).max(1)>.01)[0][0];return y[max(0,k-int(.001*q)):][:,[0,-1]],q
def pitch(y,q,d):
    r=2**(d/12)*q/SRO;n=int(len(y)/r)-2;x=np.arange(n)*r
    if r>1.02:y=sosfiltfilt(butter(8,min(.98,.92/r),output='sos'),y,axis=0)
    i=x.astype(int);f=(x-i)[:,None];p=lambda k:y[np.clip(i+k,0,len(y)-1)];a,b,c,e=p(-1),p(0),p(1),p(2);return b+.5*f*(c-a+f*(2*a-5*b+4*c-e+f*(3*(b-c)+e-a)))
b_=lambda r:os.path.basename(r['f'])
def inst():
    I={}
    for r in LIB:
        n=b_(r)
        if 'midi' not in r or r.get('psd',9)>.25 or r['harm']<.78 or r['corr']<-.2 or r['att']>.09 or r['t20']<.12:continue
        if re.search('synth shot|pluck',n,re.I) and r['midi']>46 and 'Bass' not in n:I[n]=[(n,r['midi'])]
        if re.search('bass',n,re.I) and 26<=r['midi']<44:I['BASS '+n]=[(n,r['midi'])]
    I['Keyzone Piano']=[(n,m) for n in FL for k,m in(('C2',36),('F2',41),('C3',48),('F3',53),('C4',60),('F4',65),('C5',72)) if n.startswith(f'Keyzone Piano {k} ')]
    I['KSHMR Acoustic Guitar']=[('KSHMR Acoustic Guitar Single Note 03 - Long (A).wav',57.),('KSHMR Acoustic Guitar Single Note 04 - Long (C).wav',60.),('KSHMR Acoustic Guitar Single Note 05 - Long (D#).wav',74.93)]
    for p,n in((48,'strings'),(49,'slow strings'),(61,'brass'),(4,'e-piano'),(24,'nylon guitar'),(25,'steel guitar'),(27,'clean guitar'),(89,'warm pad'),(0,'piano'),(33,'finger bass'),(38,'synth bass')):I['free: '+n]=p
    return I
def midi_file(notes,prog,bpm,fn):
    T=480;ev=[]
    for p,b,l,v in notes:ev+=[(round(b*T),1,p,v),(round((b+l)*T),0,p,0)]
    d=bytearray(b'\x00\xff\x51\x03'+int(6e7/bpm).to_bytes(3,'big')+bytes([0,0xc0,prog]));t=0
    def vl(n):
        o=[n&127];n>>=7
        while n:o.append(n&127|128);n>>=7
        return bytes(reversed(o))
    for a,on,p,v in sorted(ev):d+=vl(a-t)+bytes([0x90 if on else 0x80,p,v]);t=a
    d+=b'\x00\xff\x2f\x00';open(fn,'wb').write(b'MThd'+struct.pack('>IHHH',6,0,1,T)+b'MTrk'+struct.pack('>I',len(d))+d)
def play(z,notes,sp,dur,rel=.09,tag='x'):
    """notes in beats from 0"""
    n=int(dur*SRO);o=np.zeros((n+SRO*6,2))
    if isinstance(z,int):
        m=f'/tmp/ar/_{tag}.mid';midi_file(notes,z,60/sp,m);subprocess.run(['fluidsynth','-ni','-g','0.7','-r',str(SRO),'-R','0','-C','0','-F',m+'.wav','/usr/share/sounds/sf2/FluidR3_GM.sf2',m],capture_output=True);y,_=sf.read(m+'.wav');k=min(len(y),n);o[:k]=y[:k];return o[:n]
    zs=[(ld(f),m) for f,m in z];C={}
    for p,b,l,v in notes:
        k=(p,round(l,2))
        if k not in C:
            (y,q),m=min(zs,key=lambda q:abs(q[1]-p));y=pitch(y[:int(q*6)],q,p-m);N_=min(len(y),int((l*sp+rel*5)*SRO));y=y[:N_].copy();h=int(l*sp*SRO)
            if N_>h:y[h:]*=np.exp(-np.arange(N_-h)/SRO/rel)[:,None]
            f=min(N_,240);y[-f:]*=np.linspace(1,0,f)[:,None];C[k]=y
        y=C[k];i=int(b*sp*SRO)
        if i<n:o[i:i+len(y)]+=y[:len(o)-i]*(v/110)**1.7
    return o[:n]
FB=librosa.filters.mel(sr=SRO,n_fft=2048,n_mels=40,fmin=40,fmax=14000)
def look(y):
    y=y.mean(1) if y.ndim>1 else y;S=FB@np.abs(librosa.stft(y,n_fft=2048,hop_length=960))**2;m=10*np.log10(S.mean(1)+1e-9);m=np.maximum(m,m.max()-45);e=np.sqrt(S.sum(0));return m-m.max(),e/(e.max()+1e-9)
def choose(s,g,notes,bass=False,bars=4):
    nn=np.array([sum(b*4<=x[1]<(b+bars)*4 for x in notes) for b in range(s.bars-bars)]);lv=np.max([s.lv[k] for k in g],0);w=np.array([lv[b:b+bars].mean() for b in range(s.bars-bars)]);w[nn<4]=-99;b0=int(np.argmax(w));a,z=int(s.T(b0*4)*s.sr),int(s.T((b0+bars)*4)*s.sr)
    ref=look(sum(np.pad(s.mono[k],(0,s.n-len(s.mono[k])))[a:z] for k in g));nt=[[p,b-b0*4,l,v] for p,b,l,v in notes if b0*4<=b<(b0+bars)*4];med=np.median([x[0] for x in nt]);D=[]
    I=[(n,z_) for n,z_ in inst().items() if (n.startswith('BASS') or 'bass' in n)==bass]
    def one(i,n,z_):
        try:m,e=look(play(z_,nt,s.sp,bars*4*s.sp,tag=f'{s.k}{i}'))
        except Exception as ex:return 99,n
        k=min(len(e),len(ref[1]));c=np.corrcoef(e[:k],ref[1][:k])[0,1];far=0 if isinstance(z_,int) else max(0,min(abs(q[1]-med) for q in z_)-9)*.35
        fam={'Guitar':'guitar','Strings':'string','Brass':'brass|trump|sax','Keyboard':'piano|pluck|shot','Synth':'shot|pluck|pad'}.get(g[0],'')
        return float(np.abs(m-ref[0]).mean()+7*(1-c)+far+(0 if bass or re.search(fam,n,re.I) else 2.5)),n
    return sorted(Parallel(2,prefer='threads')(delayed(one)(i,n,z_) for i,(n,z_) in enumerate(I)))[:5],b0
if __name__=='__main__':
    for k in sys.argv[1:]:
        s=Song(k);s.grid();s.levels();J=json.load(open(s.w+'parts.json'));R={};print('==',k)
        for n,p in J['P'].items():
            if n in('Drums','Other') or len(p)<20:continue
            r,b0=choose(s,n.split('+'),p,n=='Bass');R[n]=r[0][1];print(n,'bars',b0+1,[(round(d,1),x[:46]) for d,x in r[:4]])
        json.dump(R,open(s.w+'sounds.json','w'))
