import numpy as np,soundfile as sf,librosa
SR=48000;OFF=.13998;sp=60/109
a,_=sf.read('new_with_vocal.wav');m,_=sf.read('new_music.wav')
z=lambda n:sf.read(n+'.wav')[0]
NS=len(a);f=lambda x:np.pad(x,((0,max(0,NS-len(x))),(0,0)))[:NS]
om=sum(f(z(n)) for n in 'drums bass guitar keys synth other perc'.split());o=om+f(z('lead'))+f(z('bv'))
db=lambda x:10*np.log10((x**2).mean()+1e-12)
print('sec  orig  new (dB)')
for b0,b1 in((1,9),(9,17),(17,25),(25,41),(41,49),(49,57),(57,61),(61,65),(65,79),(79,81),(81,91),(91,104),(104,106),(107,113),(113,115)):
    s=slice(int((OFF+(b0-1)*4*sp)*SR),int((OFF+(b1-1)*4*sp)*SR));print(b0,'%.1f %.1f | music only %.1f %.1f'%(db(o[s]),db(a[s]),db(om[s]),db(m[s])))
S=lambda x:np.abs(librosa.stft(x[SR*52:SR*88].mean(1),n_fft=8192))**2
A,O=S(m).mean(1),S(om).mean(1);fr=np.fft.rfftfreq(8192,1/SR)
print('chorus bands new-orig dB',[(int(l),round(10*np.log10(A[(fr>=l)&(fr<h)].sum()/O[(fr>=l)&(fr<h)].sum()),1)) for l,h in((25,60),(60,120),(120,250),(250,500),(500,1000),(1000,2000),(2000,4000),(4000,8000),(8000,16000))])
e=lambda x:librosa.onset.onset_strength(y=librosa.resample(x.mean(1),orig_sr=SR,target_sr=22050),sr=22050,hop_length=128)
x,y=e(m),e(om);n=min(len(x),len(y));x=x[:n]-x[:n].mean();y=y[:n]-y[:n].mean()
c=[(x[max(0,k):n+min(0,k)]*y[max(0,-k):n-max(0,k)]).sum() for k in range(-40,41)];k=int(np.argmax(c))-40;print('time shift new vs orig ms',k*128/22050*1000,'corr',round(max(c)/np.sqrt((x*x).sum()*(y*y).sum()),2))
C=[librosa.feature.chroma_cqt(y=librosa.resample(q.mean(1),orig_sr=SR,target_sr=22050),sr=22050) for q in(m,om)];q=(C[0]*C[1]).sum(0)/(np.linalg.norm(C[0],axis=0)*np.linalg.norm(C[1],axis=0)+1e-9);print('chroma likeness of the whole music',round(float(np.nanmean(q)),3))
