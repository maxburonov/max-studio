import numpy as np,soundfile as sf,librosa,glob,json
from scipy.signal import butter,sosfiltfilt
m,SR=sf.read('mix.wav');sp=60/127
g=sf.read('stems/gtr.wav')[0].mean(1);print('guitar tuning cents',[round(100*librosa.estimate_tuning(y=g[int(a*4*sp*SR):int((a+16)*4*sp*SR)],sr=SR)) for a in(0,24,48,80)])
B=((20,60),(60,120),(120,300),(300,800),(800,2500),(2500,6000),(6000,12000),(12000,20000))
def bands(y):
    y=y.mean(1) if y.ndim==2 else y;S=np.abs(np.fft.rfft(y))**2;F=np.fft.rfftfreq(len(y),1/SR);t=S.sum();return ' '.join('%5.1f'%(10*np.log10(S[(F>=a)&(F<b)].sum()/t+1e-9)) for a,b in B)
for n,a,z in(('intro',1,9),('verse',18,21),('drop',24,35),('chorus',48,55),('verse2',60,69),('break',72,79),('drop2',80,91),('drop3',94,109)):
    y=m[int((a-1)*4*sp*SR):int(z*4*sp*SR)];print(n.ljust(7),'rms %.1f'%(20*np.log10(np.sqrt((y**2).mean()))),bands(y),'width %.2f'%(np.std(y[:,0]-y[:,1])/np.std(y.sum(1))))
c=lambda y:librosa.feature.chroma_cqt(y=y,sr=22050,hop_length=2048)
h=sum(sf.read(f'stems/{k}.wav')[0].mean(1) for k in('chord','pad','bass','arp','lead'));h=librosa.resample(h,orig_sr=SR,target_sr=22050)
o=sum(np.fromfile(f'/tmp/sr/ring/{n}.f32','f') for n in('Guitar.h','Bass.b','Synth.h'))[int(.4794*44100):];o=librosa.resample(o,orig_sr=44100,target_sr=22050)
r=[]
for b in range(23,119):
    a,z=int(b*4*sp*22050),int((b*4+4)*sp*22050);x=c(h[a:z]).mean(1);y=c(o[a:z]).mean(1);r.append((round(float(x@y/np.linalg.norm(x)/np.linalg.norm(y)),2),b+1))
print('harmony vs song mean',np.mean([x for x,_ in r]),'worst',sorted(r)[:12])
