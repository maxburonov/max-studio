import numpy as np,subprocess
B="/mnt/user-data/uploads/Plugin Lab/Instinct 3 test/Instinct/"; sr=48000; L=10454
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
ins=np.arange(-48,1,3)
def harm(seg,f0=1000):
    n=len(seg); w=np.blackman(n); X=np.abs(np.fft.rfft(seg*w)); f=np.fft.rfftfreq(n,1/sr)
    a=lambda fr: np.max(X[(f>fr-15)&(f<fr+15)])
    h1=a(f0); return 20*np.log10(h1/np.sum(w)*2), 20*np.log10(a(2*f0)/h1), 20*np.log10(a(3*f0)/h1)
print('drive  '+'  '.join(f'{v:>14d}' for v in ins[::3]))
for dv in [0,25,50,75,100]:
    y=load(B+f'asis_Saturate_Drive_-_{dv}/levels.wav')[:,0]; row=[]
    for k in range(0,len(ins),3):
        a=L+int((k*0.4+0.15)*sr); seg=y[a:a+int(0.2*sr)]; g,h2,h3=harm(seg); row.append(f'{g-ins[k]:+5.1f} {h2:4.0f}/{h3:4.0f}')
    print(f'{dv:5d}  '+'  '.join(row))
print('(each cell: gain dB, H2 / H3 dB re fundamental)')
d=load(B+'asis_default/voice.wav')
for dv in [0,50,100]:
    y=load(B+f'asis_Saturate_Drive_-_{dv}/voice.wav'); n=min(len(y),len(d))
    print(f'voice: Drive {dv} vs default (20): diff {10*np.log10(np.mean((y[:n]-d[:n])**2)/np.mean(d[:n]**2)+1e-30):.1f} dB, level {10*np.log10(np.mean(y[:n]**2)/np.mean(d[:n]**2)):+.2f} dB')
