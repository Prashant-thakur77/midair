"""Held-out evaluation of the labeller, and the equivalence vectors.

  python -m host.ml.evaluate [--vectors 1000]

1. The held-out split (IEEE 34 and IEEE 123, hash-verified) through the
   detection library in MIDAIR full mode; every scenario where the relay saw
   an event is labelled by the C inference (the object file the labeller
   process links). Confusion matrix per feeder, lost-fraction error on breaks,
   and where the true span ranks in the labeller's span list. Nothing here
   feeds back into training: train.py runs under the held-out guard.
2. 1,000 feature vectors (dev features plus seeded perturbations) through the
   C inference and through an independent numpy reference that reads the
   weights from labeller_weights.h: logits and lost fraction must be
   bit-identical. The vectors and the host outputs go to vectors.bin, which
   `labeller --vectors FILE` re-checks on any target.

Writes evidence/labeller/heldout.json, heldout.md, equivalence.json, vectors.bin.
"""
from __future__ import annotations

import argparse
import json
import os
import struct
import subprocess

import numpy as np

from host.ml import data, mlabel, spans

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
EVID = os.path.join(ROOT, "evidence", "labeller")
SPAN_DIR = os.path.join(ROOT, "qnx", "labeller", "spans")
LABELLER = os.path.join(ROOT, "build", "qnx", "labeller")


def rank_of(rows, phase: int, pred: float, true_span: str) -> tuple[int | None, int]:
    """1-based position of the true span in the labeller's ranking (same rule
    as lb_rank_spans: distance in lost fraction, ties keep table order)."""
    cand = [(abs(np.float32(lost) - np.float32(pred)), i, nm) for i, (nm, ph, lost) in enumerate(rows) if ph == phase]
    cand.sort(key=lambda c: (c[0], c[1]))
    for pos, (_, _, nm) in enumerate(cand, 1):
        if nm == true_span:
            return pos, len(cand)
    return None, len(cand)


def heldout() -> dict:
    from host.eval import runner
    from host.sim.dataset import verify
    if not verify():
        raise SystemExit("dataset hash mismatch: refusing to report")
    paths = runner.split_paths("heldout")
    samples = data.from_paths(paths)
    cls_names = mlabel.classes()
    assert cls_names == data.CLASSES
    out = {"split": "heldout", "scenarios": len(paths), "model": mlabel.model_id(), "classes": cls_names,
           "inference": "C (build/qnx/libmlabel.so, the labeller's own object file)", "feeders": {}}
    for feeder in sorted({s["feeder"] for s in samples}):
        S = [s for s in samples if s["feeder"] == feeder]
        X, y, lost = data.stack(S)
        R = mlabel.infer_many(X)
        pred = R["cls"]
        cm = np.zeros((len(cls_names), len(cls_names)), dtype=int)
        for a, b in zip(y, pred):
            cm[a, b] += 1
        present = [k for k in range(len(cls_names)) if cm[k].sum()]
        recall = {cls_names[k]: round(float(cm[k, k] / cm[k].sum()), 4) for k in present}
        brk = y == 0
        rows = spans.load(os.path.join(SPAN_DIR, f"{feeder}.txt"))
        ranks, cands, unranked = [], [], 0
        for s, p_cls, p_lost in zip(S, pred, R["lost_frac"]):
            if s["y"] != 0 or p_cls != 0:
                continue
            pos, nc = rank_of(rows, int(s["phase"]), float(p_lost), s["span"])
            cands.append(nc)
            if pos is None:
                unranked += 1
            else:
                ranks.append(pos)
        nb = len(cands)
        m = brk & ~np.isnan(lost)
        out["feeders"][feeder] = {
            "samples": len(S),
            "accuracy": round(float((pred == y).mean()), 4),
            "confusion": cm.tolist(),
            "recall": recall,
            "break_precision": round(float(cm[0, 0] / cm[:, 0].sum()), 4) if cm[:, 0].sum() else None,
            "lost_frac_mae_breaks": round(float(np.abs(R["lost_frac"][m] - lost[m]).mean()), 4) if m.any() else None,
            "span_ranking": {
                "breaks_labelled_break": nb,
                "true_span_first": sum(1 for r in ranks if r == 1),
                "true_span_in_top3": sum(1 for r in ranks if r <= 3),
                "true_span_in_top10": sum(1 for r in ranks if r <= 10),
                "true_span_not_in_table": unranked,
                "median_rank": float(np.median(ranks)) if ranks else None,
                "median_candidates_on_phase": float(np.median(cands)) if cands else None,
            },
        }
    out["samples"] = len(samples)
    out["scenarios_without_event"] = len(paths) - len(samples)
    return out


def write_md(h: dict, path: str):
    L = [f"# Labeller on held-out feeders (model {h['model']})", "",
         f"{h['scenarios']} held-out scenarios; {h['samples']} had an event the relay saw and were labelled "
         f"({h['scenarios_without_event']} had none). Inference: {h['inference']}.", ""]
    for feeder, v in h["feeders"].items():
        L += [f"## {feeder}", "", f"Accuracy {v['accuracy']:.3f} on {v['samples']} events. "
              f"Break precision {v['break_precision']}, lost-fraction MAE on breaks {v['lost_frac_mae_breaks']}.", "",
              "| true \\ labelled | " + " | ".join(h["classes"]) + " |",
              "|---|" + "---|" * len(h["classes"])]
        for k, row in enumerate(v["confusion"]):
            L.append(f"| {h['classes'][k]} | " + " | ".join(str(c) for c in row) + " |")
        r = v["span_ranking"]
        L += ["", f"Span list for breaks labelled break ({r['breaks_labelled_break']}): true span first "
              f"{r['true_span_first']}, in the top 3 {r['true_span_in_top3']}, in the top 10 {r['true_span_in_top10']}; "
              f"median rank {r['median_rank']} of a median {r['median_candidates_on_phase']} spans on that phase.", ""]
    with open(path, "w") as fh:
        fh.write("\n".join(L) + "\n")


def vectors(n: int, seed: int = 7) -> dict:
    from host.eval import runner
    dev = data.from_paths(runner.split_paths("dev"))
    X0, _, _ = data.stack(dev)
    W = mlabel.header_weights()
    rng = np.random.default_rng(seed)
    rows = [X0[i % len(X0)] for i in range(min(n, len(X0)))]
    while len(rows) < n - 3:
        base = X0[rng.integers(len(X0))]
        rows.append((base + rng.standard_normal(40).astype(np.float32) * W["std"] * np.float32(0.5)).astype(np.float32))
    rows += [np.zeros(40, np.float32), W["mean"].copy(), (W["mean"] + 10 * W["std"]).astype(np.float32)][: n - len(rows)]
    X = np.stack(rows).astype(np.float32)
    R = mlabel.infer_many(X)
    same_logits = same_lost = 0
    for i, x in enumerate(X):
        z, r = mlabel.reference(x, W)
        same_logits += R["logits"][i].tobytes() == z.tobytes()
        same_lost += R["lost_raw"][i].tobytes() == r.tobytes()
    path = os.path.join(EVID, "vectors.bin")
    with open(path, "wb") as fh:
        fh.write(b"MLBV" + struct.pack("<5I", 1, n, 40, 7, int(mlabel.model_id(), 16)))
        for i in range(n):
            fh.write(X[i].tobytes() + R["logits"][i].tobytes() + R["prob"][i].tobytes() + R["lost_raw"][i].tobytes())
    eq = {"vectors": n, "model": mlabel.model_id(), "file": os.path.relpath(path, ROOT),
          "host_c_vs_numpy_reference": {"logits_bit_identical": same_logits, "lost_bit_identical": same_lost},
          "classes_seen": {c: int((R["cls"] == k).sum()) for k, c in enumerate(mlabel.classes())}}
    if os.path.exists(LABELLER):
        p = subprocess.run([LABELLER, "--vectors", path], capture_output=True, text=True)
        eq["labeller_process_host"] = json.loads(p.stdout.strip().splitlines()[-1])
    eq["target"] = "run `labeller --vectors vectors.bin` on the QNX target and save its line next to this file"
    return eq


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--vectors", type=int, default=1000)
    a = ap.parse_args(argv)
    os.makedirs(EVID, exist_ok=True)
    eq = vectors(a.vectors)
    with open(os.path.join(EVID, "equivalence.json"), "w") as fh:
        json.dump(eq, fh, indent=1)
        fh.write("\n")
    h = heldout()
    with open(os.path.join(EVID, "heldout.json"), "w") as fh:
        json.dump(h, fh, indent=1)
        fh.write("\n")
    write_md(h, os.path.join(EVID, "heldout.md"))
    print(json.dumps(eq, indent=1))
    print(open(os.path.join(EVID, "heldout.md")).read())
    ok = eq["host_c_vs_numpy_reference"]["logits_bit_identical"] == a.vectors and \
        eq["host_c_vs_numpy_reference"]["lost_bit_identical"] == a.vectors and \
        eq.get("labeller_process_host", {}).get("pass", False)
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
