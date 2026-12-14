"""Coverage map: where on each feeder a falling wire is made dead before it
lands, and where it is not (the blind zone: span-phases whose loss no far-end
node can see).

  python -m host.eval.coverage [--split heldout]

Reads the official run's rows (evidence/<split>/rows.jsonl, MIDAIR full mode;
nothing is re-run or tuned here) and the feeder drawings
(hmi/public/feeders/<feeder>.json, from host/hmi/topology.py). Writes
evidence/coverage/coverage.json (the HMI's coverage screen reads it),
COVERAGE.md, and one SVG map per feeder.
"""
from __future__ import annotations

import argparse
import json
import os
from collections import defaultdict

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
TOPO = os.path.join(ROOT, "hmi", "public", "feeders")
OUT = os.path.join(ROOT, "evidence", "coverage")


def aggregate(rows: list[dict], topo: dict) -> dict:
    per = defaultdict(lambda: {"breaks": 0, "air": 0, "ground": 0, "missed": 0, "early_trip": 0})
    for r in rows:
        if r["mode"] != "full" or r["kind"] != "break":
            continue
        k = f"{r['span']}:{r['phase']}"
        per[k]["breaks"] += 1
        per[k][r["outcome"]] = per[k].get(r["outcome"], 0) + 1
    spans = {}
    for k, cov in topo["covered"].items():
        p = per.get(k)
        spans[k] = {"covered": cov, **(dict(p) if p else {"breaks": 0, "air": 0, "ground": 0, "missed": 0,
                                                           "early_trip": 0})}
        spans[k]["air_rate"] = round(spans[k]["air"] / spans[k]["breaks"], 4) if spans[k]["breaks"] else None

    def tot(sel):
        b = sum(v["breaks"] for v in sel)
        a = sum(v["air"] for v in sel)
        return {"span_phases": len(sel), "tested_span_phases": sum(1 for v in sel if v["breaks"]), "breaks": b,
                "air": a, "air_rate": round(a / b, 4) if b else None}
    cov = [v for v in spans.values() if v["covered"]]
    blind = [v for v in spans.values() if not v["covered"]]
    return {"spans": spans, "covered": tot(cov), "blind_zone": tot(blind),
            "covered_share_of_span_phases": round(len(cov) / len(spans), 4) if spans else None}


COLORS = {"none": "#3a4250", "blind": "#ff4d6d", "low": "#ffb020", "high": "#2bd9a0"}


def color(v: dict | None) -> str:
    if not v or not v["breaks"]:
        return COLORS["none"] if (v is None or v["covered"]) else COLORS["blind"]
    r = v["air_rate"]
    return COLORS["high"] if r >= 0.9 else COLORS["low"] if r > 0 else COLORS["blind"]


def svg(topo: dict, cov: dict, title: str) -> str:
    x0, y0, x1, y1 = topo["bounds"]
    w, h = 900.0, 640.0
    pad = 40.0
    sx = (w - 2 * pad) / max(x1 - x0, 1e-9)
    sy = (h - 2 * pad - 40) / max(y1 - y0, 1e-9)
    s = min(sx, sy)

    def P(b):
        x, y = topo["buses"][b]
        return pad + (x - x0) * s, h - pad - (y - y0) * s

    out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w:.0f} {h:.0f}" font-family="sans-serif">',
           f'<rect width="{w:.0f}" height="{h:.0f}" fill="#0d1117"/>',
           f'<text x="{pad}" y="28" fill="#e6edf3" font-size="18">{title}</text>']
    for e in topo["edges"]:
        if e["bus1"] not in topo["buses"] or e["bus2"] not in topo["buses"]:
            continue
        (ax, ay), (bx, by) = P(e["bus1"]), P(e["bus2"])
        if e["span"]:
            vals = [cov["spans"].get(f"{e['name']}:{p}") for p in e["phases"]]
            # the worst phase of the span sets its colour; a blind phase always shows
            cols = [color(v) for v in vals]
            c = COLORS["blind"] if COLORS["blind"] in cols else COLORS["low"] if COLORS["low"] in cols else cols[0]
            out.append(f'<line x1="{ax:.1f}" y1="{ay:.1f}" x2="{bx:.1f}" y2="{by:.1f}" stroke="{c}" '
                       f'stroke-width="5" stroke-linecap="round"/>')
        else:
            out.append(f'<line x1="{ax:.1f}" y1="{ay:.1f}" x2="{bx:.1f}" y2="{by:.1f}" stroke="#56606e" '
                       f'stroke-width="2" stroke-dasharray="4 3"/>')
    for fe in topo["farends"]:
        if fe["bus"] in topo["buses"]:
            x, y = P(fe["bus"])
            out.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="9" fill="none" stroke="#58a6ff" stroke-width="3"/>')
    if topo["relay_bus"] in topo["buses"]:
        x, y = P(topo["relay_bus"])
        out.append(f'<rect x="{x - 8:.1f}" y="{y - 8:.1f}" width="16" height="16" fill="#e6edf3"/>')
    leg = [("dead before ground in at least 90% of tested breaks", COLORS["high"]),
           ("sometimes", COLORS["low"]), ("blind zone: no far-end node sees this phase", COLORS["blind"]),
           ("no test break on this span", COLORS["none"])]
    for i, (t, c) in enumerate(leg):
        y = h - 18 - 18 * (len(leg) - 1 - i)
        out.append(f'<rect x="{w - 330}" y="{y - 10}" width="14" height="6" fill="{c}"/>'
                   f'<text x="{w - 310}" y="{y - 4}" fill="#c9d1d9" font-size="11">{t}</text>')
    out.append(f'<circle cx="{w - 323}" cy="{h - 100}" r="6" fill="none" stroke="#58a6ff" stroke-width="2"/>'
               f'<text x="{w - 310}" y="{h - 96}" fill="#c9d1d9" font-size="11">far-end node</text>')
    out.append("</svg>")
    return "\n".join(out) + "\n"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--split", default="heldout", choices=["dev", "heldout"])
    a = ap.parse_args(argv)
    rows = [json.loads(ln) for ln in open(os.path.join(ROOT, "evidence", a.split, "rows.jsonl"))]
    os.makedirs(OUT, exist_ok=True)
    res = {"split": a.split, "mode": "full", "source": f"evidence/{a.split}/rows.jsonl", "feeders": {}}
    md = [f"# Coverage on the {a.split} feeders (MIDAIR full mode)", "",
          "A span-phase is covered when a far-end node is downstream of it on that phase. "
          "Counts are from the official run's rows; nothing is re-run.", "",
          "| feeder | span-phases | covered | breaks on covered | dead before ground | breaks in the blind zone | "
          "dead before ground |", "|---|---|---|---|---|---|---|"]
    for feeder in sorted({r["feeder"] for r in rows}):
        topo = json.load(open(os.path.join(TOPO, f"{feeder}.json")))
        cov = aggregate([r for r in rows if r["feeder"] == feeder], topo)
        res["feeders"][feeder] = cov
        c, b = cov["covered"], cov["blind_zone"]
        md.append(f"| {feeder} | {len(cov['spans'])} | {c['span_phases']} | {c['breaks']} | {c['air']} | "
                  f"{b['breaks']} | {b['air']} |")
        with open(os.path.join(OUT, f"{feeder}.svg"), "w") as fh:
            fh.write(svg(topo, cov, f"{feeder}: where a falling wire is dead before it lands ({a.split})"))
    md += ["", "The blind zone is published as a result: without a far-end node beyond a span, the far-end method "
           "cannot see that span's break, and the single-ended method alone did not make those wires dead in time.", ""]
    with open(os.path.join(OUT, "coverage.json"), "w") as fh:
        json.dump(res, fh, indent=1)
        fh.write("\n")
    with open(os.path.join(OUT, "COVERAGE.md"), "w") as fh:
        fh.write("\n".join(md))
    print("\n".join(md))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
