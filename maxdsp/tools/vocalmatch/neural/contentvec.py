# ContentVec / HuBERT base features (fairseq layout, the RVC project's hubert_base.pt), inference written here in numpy
# from the published architecture: 7 conv layers (512 ch, strides 5,2,2,2,2,2,2) -> LayerNorm -> 768 projection ->
# grouped positional conv (128, 16 groups, weight norm) -> post-LN transformer x12 (12 heads, FFN 3072, GELU).
# Weights read without running the checkpoint's pickle (ptread.py).
import numpy as np, sys, time
import os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); import ptread
from scipy.special import erf
from rmvpe_run import rd
from scipy.signal import resample_poly
W=None
def load():
    global W
    if W is None: W={k:v.astype(np.float32) for k,v in ptread.read('/home/claude/aimodels/hubert_base.pt')['model'].items() if hasattr(v,'astype')}
    return W
def gelu(x): return 0.5*x*(1.0+erf(x/np.sqrt(2.0))).astype(np.float32)
def ln(x,g,b,eps=1e-5):
    m=x.mean(-1,keepdims=True); v=((x-m)**2).mean(-1,keepdims=True); return (x-m)/np.sqrt(v+eps)*g+b
def conv1d_stride(x,w,stride):
    # x: (C_in, T) ; w: (C_out, C_in, K)
    cin,T=x.shape; cout,_,K=w.shape; n=(T-K)//stride+1
    out=np.empty((cout,n),np.float32); wm=w.reshape(cout,cin*K)
    step=20000
    for s in range(0,n,step):
        e=min(n,s+step); idx=(np.arange(s,e)*stride)[:,None]+np.arange(K)[None,:]   # (m,K)
        cols=x[:,idx]                     # (cin,m,K)
        cols=cols.transpose(1,0,2).reshape(e-s,cin*K)
        out[:,s:e]=(cols@wm.T).T
    return out
def cnn(wav16, seg_frames=500):
    # in pieces (the first layer's per-channel norm uses the statistics of the whole take, gathered first)
    w=load(); x=wav16.astype(np.float32); N=len(x)
    T=(N-400)//320+1
    w0=w['feature_extractor.conv_layers.0.0.weight']
    s1=np.zeros((512,1)); s2=np.zeros((512,1)); cnt=0
    for a in range(0,N-10,200000):
        y=conv1d_stride(x[None,a:min(N,a+200000+5)],w0,5); s1+=y.sum(1,keepdims=True); s2+=(y.astype(np.float64)**2).sum(1,keepdims=True); cnt+=y.shape[1]
    m=(s1/cnt).astype(np.float32); v=(s2/cnt-(s1/cnt)**2).astype(np.float32)
    g=w['feature_extractor.conv_layers.0.2.weight'][:,None]; b=w['feature_extractor.conv_layers.0.2.bias'][:,None]
    out=np.zeros((T,512),np.float32)
    for f0 in range(0,T,seg_frames):
        f1=min(T,f0+seg_frames); a=f0*320; e=(f1-1)*320+400
        y=conv1d_stride(x[None,a:e],w0,5); y=gelu((y-m)/np.sqrt(v+1e-5)*g+b)
        for i,st in enumerate([2,2,2,2,2,2],start=1):
            y=gelu(conv1d_stride(y,w[f'feature_extractor.conv_layers.{i}.0.weight'],st))
        out[f0:f1]=y.T[:f1-f0]
    return out     # (T,512)
def attn_layer(x,p):
    w=load(); T,D=x.shape; H=12; hd=D//H
    q=(x@w[p+'self_attn.q_proj.weight'].T+w[p+'self_attn.q_proj.bias'])*(hd**-0.5)
    k=x@w[p+'self_attn.k_proj.weight'].T+w[p+'self_attn.k_proj.bias']
    v=x@w[p+'self_attn.v_proj.weight'].T+w[p+'self_attn.v_proj.bias']
    q=q.reshape(T,H,hd).transpose(1,0,2); k=k.reshape(T,H,hd).transpose(1,0,2); v=v.reshape(T,H,hd).transpose(1,0,2)
    s=q@k.transpose(0,2,1); s-=s.max(-1,keepdims=True); e=np.exp(s); e/=e.sum(-1,keepdims=True)
    o=(e@v).transpose(1,0,2).reshape(T,D)
    o=o@w[p+'self_attn.out_proj.weight'].T+w[p+'self_attn.out_proj.bias']
    x=ln(x+o,w[p+'self_attn_layer_norm.weight'],w[p+'self_attn_layer_norm.bias'])
    h=gelu(x@w[p+'fc1.weight'].T+w[p+'fc1.bias'])@w[p+'fc2.weight'].T+w[p+'fc2.bias']
    return ln(x+h,w[p+'final_layer_norm.weight'],w[p+'final_layer_norm.bias'])
def encoder(f512, layers=(9,12)):
    w=load()
    x=ln(f512,w['layer_norm.weight'],w['layer_norm.bias'])@w['post_extract_proj.weight'].T+w['post_extract_proj.bias']
    # positional conv: weight norm over all but the kernel axis
    v=w['encoder.pos_conv.0.weight_v']; g=w['encoder.pos_conv.0.weight_g']
    wn=g*v/np.sqrt((v**2).sum(axis=(0,1),keepdims=True))
    T=x.shape[0]; G=16; cg=768//G; K=128
    xp=np.pad(x.T,((0,0),(64,64)))       # (768, T+128)
    pc=np.empty((768,T+1),np.float32)
    idx=np.arange(T+1)[:,None]+np.arange(K)[None,:]
    for gi in range(G):
        xs=xp[gi*cg:(gi+1)*cg]                         # (48, T+128)
        cols=xs[:,idx].transpose(1,0,2).reshape(T+1,cg*K)
        pc[gi*cg:(gi+1)*cg]=(cols@wn[gi*cg:(gi+1)*cg].reshape(cg,cg*K).T).T
    pc=pc[:,:T]+w['encoder.pos_conv.0.bias'][:,None]     # SamePad drops the last frame
    x=x+gelu(pc.T)
    x=ln(x,w['encoder.layer_norm.weight'],w['encoder.layer_norm.bias'])
    outs={}
    for i in range(12):
        x=attn_layer(x,f'encoder.layers.{i}.')
        if i+1 in layers: outs[i+1]=x.copy()
    return outs
def features(wav16, layers=(9,12), chunk=1500, ctx=150):
    f=cnn(wav16); T=f.shape[0]
    res={L:np.zeros((T,768),np.float32) for L in layers}
    for s in range(0,T,chunk):
        a=max(0,s-ctx); b=min(T,s+chunk+ctx)
        o=encoder(f[a:b],layers)
        for L in layers: res[L][s:min(T,s+chunk)]=o[L][s-a:s-a+min(chunk,T-s)]
    return res
if __name__=='__main__':
    x,sr=rd(sys.argv[1]); x16=resample_poly(x,1,3) if sr==48000 else resample_poly(x,16000,sr)
    t0=time.time(); r=features(x16.astype(np.float32))
    np.savez_compressed(sys.argv[2],**{f'L{k}':v.astype(np.float16) for k,v in r.items()})
    print(sys.argv[1], {k:v.shape for k,v in r.items()}, '%.0f s'%(time.time()-t0))
