import glob,os,sys
exec(open('render.py').read().split("def drums():")[0].replace("'parts.json'","'parts2.json'"))
FL={os.path.basename(f):f for f in glob.glob('/tmp/rb/lib/**/*.wav',recursive=True)}
def ld(n):
    y,s=sf.read(FL[n] if n in FL else n,always_2d=True);y=y/np.abs(y).max();k=np.where(np.abs(y).max(1)>.01)[0][0];y=y[max(0,k-int(.001*s)):]
    return y[:,[0,-1]],s
from scipy.signal import resample_poly
def pitch(y,s,d):
    r=2**(d/12)*s/SR;n=int(len(y)/r)-2;x=np.arange(n)*r
    if r>1.02:                                            # no aliasing when the note goes up
        y=sosfiltfilt(butter(8,min(.98,.92/r),output='sos'),y,axis=0)
    i=x.astype(int);f=(x-i)[:,None];p=lambda k:y[np.clip(i+k,0,len(y)-1)]
    a,b,c,e=p(-1),p(0),p(1),p(2);return b+.5*f*(c-a+f*(2*a-5*b+4*c-e+f*(3*(b-c)+e-a)))
Z={ # track: zones (file, its midi note), release s, loop
 'Bass':([('TPS - Savannah - Bass Shot 01 C.wav',35.71)],.035,0),
 'Stabs':([('KSHMR Synth Shot 08 (C).wav',60.0)],.09,0),'Pulse':([('KSHMR Synth Shot 08 (C).wav',60.0)],.06,0),
 'Bell':([('VSW1 Synth Shot 103 (C).wav',72.08)],.25,0),
 'Hook lead':([('KSHMR Synth Shot 30 (G#).wav',79.95)],.10,1),'Hook echo':([('KSHMR Synth Shot 30 (G#).wav',79.95)],.10,1),'Answer lead':([('KSHMR Synth Shot 30 (G#).wav',79.95)],.12,1),
 'Hook pluck':([('KSHMR Pluck - Azure (C).wav',72.0)],.15,0),'NEW Arp':([('KSHMR Pluck - Elysian (C).wav',72.0)],.08,0),
 'Guitar':([('KSHMR Acoustic Guitar Single Note 03 - Long (A).wav',57.0),('KSHMR Acoustic Guitar Single Note 04 - Long (C).wav',60.0),('KSHMR Acoustic Guitar Single Note 05 - Long (D#).wav',74.93)],.09,0),
 'Piano':([(f,m) for f in FL for k,m in(('C2',36),('F2',41),('C3',48),('F3',53),('C4',60),('F4',65),('C5',72)) if f.startswith(f'Keyzone Piano {k} ')],.18,0)}
def loopit(y,a,b,n):                                       # sustain: crossfaded loop of the steady part, level held
    L=b-a;x=int(L*.35);seg=y[a:b].copy();w=np.linspace(0,1,x)[:,None];seg[-x:]=seg[-x:]*np.cos(w*np.pi/2)+y[a-x:a]*np.sin(w*np.pi/2)
    o=[y[:b-0]*1];o[0][-x:]=seg[-x:];m=b
    while m<n:o.append(seg);m+=L
    return np.concatenate(o)[:n]
def trk2(k):
    zs,rel,lo=Z[k];zs=[(ld(f),m) for f,m in zs];o=np.zeros((NS+SR*8,2));cache={}
    if lo:                                                 # flatten the decay of the shot, then loop it
        nz=[]
        for (y,s),m in zs:
            e=np.sqrt(np.convolve((y**2).mean(1),np.ones(int(.05*s))/int(.05*s),'same'))+1e-6;pk=e[:int(.4*s)].max();i=int(.10*s);q=int(1.0*s)
            g=np.ones(len(y));t=pk*np.where(np.arange(len(y))<i,1,.72);g[i:q]=np.minimum(6,.72*pk/e[i:q]);g[:i]=np.linspace(1,g[i],i);g[q:]=g[q-1];y=y*g[:,None]
            z=loopit(y,int(.45*s),q,int(3.2*s));W=np.ones(int(.06*s))/int(.06*s)      # each side levelled after 0.12 s
            for ch in(0,1):
                ee=np.sqrt(np.convolve(z[:,ch]**2,W,'same'))+1e-5;tg=np.interp(np.arange(len(z))/s,[0,.12,.6,3.2],[1,.78,.62,.5])*pk;gg=np.minimum(5,tg/ee);w0=np.clip((np.arange(len(z))/s-.04)/.1,0,1);z[:,ch]*=1+(gg-1)*w0
            nz.append(((z,s),m))
        zs=nz
    for p,b,l,v in P[k]:
        q=(p,round(l,2),v>=90 if k=='Piano' else 0)
        if q not in cache:
            (y,s),m=min(zs,key=lambda z:abs(z[1]-p));y=pitch(y,s,p-m);n=min(len(y),int((l*sp+rel*5)*SR));y=y[:n].copy();h=int(l*sp*SR)
            if n>h:y[h:]*=np.exp(-np.arange(n-h)/SR/rel)[:,None]
            f=min(n,240);y[-f:]*=np.linspace(1,0,f)[:,None];cache[q]=y
        y=cache[q];g=(v/110)**1.7;i=int((OFF+b*sp)*SR)
        o[i:i+len(y)]+=y*g
    return o[:NS]
def st(y,pan): return np.stack([y*np.cos((pan+1)*np.pi/4),y*np.sin((pan+1)*np.pi/4)],1)*1.41
def shot(n,cut=None,hpf=None):
    y,s=ld(n);y=pitch(y,s,0)
    if hpf:y=sosfiltfilt(butter(2,hpf,'high',fs=SR,output='sos'),y,axis=0)
    if cut:y=y[:int(cut*SR)].copy();f=int(.01*SR);y[-f:]*=np.linspace(1,0,f)[:,None]
    return y/np.abs(y).max()
A='/tmp/rb/src/Audio/'
def drums2():
    K=shot(A+'NW_TM_kick_bright_dawn.wav');S=shot(A+'NW_TM_snare_shadows.wav');C=shot('VSW1 Clap 034.wav',hpf=300);C2=shot('VSW1 Clap 033.wav',hpf=300)
    H1=shot('VSW1 Closed Hihat 032.wav',hpf=5000);H2=shot('VSW1 Closed Hihat 023.wav',hpf=5000);SH=shot('TPS - Savannah - Shaker 01.wav',hpf=3500);X=shot(A+'003_Crash_Cymbal_-_MEMOIRS_Zenhiser.wav',hpf=350)
    B={n:np.zeros((NS+SR*12,2)) for n in('kick','snare','hat','crash')};kk=np.ones(NS+SR*12);duck=1-.75*np.exp(-np.arange(int(.32*SR))/SR/.085)
    for p,b,l,v in P['Drums']:
        i=int((OFF+b*sp)*SR);g=(v/118)**1.7;q=round(b*4)
        if p==36:y,t=K*.98,'kick';kk[i:i+len(duck)]=np.minimum(kk[i:i+len(duck)],duck)
        elif p==38:y,t=S*.55,'snare'
        elif p==39:y,t=(C if q%8==4 else C2)*.34,'snare'
        elif p==42:y,t=(H2 if v>=88 else H1)*.44*[1,.9][q%2],'hat'
        elif p==70:y,t=SH*.20*np.array([.75,1.1]),'hat'
        else:y,t=X*.42,'crash'
        B[t][i:i+len(y)]+=y*g
    return {n:x[:NS] for n,x in B.items()},kk[:NS]
def rmsset(y,db):
    e=np.sqrt((y[:len(y)//4800*4800].reshape(-1,4800,2)**2).mean((1,2)));return y*10**(db/20)/np.percentile(e[e>e.max()*.06],80)
if __name__=='__main__':
    D,duck=drums2();duck=duck[:,None]
    ir=rng.standard_normal((int(1.8*SR),2))*np.exp(-np.arange(int(1.8*SR))/SR/.40)[:,None];ir=np.stack([hp(lp(ir[:,i],7000),320) for i in(0,1)],1);ir/=np.sqrt((ir**2).sum(0))
    # level dB, pan, reverb, duck, low cut
    M={'Bass':(-19,0,0,.95,0),'Stabs':(-25.5,-.05,.16,.65,150),'Pulse':(-27,.05,.18,.55,170),'Bell':(-32,.3,.35,.25,500),'Hook lead':(-23.5,0,.26,.35,300),'Hook echo':(-32,-.35,.5,.35,400),'Hook pluck':(-29,.25,.3,.35,300),'Answer lead':(-26,.1,.35,.35,300),'Guitar':(-28,-.3,.2,.25,160),'Piano':(-23,0,.22,0,60),'Pad':(-32,0,.3,.85,180),'NEW Strings':(-33,.15,.35,.6,250),'NEW Arp':(-33,-.25,.22,.5,400)}
    dry=np.zeros((NS,2));wet=np.zeros((NS,2))
    for k,(db,pan,rv,dk,lc) in M.items():
        y=trk2(k) if k in Z else st(trk(k),0)
        if lc:y=sosfilt(butter(2,lc,'high',fs=SR,output='sos'),y,axis=0)
        y=rmsset(y,db)*np.array([np.cos((pan+1)*np.pi/4),np.sin((pan+1)*np.pi/4)])*1.41
        y*=1-dk*(1-duck);dry+=y;wet+=y*rv
        if '-stems' in sys.argv: sf.write(f'stem2_{k}.wav',y,SR)
    dr=sum(D.values());e=np.sqrt((dr[:len(dr)//4800*4800].reshape(-1,4800,2)**2).mean((1,2)));dr*=10**(-16.3/20)/np.percentile(e[e>e.max()*.05],80)
    rev=np.stack([fftconvolve(wet[:,i],ir[:,i])[:NS] for i in(0,1)],1);music=dry+rev+dr
    fade=np.ones(NS);i0=int((OFF+112*4*sp)*SR);fade[i0:i0+int(8*sp*SR)]=np.linspace(.8,.5,int(8*sp*SR));fade[i0+int(8*sp*SR):]=.5;music*=fade[:,None]
    fz=lambda x:np.pad(x,((0,max(0,NS-len(x))),(0,0)))[:NS]
    v=fz(sf.read('lead.wav')[0])+fz(sf.read('bv.wav')[0]);o=sum(fz(sf.read(f'{n}.wav')[0]) for n in'drums bass guitar keys synth other perc lead bv'.split())
    lvl=lambda x:np.sqrt((x[SR*40:SR*150]**2).mean());g=lvl(o)/lvl(music+v);a=(music+v)*g
    lim=lambda x:np.where(np.abs(x)<.8,x,np.sign(x)*(.8+.2*np.tanh((np.abs(x)-.8)/.2)))
    print('peak',np.abs(a).max(),'over .8: %.4f %%'%(100*(np.abs(a)>.8).mean()))
    sf.write('new_with_vocal.wav',lim(a),SR,subtype='PCM_24');sf.write('new_music.wav',lim(music*g),SR,subtype='PCM_24')
    s=lambda b:int((OFF+(b-1)*4*sp)*SR);f=int(.03*SR)
    def cut(x,a1,b1):
        y=x[max(0,s(a1)):s(b1)].copy();r=np.linspace(0,1,f)[:,None];y[:f]*=r;y[-f:]*=r[::-1];return y
    syn=fz(sf.read('synth.wav')[0]);syn=sosfiltfilt(butter(2,350,'high',fs=SR,output='sos'),syn,axis=0)*10**(-7/20)   # the filled version: one Suno stem, low cut, 7 dB down
    fl=(music+v+syn*(1-.35*(1-duck)))*g;sf.write('filled.wav',lim(fl),SR,subtype='PCM_24')
    gap=np.zeros((int(.6*SR),2));ab=[]
    for a1,b1 in((1,9),(41,49),(81,91),(91,99)):ab+=[cut(lim(o),a1,b1),gap,cut(lim(a),a1,b1),gap,cut(lim(fl),a1,b1),gap,gap]
    sf.write('ab.wav',np.concatenate(ab),SR,subtype='PCM_24')
