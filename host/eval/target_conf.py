"""Configuration files for a MIDAIR target running in sim mode.

Writes, for the demo feeder set (three dev scenarios on feeders F1..F3):
  feeders.conf   relay settings (md_settings text), one set for every feeder
  spans_F<k>.txt the labeller's span table for feeder k (from the network model)
  site.json      the HMI's site description (crewd --site)
  farend.conf    far-end nodes for edged and linecheck
  crew.txt       the demo crew: ids and PIN hashes (the PINs are in demo.json)
  demo.mdw       the waves svpub plays toward the target, one feeder slot each
  demo.json      what is in each slot

These go to /data/midair/etc on the image (scripts/build-qemu-image.sh,
scripts/deploy.sh); demo.mdw stays on the host, where svpub plays it.
Dev scenarios only: the demo never plays held-out data.

Usage: python -m host.eval.target_conf --out DIR
"""
from __future__ import annotations

import argparse
import json
import os
import shutil

from host.eval import runner, settings
from host.sim import render

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DEMO = [("break", "dev-ieee13-brk-00000"), ("fault", "dev-ieee13-fault_main-00006"),
        ("quiet", "dev-ieee13-load_step-")]
CREW = [(11, "4821"), (22, "7350")]


def pin_hash(crew_id: int, pin: str) -> int:
    """midair_pin_hash() in qnx/common/bkr.c: FNV-1a over the id's four bytes, then the PIN."""
    h = 2166136261
    for i in range(4):
        h ^= (crew_id >> (8 * i)) & 0xFF
        h = (h * 16777619) & 0xFFFFFFFF
    for ch in pin.encode():
        h ^= ch
        h = (h * 16777619) & 0xFFFFFFFF
    return h


def pick() -> list[tuple[str, str]]:
    paths = runner.split_paths("dev")
    out = []
    for kind, prefix in DEMO:
        p = sorted(p for p in paths if os.path.basename(p).startswith(prefix))[0]
        out.append((kind, p))
    return out


NAMES = ["Riverside", "Hill Road", "Orchard", "Mill Lane", "Quarry", "Station Road", "Ridge", "Harbour"]


def site(slots: list[dict], rig: bool = False) -> dict:
    """The HMI's site description (crewd --site): names, drawings, and the
    conductor height used by the fall clock's landing model. F1 is called the
    physical rig feeder only when the table-top rig is wired to it (rig=True);
    otherwise every feeder is shown as simulated."""
    feeders = []
    for s in slots:
        feeders.append({"feeder": s["feeder"], "name": NAMES[s["feeder"] - 1], "model": s["model"],
                        "physical": rig and s["feeder"] == 1, "height_m": round(s.get("height_m") or 9.0, 2)})
    return {"substation": "MIDAIR demo substation", "feeders": feeders}


def write(out_dir: str, rig: bool = False) -> dict:
    os.makedirs(out_dir, exist_ok=True)
    chosen = pick()
    waves, slots, fe_lines = [], [], []
    feeder_names = set()
    for k, (kind, path) in enumerate(chosen, start=1):
        sc, wave = runner.load_wave(path)
        waves.append(wave)
        feeder_names.add(sc["feeder"])
        slots.append({"feeder": k, "kind": kind, "scenario": os.path.basename(path)[:-5],
                      "model": sc["feeder"], "t_break": wave["truth"].get("t_break"),
                      "height_m": wave["truth"].get("height_m")})
        for i, (ph, vt) in enumerate(zip(wave["farend_phases"], wave["farend_vthr"])):
            fe_lines.append(f"F{k} node {i} phases {ph} vthr {vt:.3f}")
    if len(feeder_names) != 1:
        raise SystemExit("the demo set must use one feeder model (one settings file)")
    model = feeder_names.pop()
    with open(os.path.join(out_dir, "feeders.conf"), "w") as fh:
        fh.write(settings.to_conf(settings.settings_for(model, "full"),
                                  f"MIDAIR relay settings for {model} (host/eval/target_conf.py)"))
    with open(os.path.join(out_dir, "farend.conf"), "w") as fh:
        fh.write("# far-end nodes: F<feeder> node <n> phases <mask> vthr <volts> (host/eval/target_conf.py)\n")
        fh.write("\n".join(fe_lines) + "\n")
    with open(os.path.join(out_dir, "crew.txt"), "w") as fh:
        fh.write("# demo crew: id pin_hash (PINs in demo.json; replace for any real use)\n")
        for cid, pin in CREW:
            fh.write(f"{cid} {pin_hash(cid, pin)}\n")
    render.write_mdw(os.path.join(out_dir, "demo.mdw"), waves)
    span_table = os.path.join(ROOT, "qnx", "labeller", "spans", f"{model}.txt")
    for s in slots:             # the labeller's span table for each feeder (host/ml/spans.py)
        shutil.copyfile(span_table, os.path.join(out_dir, f"spans_F{s['feeder']}.txt"))
    with open(os.path.join(out_dir, "site.json"), "w") as fh:
        json.dump(site(slots, rig), fh, indent=1)
        fh.write("\n")
    meta = {"slots": slots, "crew": [{"id": c, "pin": p} for c, p in CREW], "model": model}
    with open(os.path.join(out_dir, "demo.json"), "w") as fh:
        json.dump(meta, fh, indent=1)
        fh.write("\n")
    return meta


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--rig", action="store_true", help="F1 is wired to the table-top rig (the Pi 5 with the rig)")
    a = ap.parse_args(argv)
    meta = write(a.out, a.rig)
    for s in meta["slots"]:
        print(f"F{s['feeder']}: {s['kind']:5s} {s['scenario']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
