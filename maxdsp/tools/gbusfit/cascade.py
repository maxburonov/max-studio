import opt
from opt import *
opt.P0=np.load('P0_log.npy'); i=NAMES_F.index
G1='[threshold=-15_makeup=0]_'
S=[G1+'Attack_-__1.00_ms',G1+'Attack_-_10.00_ms',G1+'Attack_-_30.00_ms',G1+'Ratio_-_101']
print('before',cost(opt.P0,S,show=True))
opt.P0[i('autoMix')]=1.1; opt.P0[i('autoSlowAtk')]=300; opt.P0[i('autoSlow')]=3000
fitstage(['autoFast','autoSlowAtk','autoSlow','autoMix'],S,iters=150)
for k in (4,5): fitstage([f'a{k}',f'g{k}'],[S[k-3]],iters=50)
fitstage(['autoFast','autoSlowAtk','autoSlow','autoMix','a2','g2'],S,iters=150)
np.save('P0_casc.npy',opt.P0)
cost(opt.P0,S,show=True)
