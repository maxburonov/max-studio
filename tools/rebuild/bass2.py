import numpy as np,librosa,json,soundfile as sf
BPM=109;sp=60/BPM;s16=sp/4
N=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B']
z=np.load('bass_f0.npz');f0=z['f0'];ft=np.arange(len(f0))*128/11025
y,sr=sf.read('bass.wav',dtype='float32');y=y.mean(1)
# envelope 2 ms of full band
h=96;n=len(y)//h;env=np.sqrt(np.mean(y[:n*h].reshape(n,h)**2,1));et=np.arange(n)*h/sr
from scipy.ndimage import maximum_filter1d,uniform_filter1d
e=uniform_filter1d(env,8)
o=librosa.onset.onset_strength(y=librosa.resample(y,orig_sr=sr,target_sr=22050),sr=22050,hop_length=128,n_fft=1024)
ot=np.arange(len(o))*128/22050
pk=librosa.util.peak_pick(o,pre_max=8,post_max=8,pre_avg=30,post_avg=30,delta=np.percentile(o,99)*.12,wait=12)
t=ot[pk]
b=t/s16;off=(b-np.round(b))*s16*1000
print('onsets',len(t),'offset ms median',np.median(off),'sd',off.std(),'pos16 hist',np.bincount(np.round(b).astype(int)%16,minlength=16))
# grid notes
notes=[]
g=np.round(b).astype(int)
T=list(t)+[len(y)/sr]
for i in range(len(t)):
    a,c=t[i],T[i+1]
    m=(ft>a+.03)&(ft<min(c,a+.4))
    f=f0[m];f=f[~np.isnan(f)]
    if len(f)<4: continue
    p=69+12*np.log2(np.median(f)/440)
    k=(et>=a)&(et<c);ev=e[k]
    if len(ev)<5: continue
    top=ev[:max(5,int(.12*sr/h))].max()
    if top<10**(-45/20): continue
    st=np.argmax(ev);w=np.where(ev[st:]<top*.18)[0]
    d=(st+w[0])*h/sr if len(w) else c-a
    notes.append([float(p),float(a),float(d),float(20*np.log10(top))])
print(len(notes))
json.dump(notes,open('bass_raw.json','w'))
his=json.load(open('his.json'))['BASS']
from collections import Counter
print('his pitch',Counter(N[p%12]+str(p//12-2) for p,*_ in his));print('mine',Counter(N[round(p)%12]+str(round(p)//12-2) for p,*_ in notes))
print('his pos',np.bincount([round(x[1]*4)%16 for x in his],minlength=16))
for bar in list(range(8,24))+list(range(40,48)):
    r=[x for x in notes if bar*4*sp-.03<=x[1]<(bar+1)*4*sp-.03]
    hh=[x for x in his if bar*4-.01<=x[1]<bar*4+3.99]
    print(bar+1,'ME ',' '.join(f"{(x[1]/sp-bar*4):.2f}:{N[round(x[0])%12]}{round(x[0])//12-2}/{x[2]/sp:.2f}" for x in r),'\n   HIS',' '.join(f"{x[1]-bar*4:.2f}:{N[x[0]%12]}{x[0]//12-2}" for x in hh))
