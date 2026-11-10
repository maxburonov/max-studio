import sys; sys.path.insert(0,'/tmp/claude-0/at/tools'); from w import rd; import numpy as np
D='/tmp/claude-0/at/data/'
x,_=rd(D+'_signals/sweep.wav')
def resp(s, ch=0):
    y,_=rd(D+s+'/sweep.wav'); n=len(y)
    X=np.fft.rfft(x[:,0],n); Y=np.fft.rfft(y[:,ch],n)
    f=np.fft.rfftfreq(n,1/48000)
    H=Y/(X+1e-12*np.abs(X).max())
    return f,H
F=[30,50,80,120,200,400,700,1000,2000,3000,4000,6000,8000,10000,12000,15000,18000]
if __name__=='__main__':
    for s in sys.argv[1:]:
        f,H=resp(s); out=[]
        for q in F:
            m=(f>q/1.06)&(f<q*1.06); out.append(20*np.log10(np.abs(H[m]).mean()))
        print('%-22s'%s[:22],' '.join('%+5.1f'%v for v in out))
    print(' '*22,' '.join('%5d'%q for q in F))
