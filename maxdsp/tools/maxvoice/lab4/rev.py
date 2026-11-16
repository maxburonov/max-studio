import numpy as np,subprocess,itertools
B="/mnt/user-data/uploads/Plugin Lab/Instinct 4b test/Instinct/"; sr=48000
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-f','f32le','-'],capture_output=True); return np.frombuffer(r.stdout,np.float32).reshape(-1,2).astype(np.float64)
names=['default','Reverb_Mode_-_Hall','Reverb_Mode_-_Room','Reverb_Mode_-_Plate','Reverb_Size_-_0','Reverb_Size_-_50','Reverb_Size_-_100','Reverb_Pre-delay_-_0','Reverb_Pre-delay_-_150','Delay_Mode_-_Tape','Delay_Mode_-_Clean','Width_Delay_-_5.0','Saturation_Tone_-_50']
Y={n:load(B+'asis_'+n+'/voice.wav') for n in names}
def d(a,b): n=min(len(a),len(b)); e=a[:n]-b[:n]; return 10*np.log10(np.mean(e**2)/np.mean(b[:n]**2)+1e-30)
print(' '*22+' '.join(f'{n[:10]:>10s}' for n in names))
for a in names: print(f'{a[:22]:22s}'+' '.join(f'{d(Y[a],Y[b]):10.1f}' for b in names))
# where in time does Size 0 differ from default?
e=Y['Reverb_Size_-_0']-Y['default']; w=sr//2
print('diff Size0-default per 0.5 s (dB re signal):',' '.join(f'{10*np.log10(np.mean(e[i:i+w]**2)/np.mean(Y["default"][i:i+w]**2)+1e-30):.0f}' for i in range(0,len(e)-w,w)))
