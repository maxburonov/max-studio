# RMVPE pitch (the RVC project's model, MIT) through ONNX Runtime; mel front end written here from the published
# parameters (16 kHz, 128 mel 30..8000 Hz HTK scale, Slaney area norm, n_fft = win = 1024, hop 160, centred, log clamp 1e-5)
import numpy as np, wave, sys, time, onnxruntime as ort
from scipy.signal import resample_poly
def rd(f):
    w=wave.open(f); n=w.getnframes(); sw=w.getsampwidth(); ch=w.getnchannels(); sr=w.getframerate(); b=w.readframes(n)
    if sw==2: x=np.frombuffer(b,'<i2').astype(np.float64)/32768
    else:
        a=np.frombuffer(b,np.uint8).reshape(-1,3).astype(np.int32); x=(a[:,0]|(a[:,1]<<8)|(a[:,2]<<16)); x=np.where(x>=1<<23,x-(1<<24),x)/float(1<<23)
    return x.reshape(-1,ch).mean(1), sr
def melbank(sr=16000,n_fft=1024,n_mels=128,fmin=30.0,fmax=8000.0):
    hz2mel=lambda f: 2595.0*np.log10(1.0+np.asarray(f)/700.0); mel2hz=lambda m: 700.0*(10.0**(np.asarray(m)/2595.0)-1.0)
    mpts=np.linspace(hz2mel(fmin),hz2mel(fmax),n_mels+2); hz=mel2hz(mpts)
    fft=np.linspace(0,sr/2,n_fft//2+1)
    W=np.zeros((n_mels,n_fft//2+1))
    for i in range(n_mels):
        lo,c,hi=hz[i],hz[i+1],hz[i+2]
        W[i]=np.maximum(0,np.minimum((fft-lo)/(c-lo),(hi-fft)/(hi-c)))
    W*= (2.0/(hz[2:]-hz[:-2]))[:,None]       # Slaney area normalisation
    return W.astype(np.float32)
def logmel(x):
    n_fft=1024; hop=160
    xp=np.pad(x,(n_fft//2,n_fft//2),mode='reflect')
    nfr=1+(len(xp)-n_fft)//hop
    win=(0.5-0.5*np.cos(2*np.pi*np.arange(n_fft)/n_fft)).astype(np.float32)
    idx=np.arange(n_fft)[None,:]+hop*np.arange(nfr)[:,None]
    W=melbank(); out=np.empty((128,nfr),np.float32)
    for s in range(0,nfr,4000):
        fr=xp[idx[s:s+4000]].astype(np.float32)*win
        mag=np.abs(np.fft.rfft(fr,axis=1)).astype(np.float32)
        out[:,s:s+4000]=np.log(np.maximum(W@mag.T,1e-5))
    return out
_sess=None
def salience(x16):
    global _sess
    if _sess is None:
        o=ort.SessionOptions(); o.intra_op_num_threads=2
        _sess=ort.InferenceSession('/home/claude/aimodels/rmvpe.onnx',o,providers=['CPUExecutionProvider'])
    mel=logmel(x16); n=mel.shape[1]
    # in pieces of 32 s (with 1 s on each side), the model's length padded to a multiple of 32 frames
    out=np.zeros((n,360),np.float32); L=3200; pad=100
    for s in range(0,n,L):
        a=max(0,s-pad); b=min(n,s+L+pad); seg=mel[:,a:b]; m=seg.shape[1]; q=32*((m-1)//32+1)
        segp=np.pad(seg,((0,0),(0,q-m)))
        h=_sess.run(None,{'input':segp[None].astype(np.float32)})[0][0][:m]
        out[s:min(n,s+L)]=h[s-a:s-a+min(L,n-s)]
    return out
CM=np.pad(20*np.arange(360)+1997.3794084376191,(4,4))
def decode(sal,thr=0.03):
    c=np.argmax(sal,1); sp=np.pad(sal,((0,0),(4,4))); c4=c+4
    idx=c4[:,None]+np.arange(-4,5)[None,:]
    w=np.take_along_axis(sp,idx,1); cm=CM[idx]
    cents=(w*cm).sum(1)/np.maximum(w.sum(1),1e-9)
    conf=sal.max(1); cents[conf<=thr]=0
    return cents, conf      # cents re 10 Hz (0 = unvoiced)
if __name__=='__main__':
    x,sr=rd(sys.argv[1]); t0=time.time()
    x16=resample_poly(x,1,3) if sr==48000 else resample_poly(x,16000,sr)
    sal=salience(x16); cents,conf=decode(sal)
    # to our cents (re 440 Hz = 6900? our tracker: cents re C0?) -> written as Hz
    hz=np.where(cents>0,10*2**(cents/1200),0)
    np.savetxt(sys.argv[2],np.stack([np.arange(len(hz))*0.01,hz,conf],1),fmt='%.3f %.3f %.4f')
    print('frames',len(hz),'voiced %.1f %%'%(100*(hz>0).mean()),'%.1f s'%(time.time()-t0))
