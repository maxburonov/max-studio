exec(open('render2.py').read().split("if __name__=='__main__':")[0])
os.makedirs('dry',exist_ok=True);i0=int(round(OFF*SR))
def out(n,y,pk=.5):
    y=y[i0:i0+int(116*4*sp*SR)];y=y*pk/np.abs(y).max();sf.write(f'dry/{n}.flac',y,SR,subtype='PCM_24')
for n,k in enumerate(['Bass','Stabs','Pulse','Bell','Hook lead','Hook echo','Hook pluck','Answer lead','Guitar','Piano','NEW Arp']): out(f'{n+5:02d} {k}',trk2(k))
for n,k in enumerate(['Pad','NEW Strings']): out(f'{n+16} {k} (sketch - use Nexus)',st(trk(k),0))
D,_=drums2()
for n,k in enumerate(D): out(f'{n+1:02d} {k.capitalize()}',D[k],.8)
