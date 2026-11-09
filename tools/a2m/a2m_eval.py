# scores found notes against the truth: onset F1 (pitch exact, onset within 50 ms), + offset F1 (offset within
# max(50 ms, 20 % of the note)), velocity correlation; drums: per instrument onset F1 (50 ms)
import json, sys, numpy as np
d=sys.argv[1] if len(sys.argv)>1 else '.'
truth=json.load(open(f'{d}/truth.json'))
def match(ref,est,offset=False,tol=0.05):
    used=set(); pairs=[]
    for i,(s,l,p,v) in enumerate(ref):
        best=None
        for j,(s2,l2,p2,v2) in enumerate(est):
            if j in used or p2!=p or abs(s2-s)>tol: continue
            if offset and abs((s2+l2)-(s+l))>max(0.05,0.2*l): continue
            if best is None or abs(s2-s)<abs(est[best][0]-s): best=j
        if best is not None: used.add(best); pairs.append((i,best))
    P=len(pairs)/max(1,len(est)); R=len(pairs)/max(1,len(ref)); F=2*P*R/max(1e-9,P+R)
    return P,R,F,pairs
res={}
for k,ref in truth.items():
    try: est=json.load(open(f'{d}/{k}.found.json'))
    except Exception: continue
    if k=='drums':
        fs=[]
        for p in (36,38,42):
            r=[x for x in ref if x[2]==p]; e=[x for x in est if x[2]==p]
            fs.append(round(match(r,e)[2],3))
        res[k]={'kick':fs[0],'snare':fs[1],'hat':fs[2],'found':len(est),'true':len(ref)}
        continue
    P,R,F,pairs=match(ref,est); _,_,F2,_=match(ref,est,True)
    vr=[ref[i][3] for i,j in pairs]; ve=[est[j][3] for i,j in pairs]
    vc=float(np.corrcoef(vr,ve)[0,1]) if len(pairs)>2 and np.std(ve)>0 else 0
    errs=[abs(est[j][0]-ref[i][0])*1000 for i,j in pairs]
    res[k]={'P':round(P,3),'R':round(R,3),'F1':round(F,3),'F1+off':round(F2,3),'vel_r':round(vc,2),'onset_ms':round(float(np.median(errs)) if errs else -1,1),'found':len(est),'true':len(ref)}
for k,v in res.items(): print(k,v)
