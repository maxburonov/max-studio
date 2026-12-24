import numpy as np,json,librosa,soundfile as sf
from bpgrid import load
OFF=.13998;sp=60/109;N=114*8
def chroma(names):
    y=0
    for n in names: y=y+librosa.load(f'/tmp/rb/{n}.wav',sr=22050)[0]
    c=librosa.feature.chroma_cqt(y=y,sr=22050,hop_length=512,norm=None);r=librosa.feature.rms(y=y,hop_length=512)[0]
    C=np.zeros((N,12));R=np.zeros(N)
    for i in range(N):
        a=int((OFF+i/2*sp)*22050/512);b=int((OFF+(i+1)/2*sp)*22050/512);C[i]=c[:,a:b].mean(1);R[i]=r[a:b].mean()
    return C,R
def mc(notes):
    M=np.zeros((N,12))
    for p,b,l,v in notes:
        for i in range(max(0,int(b*2)),min(N,int(np.ceil((b+l)*2-1e-6)))): M[i,p%12]+=v/127*min(1,(min(b+l,(i+1)/2)-max(b,i/2))*2)
    return M
def raw(nm,on=.5,fr=.3):
    t,O,A=load(nm);b=(t-OFF)/sp;out=[]
    for p in range(88):
        i=1
        while i<len(b)-1:
            if O[i,p]>on and O[i,p]>=O[i-1,p] and O[i,p]>O[i+1,p]:
                j=i+1
                while j<len(b) and A[j,p]>fr: j+=1
                if j-i>5: out.append([p+21,b[i],b[j-1]-b[i],int(A[i:j,p].mean()*127)])
                i=max(j-1,i+1)
            i+=1
    return out
def sc(C,R,M):
    on=R>10**(-45/20);pl=M.sum(1)>0;c=(C*M).sum(1)/(np.linalg.norm(C,axis=1)*np.linalg.norm(M,axis=1)+1e-9)
    return c[on&pl].mean(),(on&pl).sum()/on.sum()
P=json.load(open('parts2.json'))
C,R=chroma(['synth','keys','guitar'])
new=sum([P[k] for k in('Stabs','Bell','Hook lead','Answer lead','Guitar','Piano','Pulse','Hook pluck','Hook echo')],[])
r=raw('synth')+raw('keys')+raw('guitar')
print('harmony: raw notes',len(r),'match/coverage',sc(C,R,mc(r)),'| new notes',len(new),sc(C,R,mc(new)),'with pad',sc(C,R,mc(new+P['Pad'])))
Cb,Rb=chroma(['bass']);rb=raw('bass');print('bass: raw',len(rb),sc(Cb,Rb,mc(rb)),'new',len(P['Bass']),sc(Cb,Rb,mc(P['Bass'])))
# bass note by note against the measured onsets
g=json.load(open('bass_g.json'));G={(p%12,round(b*4)) for p,b,l,d in g if d>-28};M={(n[0]%12,round(n[1]*4)) for n in P['Bass']}
print('bass notes vs measured: P %.3f R %.3f'%(len(G&M)/len(M),len(G&M)/len(G)));print('miss',sorted((x[1]/16+1,x[0]) for x in G-M)[:20],'extra',sorted((x[1]/16+1,x[0]) for x in M-G)[:20])
json.dump(r,open('raw_harm.json','w'))
from drums import *
y,sr=rd('drums')
for nm,b,n in(('clap',(1200,4000),(38,39,49,36)),('hat',(8000,None),(42,38,39,36))):
    S={round(x*4) for x,l in hits(y,sr,*b) if l>-40};M={round(z[1]*4) for z in P['Drums'] if z[0] in n};print(nm,'stem hits',len(S),'P %.3f R %.3f'%(len(S&M)/len(M),len(S&M)/len(S)))
