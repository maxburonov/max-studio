import sys; sys.path.insert(0,'/tmp/claude-0/at/tools'); from w import rd; import numpy as np
D='/tmp/claude-0/at/data/'
def lat(x,y):
    n=min(len(x),len(y),96000); c=np.fft.irfft(np.fft.rfft(y[:n],2*n)*np.conj(np.fft.rfft(x[:n],2*n)))
    return int(np.argmax(c[:4000]))
def levels(setting, ch=0):
    x,_=rd(D+'_signals/levels.wav'); y,_=rd(D+setting+'/levels.wav')
    L=576; out=[]
    for k in range(17):
        a=int((k*0.4+0.1)*48000); b=int((k*0.4+0.35)*48000)
        xi=x[a:b,0]; yo=y[a+L:b+L,ch]
        out.append((20*np.log10(np.sqrt((xi**2).mean())*np.sqrt(2)), 20*np.log10(np.sqrt((yo**2).mean())/np.sqrt((xi**2).mean()))))
    return out
if __name__=='__main__':
    x,_=rd(D+'_signals/sweep.wav'); y,_=rd(D+'default/sweep.wav')
    print('latency sweep', lat(x[:,0],y[:,0]))
    x,_=rd(D+'_signals/voice.wav'); y,_=rd(D+'default/voice.wav')
    print('latency voice', lat(x[:,0],y[:,0]), 'L vs R output diff dB', 10*np.log10(((y[:,0]-y[:,1])**2).sum()/(y[:,0]**2).sum()))
    for s in sys.argv[1:]:
        print(s, ' '.join('%.0f:%+.2f'%l for l in levels(s)))
