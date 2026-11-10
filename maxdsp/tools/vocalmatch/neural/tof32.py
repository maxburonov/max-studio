import numpy as np, sys
a=np.load(sys.argv[1])[sys.argv[2]].astype(np.float32)
with open(sys.argv[3],'wb') as f: f.write(np.array([a.shape[0],a.shape[1]],np.int32).tobytes()); f.write(a.tobytes())
