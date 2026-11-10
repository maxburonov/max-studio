# (287) the gain tables made safe where no measurement reached: the fit left free cells with any value there
# (Air at band levels -6..+3 dB: +98..+391 dB; Gated/Crush below -45 dB: down to -16468 dB) - a hot vocal or the
# SC Tilt took the detector there and the output blew up (the harsh, clipping burst in the user's clip).
# A cell is kept when the Lab signals reached it in a band the mode uses (> 40 ms of them) and it is not an outlier
# against its neighbours; the others are filled: linear between kept cells, below the lowest kept cell its gain held,
# above the highest the slope of the last kept cells held within -1..0 dB per dB (never more than a flat output).
import sys, numpy as np
T=np.load(sys.argv[1]); ft=np.load(sys.argv[2]); out=sys.argv[3]
vis=np.load('/tmp/claude-0/at/san/visited.npy'); visw=np.load('/tmp/claude-0/at/san/visited_wide.npy')
mb=ft[18:38].reshape(5,4); wide=[0,0,0,1,1]
def fix(row,ok):
    r=row.astype(float).copy(); n=len(r)
    ok=ok.copy()
    for it in range(3):                      # outliers: far from both neighbours' line, or absurd
        idx=np.where(ok)[0]
        for k,j in enumerate(idx):
            if abs(r[j])>40: ok[j]=False; continue
            if 0<k<len(idx)-1:
                a,b=idx[k-1],idx[k+1]; line=r[a]+(r[b]-r[a])*(j-a)/(b-a)
                if abs(r[j]-line)>9: ok[j]=False
    idx=np.where(ok)[0]
    if len(idx)<2: return np.zeros(n),ok
    y=np.interp(np.arange(n),idx,r[idx])
    lo,hi=idx[0],idx[-1]
    y[:lo]=r[lo]
    sl=(r[hi]-r[idx[max(0,len(idx)-3)]])/max(1,hi-idx[max(0,len(idx)-3)])/3.0   # dB per dB
    sl=min(0.0,max(-1.0,sl))
    for j in range(hi+1,n): y[j]=r[hi]+sl*3.0*(j-hi)
    return y,ok
T2=T.copy(); rep=[]
for m in range(T.shape[0]):
    mode=min(m,4) if m<5 else 0
    if m<5 and wide[m]: v=visw>2000
    else:
        use=[b for b in range(4) if mb[mode][b]>-200]
        v=(vis[use]>2000).any(0)
    for a in range(T.shape[1]):
        T2[m,a],ok=fix(T[m,a],v)
        d=np.abs(T2[m,a]-T[m,a]); rep.append((m,a,int((~ok).sum()),float(d.max())))
# the modes measured at the default Amount only (29 %; Expand, Air, Crush, Gated): the rows above it are that row
# scaled up, not measured - at band levels from -12 dB up their boost is held at the measured one (Expand at 70 %
# made +24 dB on the loud parts, where the presets themselves add +6..9 dB of Output)
for m in range(1,5):
    t29=T2[m,1]*0.29/0.25
    for a in range(2,T.shape[1]):
        for j in range(20,31): T2[m,a,j]=min(T2[m,a,j],max(0.0,t29[j]))
# every cell within -90..+24 dB
T2=np.clip(T2,-90,24)
np.save(out,T2)
np.set_printoptions(precision=1,suppress=True,linewidth=250)
for r in rep: print('mode %d amount row %d: %d cells filled, largest change %.1f dB'%r)
for m in range(T.shape[0]): print(m,T2[m].min(),T2[m].max())
print(T2[2][3]); print(T2[4][3]); print(T2[1][3]); print(T2[3][3])
