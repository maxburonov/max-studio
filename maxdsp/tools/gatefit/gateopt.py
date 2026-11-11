# null-test fit of maxdsp::GateModel to one Plugin Lab reference setting (Virtual Mix Rack gates, 299)
# usage: LABP=<Plugin Lab/> python3 gateopt.py <ref folder/setting> <seed> <iters> [start params]
# params: thr ratio range knee atk hold rel releaseLin detFall scHp scLp gain
import numpy as np, subprocess, sys, os
from scipy.io import wavfile
P = os.environ.get("LABP", "/mnt/user-data/uploads/Plugin Lab/")
HERE = os.path.dirname(os.path.abspath(__file__))
def rd(f): sr, x = wavfile.read(P + f); return sr, x.astype(np.float32)
def db(a): return 10 * np.log10(np.mean(np.asarray(a, dtype=np.float64) ** 2) + 1e-20)
ref = sys.argv[1]; names = [n for n in ["voice.wav", "levels.wav", "attrel.wav", "bursts.wav", "drums.wav"] if os.path.exists(P + ref + "/" + n)]
data = []
for n in names:
    sr, x = rd("_signals/" + n); _, d = rd(ref + "/" + n); d = d[:len(x)]; data.append((x[:len(d)], d, sr))
def run(x, sr, p):
    out = subprocess.run([HERE + "/gateraw", str(sr)] + [f"{v:.6g}" for v in p], input=np.ascontiguousarray(x).tobytes(), capture_output=True).stdout
    return np.frombuffer(out, dtype=np.float32).reshape(-1, 2)
def steps_db(sig, x):
    seg = len(x) // 17
    return np.array([10 * np.log10((np.mean(sig[i*seg+seg//4:(i+1)*seg-seg//4, 0] ** 2) + 1e-20) / np.mean(x[i*seg+seg//4:(i+1)*seg-seg//4, 0] ** 2)) for i in range(17)])
LI = names.index("levels.wav") if "levels.wav" in names else -1
REF = steps_db(data[LI][1], data[LI][0]) if LI >= 0 else None
def cost(p, show=False):
    tot = 0
    for (x, d, sr), n in zip(data, names):
        o = run(x, sr, p)[:len(d)]
        r = max(-80.0, db(d[:, 0] - o[:, 0]) - db(d[:, 0])); w = 2.0 if n in ("voice.wav", "drums.wav") else 1.0; tot += w * r
        if n == "levels.wav":
            e = np.sqrt(np.mean((np.maximum(steps_db(o, x), -60) - np.maximum(REF, -60)) ** 2)); tot += 3 * e
            if show: print("  level steps rms error %.2f dB" % e, "ours", np.round(steps_db(o, x), 1), "ref", np.round(REF, 1))
        if show: print(f"  {n}: residual {r:.1f} dB under the reference render (no plugin of ours: {db(d[:,0]-x[:,0])-db(d[:,0]):.1f})")
    return tot
names_p = "thr ratio range knee atk hold rel releaseLin detFall scHp scLp gain".split()
p = np.array([-36, 4, 20, 2, 1, 0, 500, 0.5, 10, 0, 0, 0.0]) if len(sys.argv) < 5 else np.array([float(a) for a in sys.argv[4].split(',')])
lo = np.array([-90, 1, 0, 0, 0.01, 0, 0.5, 0, 0.05, 0, 0, -6]); hi = np.array([0, 100, 100, 20, 300, 500, 5000, 1, 500, 5000, 22000, 6])
step = np.array([1, 0.3, 1, 0.5, 0.3, 5, 20, 0.1, 2, 10, 500, 0.05])
logp = np.array([False, True, False, False, True, False, True, False, True, False, False, False])   # stepped in log
if len(p) == 17:   # (2026-11-12) sidechain order (2 / 4) and the transient detector: scOrder transWeight transOffset transFastMs transSlowMs
    names_p += "scOrder transWeight transOffset transFastMs transSlowMs".split()
    lo = np.r_[lo, [2, 0, -40, 0.05, 1]]; hi = np.r_[hi, [4, 1, 40, 50, 2000]]; step = np.r_[step, [0, 0.05, 1, 0.2, 10]]
    logp = np.r_[logp, [False, False, False, True, True]]
rng = np.random.default_rng(int(sys.argv[2])); iters = int(sys.argv[3])
bc = cost(p); print("start", round(bc, 2))
for it in range(iters):
    sc = 1.0 if it < iters * 0.6 else 0.35; mask = rng.random(len(p)) < 0.4
    z = rng.normal(0, 1, len(p)) * sc * mask
    q = np.where(logp, np.maximum(p, 1e-3) * np.exp(0.25 * z), p + z * step)
    q = np.clip(q, lo, hi); c = cost(q)
    if c < bc: bc = c; p = q; print(it, round(bc, 2), flush=True)
print("best", ",".join(f"{v:.4g}" for v in p)); print(dict(zip(names_p, np.round(p, 3)))); cost(p, True)
