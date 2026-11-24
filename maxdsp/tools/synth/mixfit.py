# Mix-fit profile of a set of wavs: octave-band balance, top-end share, slope, crest factor, stereo width, low-end mono.
# usage: mixfit.py <label>=<glob> ...   Prints the median per label. Used to compare Max Synth renders with commercial preset previews
# (only measurements are kept; the reference audio is not part of the repository).
import sys,glob,numpy as np,wave,struct
def load(fn):
    w=wave.open(fn); n=w.getnchannels(); sw=w.getsampwidth(); raw=w.readframes(w.getnframes()); sr=w.getframerate()
    if sw==2: x=np.frombuffer(raw,'<i2').astype(float)/32768
    elif sw==3: b=np.frombuffer(raw,'u1').reshape(-1,3); x=((b[:,0].astype(np.int32)|(b[:,1].astype(np.int32)<<8)|(b[:,2].astype(np.int32)<<16))<<8>>8).astype(float)/8388608
    else: x=np.frombuffer(raw,'<i4').astype(float)/2147483648
    x=x.reshape(-1,n); return (x[:,0],x[:,1] if n>1 else x[:,0],sr)
BANDS=[(20,60),(60,120),(120,250),(250,500),(500,1000),(1000,2000),(2000,4000),(4000,8000),(8000,16000)]
def prof(fn):
    L,R,sr=load(fn); M=0.5*(L+R); S=0.5*(L-R)
    act=np.abs(M)>10**(-50/20)
    if act.sum()<sr//4: return None
    n=1<<15; hop=n//2; acc=np.zeros(n//2+1); accS=np.zeros(n//2+1); k=0
    for i in range(0,len(M)-n,hop):
        w=np.hanning(n); acc+=np.abs(np.fft.rfft(M[i:i+n]*w))**2; accS+=np.abs(np.fft.rfft(S[i:i+n]*w))**2; k+=1
    if k==0: return None
    fr=np.fft.rfftfreq(n,1/sr); tot=acc[(fr>20)&(fr<16000)].sum()+1e-20
    b=[10*np.log10(acc[(fr>=lo)&(fr<hi)].sum()/tot+1e-12) for lo,hi in BANDS]
    hf6=10*np.log10(acc[(fr>6000)&(fr<16000)].sum()/tot+1e-12); hf10=10*np.log10(acc[(fr>10000)&(fr<20000)].sum()/tot+1e-12)
    # slope of the band levels (per-octave energy) between 500 Hz and 8 kHz
    xs=np.arange(4,8); slope=np.polyfit(xs,[b[i] for i in xs],1)[0]
    cen=(acc*fr).sum()/acc.sum()
    rms=np.sqrt((M[act]**2).mean()); crest=20*np.log10(np.abs(M).max()/rms)
    width=10*np.log10(accS.sum()/(acc.sum()+1e-20)+1e-12); lowS=10*np.log10(accS[fr<150].sum()/(acc[fr<150].sum()+1e-20)+1e-12)
    return b+[hf6,hf10,slope,cen,crest,width,lowS]
def main(args):
    names=[f'{lo}-{hi}' for lo,hi in BANDS]+['>6k','>10k','slope dB/oct','centroid Hz','crest dB','side/mid dB','side<150 dB']
    rows={}
    for a in args:
        lab,g=a.split('=',1); P=[p for p in (prof(f) for f in sorted(glob.glob(g))) if p]
        if P: rows[lab]=(len(P),np.median(np.array(P),axis=0),np.percentile(np.array(P),25,axis=0),np.percentile(np.array(P),75,axis=0))
    print(f'{"":14s}'+''.join(f'{l[:16]:>17s}' for l in rows)); print(f'{"files":14s}'+''.join(f'{v[0]:17d}' for v in rows.values()))
    for i,nm in enumerate(names): print(f'{nm:14s}'+''.join(f'{v[1][i]:8.1f}[{v[2][i]:6.1f}..{v[3][i]:6.1f}]'[:17].rjust(17) for v in rows.values()))
if __name__=='__main__': main(sys.argv[1:])
