import opt
from opt import *
from scipy.optimize import minimize_scalar
opt.P0=np.load('P0_logtest.npy'); i=NAMES_F.index
G1='[threshold=-15_makeup=0]_'; G2='[ratio=4_attack=1_release=Auto_makeup=0]_'
R={0:[G1+'default',G1+'Release_-__0.10_s','Thresh_-__-7.5_dB'],1:[G1+'Ratio_-_41',G2+'Thresh_-__-9.9_dB','Ratio_-_41'],2:[G1+'Ratio_-_101','Ratio_-_101']}
ATK=['Attack_-__0.10_ms','Attack_-__0.30_ms','Attack_-__1.00_ms','Attack_-__3.00_ms','Attack_-_10.00_ms','Attack_-_30.00_ms']
REL=['Release_-__0.10_s','Release_-__0.30_s','Release_-__0.60_s','Release_-__1.20_s']
AUTO=[G1+'default',G1+'Ratio_-_41',G1+'Ratio_-_101',G2+'Thresh_-__-9.9_dB','Thresh_-__-7.5_dB']
for rnd in range(2):
    print('==== round',rnd,flush=True)
    for r in range(3): fitstage([f's{r}_{k}' for k in range(1,8)]+[f't{r}'],R[r],iters=300,sigs=('levels',))
    fitstage(['autoFast','autoSlowAtk','autoSlow','autoMix','floorDb','asym'],AUTO,iters=250)
    for k,s in enumerate(ATK): fitstage([f'a{k}',f'g{k}'],[G1+s],iters=60)
    for k,s in enumerate(REL): fitstage([f'r{k}'],[G1+s],iters=30)
    fitstage(['grRel','floorDb','asym'],[G1+s for s in ATK+REL],iters=100)
np.save('P0_log.npy',opt.P0)
ALL=[n for n in NAMES if not n.startswith('Fade')]
cost(opt.P0,ALL,show=True)
