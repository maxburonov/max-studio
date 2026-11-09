#!/usr/bin/env python3
"""Match to Reference: trains the note model (mistake / on purpose / harmony) from vocalmatch_gen's CSV files and
writes src/vocal/VocalMatchWeights.inc.

    python3 train.py out.inc train1.csv [train2.csv ...]

A small network: the 11 note features standardised, one tanh layer (16), softmax over the 3 classes. Plain numpy,
full-batch Adam, L2, the classes weighted equally. Pairs with a seed in the last 10 % are held out and reported.
"""
import sys
import numpy as np

HIDDEN = 16


def load(paths):
    rows = []
    for p in paths:
        with open(p) as f:
            head = f.readline().strip().split(",")
            for line in f:
                rows.append([float(x) for x in line.strip().split(",")])
    a = np.array(rows)
    return head, a[:, 0].astype(int), a[:, 1].astype(int), a[:, 2:]


def main():
    out, paths = sys.argv[1], sys.argv[2:]
    head, seed, y, x = load(paths)
    cut = np.quantile(seed, 0.9)
    tr, va = seed <= cut, seed > cut
    mean = x[tr].mean(0)
    std = x[tr].std(0) + 1e-6
    xs = (x - mean) / std
    rng = np.random.default_rng(1)
    nf = x.shape[1]
    W1 = rng.normal(0, 1 / np.sqrt(nf), (HIDDEN, nf)); b1 = np.zeros(HIDDEN)
    W2 = rng.normal(0, 1 / np.sqrt(HIDDEN), (3, HIDDEN)); b2 = np.zeros(3)
    params = [W1, b1, W2, b2]
    m = [np.zeros_like(p) for p in params]; v = [np.zeros_like(p) for p in params]
    counts = np.bincount(y[tr], minlength=3).astype(float)
    cw = counts.sum() / (3 * np.maximum(counts, 1))
    X, Y = xs[tr], y[tr]
    sw = cw[Y]
    lr, l2 = 0.01, 1e-4

    def forward(X):
        h = np.tanh(X @ W1.T + b1)
        z = h @ W2.T + b2
        z -= z.max(1, keepdims=True)
        p = np.exp(z); p /= p.sum(1, keepdims=True)
        return h, p

    for it in range(1, 4001):
        h, p = forward(X)
        g = p.copy(); g[np.arange(len(Y)), Y] -= 1; g *= sw[:, None] / sw.sum()
        gW2 = g.T @ h + l2 * W2; gb2 = g.sum(0)
        gh = (g @ W2) * (1 - h * h)
        gW1 = gh.T @ X + l2 * W1; gb1 = gh.sum(0)
        for i, (pp, gg) in enumerate(zip(params, [gW1, gb1, gW2, gb2])):
            m[i] = 0.9 * m[i] + 0.1 * gg; v[i] = 0.999 * v[i] + 0.001 * gg * gg
            pp -= lr * (m[i] / (1 - 0.9 ** it)) / (np.sqrt(v[i] / (1 - 0.999 ** it)) + 1e-8)

    names = ["mistake", "on purpose", "harmony"]
    for label, mask in (("train", tr), ("held out", va)):
        _, p = forward(xs[mask])
        pred = p.argmax(1); yy = y[mask]
        print(f"{label}: {mask.sum()} notes, accuracy {np.mean(pred == yy):.3f}")
        for c in range(3):
            row = [int(np.sum((yy == c) & (pred == k))) for k in range(3)]
            print(f"   {names[c]:>10}: {row}  recall {row[c] / max(1, sum(row)):.3f}")

    def arr(a):
        return "{ " + ", ".join(f"{float(q):.8g}" for q in a) + " }"
    with open(out, "w") as f:
        f.write("// written by tools/vocalmatch/train.py (do not edit): the Match to Reference note model, trained on\n")
        f.write(f"// {len(y)} notes of synthetic singer pairs (vocalmatch_gen); held-out accuracy in docs/match_reference.md\n")
        f.write(f"constexpr int kMatchHidden = {HIDDEN};\n")
        f.write(f"constexpr double kMatchMean[{nf}] = {arr(mean)};\n")
        f.write(f"constexpr double kMatchStd[{nf}] = {arr(std)};\n")
        f.write(f"constexpr double kMatchW1[{HIDDEN}][{nf}] = {{\n" + ",\n".join("    " + arr(r) for r in W1) + " };\n")
        f.write(f"constexpr double kMatchB1[{HIDDEN}] = {arr(b1)};\n")
        f.write(f"constexpr double kMatchW2[3][{HIDDEN}] = {{\n" + ",\n".join("    " + arr(r) for r in W2) + " };\n")
        f.write(f"constexpr double kMatchB2[3] = {arr(b2)};\n")


if __name__ == "__main__":
    main()
