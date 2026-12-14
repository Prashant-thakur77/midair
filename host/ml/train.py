"""Train the labeller on the dev feeder only and export it for the C process.

  python -m host.ml.train [--extra-nonbreak 1500] [--extra-break-reps 6] [--epochs 800] [--out-dir DIR]

Data: the dev split, the storm-maker's regressions and extra IEEE 13 scenarios
from the dataset generator with their own seed. The held-out guard is
installed first: this process cannot open data/heldout.

Model: 40 inputs (standardised) -> 32 ReLU -> 32 ReLU -> 7 class logits, plus
a second head (one linear unit on the second hidden layer, clipped to 0..1 in
use) for the fraction of the phase current a break removed. Plain numpy, full
batch Adam, fixed seed: the same data gives the same weights.

Writes qnx/labeller/labeller_weights.h (hex floats, exact), host/ml/model.json
and evidence/labeller/train.json.
"""
from __future__ import annotations

import argparse
import json
import os
import time

import numpy as np

from host.sim import guard

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
HEADER = os.path.join(ROOT, "qnx", "labeller", "labeller_weights.h")
MODEL = os.path.join(ROOT, "host", "ml", "model.json")
EVID = os.path.join(ROOT, "evidence", "labeller")
NH = 32


def init(rng, nin, ncls):
    def he(a, b):
        return (rng.standard_normal((a, b)) * np.sqrt(2.0 / b)).astype(np.float64)
    return {"w1": he(NH, nin), "b1": np.zeros(NH), "w2": he(NH, NH), "b2": np.zeros(NH),
            "w3": he(ncls, NH) * 0.5, "b3": np.zeros(ncls), "wr": he(1, NH)[0] * 0.5, "br": np.zeros(1)}


def forward(P, X):
    h1 = np.maximum(0.0, X @ P["w1"].T + P["b1"])
    h2 = np.maximum(0.0, h1 @ P["w2"].T + P["b2"])
    return h1, h2, h2 @ P["w3"].T + P["b3"], h2 @ P["wr"] + P["br"][0]


def loss_grad(P, X, y, r, cw, l2, w_reg):
    n = X.shape[0]
    h1, h2, z, reg = forward(P, X)
    z = z - z.max(axis=1, keepdims=True)
    p = np.exp(z)
    p /= p.sum(axis=1, keepdims=True)
    wt = cw[y]
    ce = -(wt * np.log(p[np.arange(n), y] + 1e-12)).sum() / wt.sum()
    dz = p.copy()
    dz[np.arange(n), y] -= 1.0
    dz *= (wt / wt.sum())[:, None]
    m = ~np.isnan(r)
    nr = max(1, int(m.sum()))
    err = np.where(m, reg - np.nan_to_num(r), 0.0)
    mse = (err ** 2).sum() / nr
    dreg = w_reg * 2.0 * err / nr
    G = {"w3": dz.T @ h2, "b3": dz.sum(0), "wr": dreg @ h2, "br": np.array([dreg.sum()])}
    dh2 = dz @ P["w3"] + np.outer(dreg, P["wr"])
    dh2 *= h2 > 0
    G["w2"] = dh2.T @ h1
    G["b2"] = dh2.sum(0)
    dh1 = dh2 @ P["w2"]
    dh1 *= h1 > 0
    G["w1"] = dh1.T @ X
    G["b1"] = dh1.sum(0)
    for k in ("w1", "w2", "w3", "wr"):
        G[k] = G[k] + l2 * P[k]
    return ce + w_reg * mse, ce, mse, G


def train(X, y, r, ncls, epochs, seed, lr=3e-3, l2=1e-4, w_reg=1.0):
    rng = np.random.default_rng(seed)
    P = init(rng, X.shape[1], ncls)
    counts = np.bincount(y, minlength=ncls).astype(float)
    cw = np.where(counts > 0, counts.sum() / (ncls * np.maximum(counts, 1)), 0.0)
    M = {k: np.zeros_like(v) for k, v in P.items()}
    V = {k: np.zeros_like(v) for k, v in P.items()}
    b1, b2, eps = 0.9, 0.999, 1e-8
    hist = []
    for t in range(1, epochs + 1):
        L, ce, mse, G = loss_grad(P, X, y, r, cw, l2, w_reg)
        for k in P:
            M[k] = b1 * M[k] + (1 - b1) * G[k]
            V[k] = b2 * V[k] + (1 - b2) * G[k] ** 2
            P[k] -= lr * (M[k] / (1 - b1 ** t)) / (np.sqrt(V[k] / (1 - b2 ** t)) + eps)
        if t % 100 == 0 or t == epochs:
            hist.append({"epoch": t, "loss": float(L), "ce": float(ce), "mse": float(mse)})
    return P, hist


def predict(P, mean, std, X):
    Xs = (X - mean) / std
    _, _, z, reg = forward(P, Xs)
    return z.argmax(1), np.clip(reg, 0.0, 1.0)


def confusion(y, pred, ncls):
    m = np.zeros((ncls, ncls), dtype=int)
    for a, b in zip(y, pred):
        m[a, b] += 1
    return m


def _c_array(name, a):
    a = np.asarray(a, dtype=np.float32)
    if a.ndim == 1:
        body = ", ".join(float(v).hex() + "f" for v in a)
        return f"static const float {name}[{a.shape[0]}] = {{ {body} }};\n"
    rows = ",\n    ".join("{ " + ", ".join(float(v).hex() + "f" for v in row) + " }" for row in a)
    return f"static const float {name}[{a.shape[0]}][{a.shape[1]}] = {{\n    {rows}\n}};\n"


def export_header(P, mean, std, classes, meta):
    os.makedirs(os.path.dirname(HEADER), exist_ok=True)
    with open(HEADER, "w") as fh:
        fh.write("/* Labeller weights, written by host/ml/train.py. Do not edit.\n")
        fh.write(f" * Trained on the dev feeder only: {meta}\n */\n")
        fh.write("#ifndef MIDAIR_LABELLER_WEIGHTS_H\n#define MIDAIR_LABELLER_WEIGHTS_H\n\n")
        fh.write(f"#define LB_NIN {mean.shape[0]}\n#define LB_NH {NH}\n#define LB_NCLS {len(classes)}\n\n")
        fh.write("static const char *const lb_classes[LB_NCLS] = { " +
                 ", ".join(f'"{c}"' for c in classes) + " };\n")
        fh.write(_c_array("lb_mean", mean))
        fh.write(_c_array("lb_std", std))
        for k in ("w1", "b1", "w2", "b2", "w3", "b3", "wr", "br"):
            fh.write(_c_array(f"lb_{k}", P[k]))
        fh.write("\n#endif\n")


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--extra-nonbreak", type=int, default=1500)
    ap.add_argument("--extra-break-reps", type=int, default=6)
    ap.add_argument("--epochs", type=int, default=800)
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--out-dir", default=None, help="write the header, model and stats here instead (for tests)")
    a = ap.parse_args(argv)
    global HEADER, MODEL, EVID
    if a.out_dir:
        HEADER, MODEL, EVID = (os.path.join(a.out_dir, n) for n in ("labeller_weights.h", "model.json", "."))
    guard.enter_tuning("host.ml.train")
    from host.eval import runner
    from host.ml import data
    from host.storm import regress

    t0 = time.time()
    dev = data.from_paths(runner.split_paths("dev"))
    regs = data.from_scenarios([r["scenario"] for r in regress.existing()])
    extra = data.from_scenarios(data.extra_dev_feeder(a.extra_nonbreak, a.extra_break_reps, 3_000_000 + a.seed))
    pool = dev + regs + extra
    # validation: one sample in five from the dev split itself (never trained on)
    val_ids = {s["id"] for k, s in enumerate(dev) if k % 5 == 0}
    tr = [s for s in pool if s["id"] not in val_ids]
    va = [s for s in pool if s["id"] in val_ids]
    X, y, r = data.stack(tr)
    mean = X.mean(0)
    std = np.maximum(X.std(0), 1e-3)
    ncls = len(data.CLASSES)
    P, hist = train((X - mean) / std, y, r, ncls, a.epochs, a.seed)
    Xv, yv, rv = data.stack(va)
    pv, regv = predict(P, mean, std, Xv)
    pt, _ = predict(P, mean, std, X)
    m = ~np.isnan(rv)
    stats = {"samples": {"dev": len(dev), "regressions": len(regs), "extra_ieee13": len(extra),
                         "train": len(tr), "validation_from_dev": len(va)},
             "class_counts_train": dict(zip(data.CLASSES, np.bincount(y, minlength=ncls).tolist())),
             "train_accuracy": float((pt == y).mean()),
             "validation_accuracy": float((pv == yv).mean()),
             "validation_confusion": confusion(yv, pv, ncls).tolist(),
             "validation_lost_frac_mae": float(np.abs(regv[m] - rv[m]).mean()) if m.any() else None,
             "classes": data.CLASSES, "epochs": a.epochs, "seed": a.seed, "history": hist,
             "split": "dev feeder (IEEE 13) only; held-out guard installed",
             "seconds": round(time.time() - t0, 1)}
    meta = (f"{len(tr)} samples ({len(dev)} dev, {len(regs)} storm regressions, {len(extra)} extra IEEE 13 "
            f"scenarios with seed {3_000_000 + a.seed}), {a.epochs} epochs, seed {a.seed}.")
    export_header(P, mean, std, data.CLASSES, meta)
    os.makedirs(EVID, exist_ok=True)
    with open(MODEL, "w") as fh:
        json.dump({"classes": data.CLASSES, "mean": mean.tolist(), "std": std.tolist(),
                   **{k: np.asarray(v, dtype=np.float32).tolist() for k, v in P.items()}}, fh)
        fh.write("\n")
    with open(os.path.join(EVID, "train.json"), "w") as fh:
        json.dump(stats, fh, indent=1)
        fh.write("\n")
    print(json.dumps({k: v for k, v in stats.items() if k not in ("history", "validation_confusion")}, indent=1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
