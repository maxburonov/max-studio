import numpy as np, sys, subprocess, os
def ours(wav, out):
    if not os.path.exists(out): subprocess.run(f"/tmp/q/track {wav} > {out}",shell=True)
    d=np.loadtxt(out); return d[:,1]            # cents (A4=6900), 10 ms
def rm(wav,out):
    if not os.path.exists(out): subprocess.run(f"python3 rmvpe_run.py {wav} {out}",shell=True,capture_output=True)
    d=np.loadtxt(out); hz=d[:,1]; return np.where(hz>0,6900+1200*np.log2(np.maximum(hz,1e-9)/440),0), d[:,2]
for case in sys.argv[1:]:
    T=np.genfromtxt(f'st/{case}/truth.csv',delimiter=',',names=True)
    for take in ('reference','vocal'):
        tr=T[take][::2]; mv=T['moving'][::2]>0
        o=ours(f'st/{case}/{take}.wav',f'st/{case}/{take}_ours.txt'); r,conf=rm(f'st/{case}/{take}.wav',f'st/{case}/{take}_rmvpe.txt')
        n=min(len(tr),len(o),len(r)); tr=tr[:n]; mv=mv[:n]; o=o[:n]; r=r[:n]
        for name,x in (('ours ',o),('RMVPE',r)):
            sel=(tr>0)&(x>0); e=np.abs(x[sel]-tr[sel]); oc=np.abs(e-1200)<100; e2=e[~oc]
            msel=sel&mv; em=np.abs(x[msel]-tr[msel]); em=em[np.abs(em-1200)>=100]
            print(f"{case} {take:9s} {name}: voiced recall {100*sel.sum()/max(1,(tr>0).sum()):5.1f} %, false voiced {100*((x>0)&(tr<=0)).sum()/max(1,(tr<=0).sum()):5.1f} %, all median {np.median(e2):4.1f} c p90 {np.percentile(e2,90):5.1f}, octave slips {100*oc.mean():.2f} %, melisma median {np.median(em):4.1f} p90 {np.percentile(em,90):5.1f} c")
