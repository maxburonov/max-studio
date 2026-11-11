# Run on the Mac (numpy only): reads the round-2 stems (pan modes / laws, envelopes) and prints gains.
import numpy as np, struct, glob, os, sys
def rd(f):
    b=open(f,'rb').read(); i=12
    while i<len(b):
        cid=b[i:i+4]; sz=struct.unpack('<I',b[i+4:i+8])[0]
        if cid==b'fmt ': ch=struct.unpack('<H',b[i+10:i+12])[0]; sr=struct.unpack('<I',b[i+12:i+16])[0]
        if cid==b'data': return sr, np.frombuffer(b[i+8:i+8+sz],dtype='<f4').reshape(-1,ch).astype(float)
        i+=8+sz+(sz&1)
A=10**(-12/20)
def main():
    base=sys.argv[1] if len(sys.argv)>1 else os.path.expanduser("~/Music/Max Studio Test/DAW Study Reaper/r2")
    for d in sorted(glob.glob(base+"/p_*")):
        print("==",os.path.basename(d))
        for f in sorted(glob.glob(d+"/*.wav")):
            sr,x=rd(f); n=os.path.basename(f)[:-4]; seg=x[int(0.2*sr):int(0.7*sr)]
            if n.startswith('m'):
                m=seg.mean(0)/0.5; print(f" {n} mono gL={m[0]:.6f} gR={m[1]:.6f}")
            else:
                t=np.arange(len(seg))/sr; r=[]
                for c in range(2):
                    for fr in (1000,2000): r.append(2*abs(np.sum(seg[:,c]*np.exp(-2j*np.pi*fr*t)))/len(seg)/A)
                print(f" {n} st LL={r[0]:.6f} RL={r[1]:.6f} LR={r[2]:.6f} RR={r[3]:.6f}")
    for f in sorted(glob.glob(base+"/e_env/*.wav")):
        sr,x=rd(f); n=os.path.basename(f)[:-4]
        print(f" {n}: "+" ".join(f"{x[min(int(k*sr/100),len(x)-1),0]/0.5:.5f}" for k in range(0,101,10)))

if __name__=="__main__":
    main()
