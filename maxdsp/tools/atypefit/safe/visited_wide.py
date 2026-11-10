import sys; sys.path.insert(0,'/tmp/claude-0/at/san'); sys.argv=['x']
exec(open('/tmp/claude-0/at/san/visited.py').read().split('cnt=np.zeros')[0])
cnt=np.zeros(31)
for name in ('levels','sweep','voice','attrel'):
    x=sig(name)[:,0]; lev=20*np.log10(env(np.abs(x))+1e-12)+ft[8]
    j=np.clip(np.round((lev+72)/3),0,30).astype(int); cnt+=np.bincount(j,minlength=31)
np.save('/tmp/claude-0/at/san/visited_wide.npy',cnt)
print(' '.join('%d'%(1 if c>480 else 0) for c in cnt)); print(cnt.astype(int))
