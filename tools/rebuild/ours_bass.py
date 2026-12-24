# our own bass reader: f0 by harmonic salience (YIN-like via librosa.pyin on low band), onsets by spectral flux, notes = onset to energy end
import numpy as np,librosa,json
BPM=109; sp=60/BPM
y,sr=librosa.load('/tmp/rb/bass.wav',sr=11025)
H=128
f0,vo,pr=librosa.pyin(y,fmin=30,fmax=250,sr=sr,frame_length=2048,hop_length=H,fill_na=np.nan)
np.savez('/tmp/rb/bass_f0.npz',f0=f0,pr=pr)
