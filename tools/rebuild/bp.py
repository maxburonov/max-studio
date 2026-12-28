import onnxruntime as ort,numpy as np,librosa,sys
s=ort.InferenceSession('/home/claude/max-studio/resources/BasicPitch.onnx',providers=['CPUExecutionProvider'])
print([(i.name,i.shape) for i in s.get_inputs()],[(o.name,o.shape) for o in s.get_outputs()])
OV=30*256;W=43844
for nm in sys.argv[1:]:
    y,_=librosa.load(f'/tmp/rb/{nm}.wav',sr=22050)
    L=len(y);y=np.concatenate([np.zeros(OV//2,'f'),y]);hop=W-OV;res=[]
    for i in range(0,len(y),hop):
        x=y[i:i+W];x=np.pad(x,(0,W-len(x)))[None,:,None].astype('f')
        o=s.run(None,{s.get_inputs()[0].name:x});res.append([a[0] for a in o])
    out=[]
    for k in range(len(res[0])):
        out.append(np.concatenate([r[k][15:-15] for r in res]))
    n=int(L*86/22050)
    sh=[a.shape for a in out];print(nm,sh)
    d={ss.name:a for ss,a in zip(s.get_outputs(),out)}
    np.savez_compressed(f'/tmp/rb/bp_{nm}.npz',**{k.replace(':','_').replace('/','_'):v[:n] for k,v in d.items()})
