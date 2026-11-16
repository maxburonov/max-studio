import numpy as np,sys
exec(open('mods.py').read().split("ref=None")[0])
L=10465
def ld(p): return load(p)[L:L+len(x)].mean(1)
def H(y,r,N=8192):
    # averaged cross-spectrum estimate
    from scipy.signal import csd
    f,Pxy=csd(r,y,sr,nperseg=N); f,Pxx=welch(r,sr,nperseg=N); f,Pyy=welch(y,sr,nperseg=N)
    h=Pxy/Pxx; coh=np.abs(Pxy)**2/(Pxx*Pyy); return f,h,coh
r=ld(B+'learn/m_Vocal_1 modules/all off.wav')
for nm in sys.argv[1:]:
    y=ld(B+'learn/m_Vocal_1 modules/'+nm+'.wav'); n=min(len(y),len(r))
    f,h,coh=H(y[:n],r[:n])
    ph=np.unwrap(np.angle(h)); gd=-np.gradient(ph,2*np.pi*f)*sr
    print('==',nm)
    for c in [40,60,80,100,120,150,200,300,500,1000,2000,3000,5000,6000,7000,8000,10000,12000,16000]:
        k=np.argmin(abs(f-c)); print(f'{c:6d} {20*np.log10(abs(h[k])):+6.2f} dB  gd {gd[k]:7.1f} smp  coh {coh[k]:.3f}')
