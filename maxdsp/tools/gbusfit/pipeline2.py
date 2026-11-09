import opt
from opt import *
opt.P0=np.load('P0_casc.npy')
G1='[threshold=-15_makeup=0]_'; G2='[ratio=4_attack=1_release=Auto_makeup=0]_'
V=('voice','attrel','levels')
AUTO=[G1+'default',G1+'Ratio_-_41',G1+'Ratio_-_101',G2+'Thresh_-__-9.9_dB','Thresh_-__-7.5_dB']
ATK=['Attack_-__0.10_ms','Attack_-__0.30_ms','Attack_-__1.00_ms','Attack_-__3.00_ms','Attack_-_10.00_ms','Attack_-_30.00_ms']
REL=['Release_-__0.10_s','Release_-__0.30_s','Release_-__0.60_s','Release_-__1.20_s']
R={0:[G1+'default','Thresh_-__-7.5_dB'],1:[G1+'Ratio_-_41',G2+'Thresh_-__-9.9_dB'],2:[G1+'Ratio_-_101']}
for rnd in range(2):
    print('==== round',rnd,flush=True)
    fitstage(['autoFast','autoSlowAtk','autoSlow','autoMix','grRel','floorDb'],AUTO,iters=150,sigs=V)
    for r in range(3): fitstage([f's{r}_{k}' for k in range(1,8)]+[f't{r}'],R[r],iters=200,sigs=V)
    for k,s in enumerate(ATK): fitstage([f'a{k}',f'g{k}'],[G1+s],iters=50,sigs=V)
    for k,s in enumerate(REL): fitstage([f'r{k}'],[G1+s],iters=25,sigs=V)
    np.save('P0_v.npy',opt.P0)
