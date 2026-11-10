import os,sys; sys.path.insert(0,'/tmp/claude-0/at/tools'); import numpy as np
from dyn import *
ft=np.load('/tmp/claude-0/at/ft8.npy'); A=np.load('/tmp/claude-0/at/T6.npy'); B=np.load('/tmp/claude-0/at/T7.npy')
for s in sorted(os.listdir(D)):
    if not s.startswith('Mode') and s!='default': continue
    print('%-20s voice %6.1f -> %6.1f   levels %6.1f -> %6.1f   sweep %6.1f -> %6.1f'%(s,null(s,'voice',ft,A)[0],null(s,'voice',ft,B)[0],null(s,'levels',ft,A)[0],null(s,'levels',ft,B)[0],null(s,'sweep',ft,A)[0],null(s,'sweep',ft,B)[0]))
