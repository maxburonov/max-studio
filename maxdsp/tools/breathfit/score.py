# Scores a build of the breath core against the user's labels (labels_v1.txt): runs breathrun on each vocal,
# then for each label checks the gain applied where it matters.
import json, numpy as np, subprocess, sys, os
B=sys.argv[1]; P=sys.argv[2:] or ['30','12','0.5']
ev={e['id']:e for e in json.load(open('/home/claude/maxstudio/maxdsp/tools/breathfit/events.json'))}
lab=[]
for line in open('/home/claude/maxstudio/maxdsp/tools/breathfit/labels_v1.txt'):
    p=line.split(); lab.append((p[0],p[1],(float(p[2]),float(p[3])) if len(p)>3 else None))
D='/mnt/user-data/uploads/Max Studio/test for breath/'
out='/tmp/claude-0/-home-claude/12e702dc-c79d-5d2e-91ad-bc2457081db6/scratchpad/sc/'; os.makedirs(out,exist_ok=True)
files=sorted(set(ev[i]['file'] for i,_,_ in lab))
G={}
for f in files:
    k=f.replace(' ','_')
    subprocess.run([B,D+f,'-',*P,out+k+'.txt'],capture_output=True)
    G[f]=np.loadtxt(out+k+'.txt')
def gain(f,a,b):
    g=G[f]; m=(g[:,0]>=a)&(g[:,0]<b)&(g[:,1]>-80)
    return float(np.mean(g[m,2])) if m.any() else 0.0, float(np.min(g[m,2])) if m.any() else 0.0
res={'breath_ok':0,'breath_n':0,'not_ok':0,'not_n':0,'word_ok':0,'word_n':0,'start_ok':0,'start_n':0}
bad=[]
for i,l,r in lab:
    e=ev[i]; f=e['file']
    if l=='breath':
        a,b=r if r else (e['t0'],e['t1'])
        m,_=gain(f,a+0.02,b-0.02); res['breath_n']+=1
        if m<=-6: res['breath_ok']+=1
        else: bad.append((i,'missed',round(m,1)))
        if r and e['kind']=='cut':
            res['start_n']+=1; ms,_=gain(f,a,a+0.06)
            if ms<=-6: res['start_ok']+=1
    elif l=='not':
        m,mn=gain(f,e['t0'],e['t1']); res['not_n']+=1
        if mn>-3: res['not_ok']+=1
        else: bad.append((i,'false cut',round(mn,1)))
    elif l=='mixed' and r:
        # the word part: inside the event but outside the marked breath
        g=G[f]; m=(g[:,0]>=e['t0']-0.1)&(g[:,0]<e['t1']+0.1)&((g[:,0]<r[0]-0.03)|(g[:,0]>r[1]+0.03))&(g[:,1]>-60)
        res['word_n']+=1
        if not m.any() or g[m,2].min()>-3: res['word_ok']+=1
        else: bad.append((i,'word cut',round(float(g[m,2].min()),1)))
print('breaths cut >=6 dB: %d/%d | breath starts cut (first 60 ms): %d/%d | non-breaths left alone: %d/%d | words spared: %d/%d'%(
  res['breath_ok'],res['breath_n'],res['start_ok'],res['start_n'],res['not_ok'],res['not_n'],res['word_ok'],res['word_n']))
if '-v' in os.environ.get('SV',''): print(bad)
