import numpy as np
exec(open('h.py').read().split("for nm in")[0])
y=load(B+'learn/m_Vocal_1 modules/Width.wav')[L:L+len(x)]
m=(y[:,0]+y[:,1])/2; sd=(y[:,0]-y[:,1])/2; n=min(len(m),len(r)); m=m[:n]; sd=sd[:n]; rr=r[:n]
print('mid vs all-off null %.1f'%(10*np.log10(np.mean((m-rr)**2)/np.mean(rr**2))))
f,ps=welch(sd,sr,nperseg=8192); f,pr=welch(rr,sr,nperseg=8192)
for c in [100,150,200,250,300,500,1000,2000,4000,8000,12000,16000]:
    k=np.argmin(abs(f-c)); print(c,'%.1f dB side re input'%(10*np.log10(ps[k]/pr[k])))
from scipy.signal import correlate
c=correlate(sd[sr*5:sr*15],rr[sr*5:sr*15],'full',method='fft'); lag=np.argmax(np.abs(c))-(sr*10-1); print('side xcorr peak lag',lag, 'norm %.3f'%(np.max(np.abs(c))/np.sqrt(np.sum(sd[sr*5:sr*15]**2)*np.sum(rr[sr*5:sr*15]**2))))
