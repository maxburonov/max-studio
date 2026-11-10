# how much of the vocal's note time the alignment pairs with the same note in the reference (within 50 c, octaves aside)
import csv, numpy as np, sys
rows=[r for r in csv.DictReader(open(sys.argv[1]+'/notes.csv')) if float(r['end'])-float(r['start'])>=0.12]
d=np.array([float(r['end'])-float(r['start']) for r in rows]); off=np.array([float(r['off']) for r in rows])
rv=np.array([float(r['ref_voiced']) for r in rows])
w=np.abs(((off+600)%1200)-600)
ok=(rv>=0.4)
print("note agreement (aligned ref within 50 c): %.1f %% of %.0f s; within 100 c %.1f %%; kept %.1f s"%(100*d[ok&(w<50)].sum()/d[ok].sum(), d[ok].sum(), 100*d[ok&(w<100)].sum()/d[ok].sum(), sum(float(r['end'])-float(r['start']) for r in csv.DictReader(open(sys.argv[1]+'/notes.csv')) if r['decision']=='kept')))
