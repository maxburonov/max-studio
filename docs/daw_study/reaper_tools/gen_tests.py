import numpy as np
from scipy.io import wavfile
sr=48000
def w(name, x):
    wavfile.write(name, sr, np.asarray(x,dtype=np.float32))
t=np.arange(sr*4)/sr
w('01_sine1k_m12_4s_mono.wav', 10**(-12/20)*np.sin(2*np.pi*1000*t))
imp=np.zeros(sr*2); imp[sr//2]=0.5; w('02_impulse_m6_at0.5s_mono.wav', imp)
seg=[]
for ms in [1,3,10,30,100,300,1000]:
    n=int(sr*ms/1000); tt=np.arange(n)/sr
    seg.append(10**(-6/20)*np.sin(2*np.pi*1000*tt)); seg.append(np.zeros(int(sr*1.5)))
w('03_bursts_1k_m6_mono.wav', np.concatenate([np.zeros(sr//2)]+seg))
x=np.zeros(sr*6); x[:sr*3]=10**(-6/20)*np.sin(2*np.pi*1000*t[:sr*3]); w('04_step_1k_m6_then_silence.wav', x)
rng=np.random.default_rng(1); n=rng.standard_normal(sr*4); n*=10**(-20/20)/np.sqrt(np.mean(n**2)); w('05_noise_m20rms_4s_mono.wav', n)
w('06_dc_0p5_4s_mono.wav', np.full(sr*4,0.5))
w('07_sine1k_p3dBFS_float_2s.wav', 10**(3/20)*np.sin(2*np.pi*1000*t[:sr*2]))
w('08_stereo_L1k_R2k_m12.wav', np.stack([10**(-12/20)*np.sin(2*np.pi*1000*t), 10**(-12/20)*np.sin(2*np.pi*2000*t)],1))
w('09_sine1k_stereo_m23_20s.wav', np.stack([10**(-23/20)*np.sin(2*np.pi*1000*np.arange(sr*20)/sr)]*2,1))
T=10; tt=np.arange(sr*T)/sr; f1,f2=20,20000; K=T/np.log(f2/f1)
w('10_logsweep_20_20k_m12_10s.wav', 10**(-12/20)*np.sin(2*np.pi*f1*K*(np.exp(tt/K)-1)))
