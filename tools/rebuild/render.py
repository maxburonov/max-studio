import numpy as np,json,soundfile as sf,subprocess,sys
from scipy.signal import butter,sosfilt,fftconvolve,sosfiltfilt
SR=48000;OFF=.13998;sp=60/109;NS=int(SR*254.3);rng=np.random.default_rng(3)
P=json.load(open('parts.json'));hz=lambda p:440*2**((p-69)/12)
def lp(x,f,o=2):return sosfilt(butter(o,min(f,20000),'low',fs=SR,output='sos'),x)
def hp(x,f,o=2):return sosfilt(butter(o,f,'high',fs=SR,output='sos'),x)
def saw(f,n,ph=0):
    t=(np.arange(n)*f/SR+ph)%1;d=f/SR;y=2*t-1
    a=t<d;y[a]-=(2*t[a]/d-(t[a]/d)**2-1);b=t>1-d;z=(t[b]-1)/d;y[b]-=z*z+2*z+1;return y
def env(n,l,a,d,s,r):
    t=np.arange(n)/SR;e=np.minimum(1,t/a)*(s+(1-s)*np.exp(-np.maximum(0,t-a)/d));g=t>l;e[g]*=np.exp(-(t[g]-l)/r);return e
def note(k,p,l,v):
    f=hz(p);r={'Pad':.5,'NEW Strings':.35,'Bell':.7}.get(k,.12);n=int((l+r*5)*SR);t=np.arange(n)/SR
    if k=='Bass': y=np.sin(2*np.pi*f*t)*.9+.35*lp(saw(f,n)+saw(f*2,n,.3)*.5,520);y=np.tanh(1.6*y);return y*env(n,l,.004,.25,.75,.03)
    if k in('Stabs','Pulse'):
        y=sum(saw(f*(1+d),n,rng.random()) for d in(-.004,0,.0045));e=np.exp(-t/.11);a=lp(y,900);b=lp(y,3800);return (a+(b-a)*e)*env(n,l,.003,.16,.35,.07)*.4
    if k=='Bell': m=np.sin(2*np.pi*f*2.0*t)*np.exp(-t/.12)*1.4;return np.sin(2*np.pi*f*t+m)*env(n,l,.002,.28,.0,.3)
    if k in('Hook lead','Answer lead'):
        vb=1+.0035*np.sin(2*np.pi*5.2*t)*np.clip((t-.35)/.4,0,1);ph=np.cumsum(f*vb)/SR
        y=sum(((ph*(1+d)+o)%1)*2-1 for d,o in((-.003,.1),(.0,.4),(.0035,.8)));return lp(y,3600)*env(n,l,.006,.5,.7,.08)*.4
    if k=='Pad': y=sum(saw(f*(1+d),n,rng.random()) for d in(-.006,-.002,.003,.006));return lp(y,1500)*env(n,l,.35,2,.9,.45)*.25
    if k=='NEW Strings': y=sum(saw(f*(1+d)*1,n,rng.random()) for d in(-.004,0,.004));return hp(lp(y,3000),200)*env(n,l,.18,2,.9,.3)*.3
    if k=='NEW Arp': y=saw(f,n)+.6*saw(f*1.004,n,.4);return lp(y,2600)*env(n,l,.002,.08,.15,.05)*.4
def trk(k):
    o=np.zeros(NS+SR*8);cache={}
    for p,b,l,v in P[k]:
        q=(p,round(l,2))
        if q not in cache: cache[q]=note(k,p,l*sp,1)
        y=cache[q]*(v/110)**1.5;i=int((OFF+b*sp)*SR);o[i:i+len(y)]+=y[:len(o)-i]
    return o[:NS]
def fluid(k):
    subprocess.run(['fluidsynth','-ni','-g','0.6','-r','48000','-R','0','-C','0','-F',f'/tmp/rb/f_{k}.wav','/usr/share/sounds/sf2/default-GM.sf2',f'out/{k}.mid'],capture_output=True)
    y,_=sf.read(f'/tmp/rb/f_{k}.wav');y=y.mean(1);o=np.zeros(NS);i=int(OFF*SR);m=min(len(y),NS-i);o[i:i+m]=y[:m];return o
def smp(f):
    y,s=sf.read(f'src/Audio/{f}');y=y.mean(1) if y.ndim>1 else y
    if s!=SR: y=np.interp(np.arange(int(len(y)*SR/s))*s/SR,np.arange(len(y)),y)
    return y/np.abs(y).max()
def drums():
    K=smp('NW_TM_kick_bright_dawn.wav');S=smp('NW_TM_snare_shadows.wav')
    n=int(.35*SR);t=np.arange(n)/SR;z=rng.standard_normal(n);h=hp(z,7500,4)*np.exp(-t/.022)*.5
    c=hp(lp(z,6000),900)*(np.exp(-t/.06)+.8*np.exp(-((t-.012)%.012)/.003)*(t<.03))*.35
    m=int(2.4*SR);t2=np.arange(m)/SR;cr=hp(rng.standard_normal(m),4500,4)*np.exp(-t2/.6)*.35
    o=np.zeros(NS+SR*4);kk=np.ones(NS+SR*4)
    G={36:(K,.95),38:(S,.5),39:(c,.55),42:(h,.42),49:(cr,.6)}
    duck=1-.75*np.exp(-np.arange(int(.32*SR))/SR/.09)
    for p,b,l,v in P['Drums']:
        y,g=G[p];i=int((OFF+b*sp)*SR);o[i:i+len(y)]+=y*g*(v/118)**1.6
        if p==36: kk[i:i+len(duck)]=np.minimum(kk[i:i+len(duck)],duck)
    return o[:NS],kk[:NS]
if __name__=='__main__':
    d,duck=drums();ir=rng.standard_normal((int(1.6*SR),2))*np.exp(-np.arange(int(1.6*SR))/SR/.38)[:,None];ir=np.stack([hp(lp(ir[:,i],6000),300) for i in(0,1)],1);ir/=np.sqrt((ir**2).sum(0))
    # level dB (loud parts), pan, reverb, duck, delay
    M={'Bass':(-19,0,0,1,0),'Stabs':(-25,-.1,.18,.7,0),'Bell':(-33,.35,.35,.3,.3),'Hook lead':(-23.5,0,.3,.4,.25),'Answer lead':(-26,.12,.35,.4,.3),'Guitar':(-29,-.35,.2,.3,.15),'Piano':(-24,0,.25,0,0),'Pulse':(-27,0,.25,.4,.1),'Pad':(-31,0,.3,.9,0),'NEW Strings':(-31,.2,.35,.7,0),'NEW Arp':(-33,-.3,.2,.6,.25)}
    dry=np.zeros((NS,2));wet=np.zeros((NS,2));solo={}
    for k,(db,pan,rv,dk,dl) in M.items():
        y=fluid(k) if k in('Piano','Guitar') else trk(k);w=y[:len(y)//4800*4800].reshape(-1,4800);e=np.sqrt((w*w).mean(1));y*=10**(db/20)/np.percentile(e[e>e.max()*.05],80)
        y*=1-dk*(1-duck)
        if dl:
            n=int(sp*.75*SR)
            for r in(1,2): y[n*r:]+=0;z=np.zeros(NS);z[n*r:]=y[:-n*r]*dl**r;y=y+z if r==1 else y
        st=np.stack([y*np.cos((pan+1)*np.pi/4),y*np.sin((pan+1)*np.pi/4)],1)*1.41;dry+=st;wet+=st*rv;solo[k]=st
    e=d[:len(d)//4800*4800].reshape(-1,4800);e=np.sqrt((e*e).mean(1));d*=10**(-16.5/20)/np.percentile(e[e>e.max()*.05],80)
    rev=np.stack([fftconvolve(wet[:,i],ir[:,i])[:NS] for i in(0,1)],1)
    music=dry+rev+d[:,None]
    v=sum(np.pad(x,((0,max(0,NS-len(x))),(0,0)))[:NS] for x in(sf.read('lead.wav')[0],sf.read('bv.wav')[0]))
    o=sum(np.pad(x,((0,max(0,NS-len(x))),(0,0)))[:NS] for x in(sf.read(f'{n}.wav')[0] for n in'drums bass guitar keys synth other perc lead bv'.split()))
    lim=lambda x:np.tanh(x*1.0)
    def lvl(x):e=x[SR*40:SR*150];return np.sqrt((e*e).mean())
    a=music+v*1.0;a*=lvl(o)/lvl(a);g=.97/max(np.abs(lim(a)).max(),1e-9)
    print('peak',np.abs(a).max(),np.abs(o).max())
    sf.write('new_with_vocal.wav',lim(a),SR,subtype='PCM_16');sf.write('new_music.wav',lim(music*lvl(o)/lvl(music+v)),SR,subtype='PCM_16')
    s=lambda b:int((OFF+(b-1)*4*sp)*SR)
    f=int(.03*SR);w=np.ones(0)
    def cut(x,a,b):
        y=x[s(a):s(b)].copy();r=np.linspace(0,1,f)[:,None];y[:f]*=r;y[-f:]*=r[::-1];return y
    gap=np.zeros((int(.6*SR),2));ab=[]
    for a1,b1 in((17,25),(25,33),(41,49),(91,99)): ab+=[cut(np.tanh(o),a1,b1),gap,cut(lim(a),a1,b1),gap,gap]
    sf.write('ab.wav',np.concatenate(ab),SR,subtype='PCM_16')
