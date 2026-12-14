"""Storm-maker: find what fools the relay on the dev feeder, shrink it, keep it.

  python -m host.storm search [--llm none|claude|api] [--n-families 6] [--budget 200] [--max-found 2]
  python -m host.storm regress        run the regression suite against the detector as it is now
  python -m host.storm families       validate the family files and list them

The search installs the held-out guard first: this process cannot open
data/heldout. Results go to evidence/storm/search.json (and one line per run
to evidence/storm/runs.jsonl); new fooling cases go to host/storm/regressions/.
"""
from __future__ import annotations

import argparse
import glob
import json
import os
import sys
import time

from host.sim import guard

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
FAM_DIR = os.path.join(ROOT, "host", "storm", "families")
EVID = os.path.join(ROOT, "evidence", "storm")


def _families(extra_raw: list[tuple[str, list]] | None = None):
    from host.sim.render import feeder
    from host.storm import family as fm
    good, bad = fm.load_families(sorted(glob.glob(os.path.join(FAM_DIR, "*.json"))), feeder)
    origin = {f["name"]: "hand-written" for f in good}
    for src, raw in extra_raw or []:
        for fam in raw:
            try:
                if not isinstance(fam, dict):
                    raise fm.FamilyError("not an object")
                fd = fam.get("base", {}).get("feeder")
                if fd not in fm.DEV_FEEDERS:
                    raise fm.FamilyError(f"feeder {fd!r} is not a dev feeder")
                v = fm.validate_family(fam, feeder(fd))
                if v["name"] in origin:
                    v["name"] = v["name"] + "_llm"
                    v["base"]["id"] = f"storm-{v['name']}"
                good.append(v)
                origin[v["name"]] = src
            except fm.FamilyError as e:
                bad.append({"file": src, "name": fam.get("name") if isinstance(fam, dict) else None, "why": str(e)})
    return good, bad, origin


def cmd_search(a) -> int:
    guard.enter_tuning("host.storm")
    from host.sim.render import feeder
    from host.storm import optimise, regress, shrink
    from host.storm.judge import judge

    os.makedirs(EVID, exist_ok=True)
    t0 = time.time()
    extra = []
    llm_note = None
    if a.llm != "none":
        from host.storm import propose
        base, _, _ = _families()
        try:
            path, raw = propose.propose(feeder("ieee13"), base, a.n_families, a.llm)
            extra.append((os.path.relpath(path, ROOT), raw))
            llm_note = {"backend": a.llm, "file": os.path.relpath(path, ROOT), "families_returned": len(raw)}
        except Exception as e:      # the storm-maker still runs on the hand-written families
            llm_note = {"backend": a.llm, "error": str(e)[:500]}
            print(f"proposer failed, continuing without it: {e}", file=sys.stderr)
    fams, rejected, origin = _families(extra)
    print(f"{len(fams)} families valid, {len(rejected)} rejected by the physics validator")
    for r in rejected:
        print(f"  rejected {r['name']} ({r['file']}): {r['why']}")
    runs, saved = [], []
    for i, fam in enumerate(fams):
        res = optimise.search(fam, budget=a.budget, max_found=a.max_found, seed=a.seed + i, log=print)
        fam_saved = []
        for hit in res["found"]:
            want = hit["outcome"]

            def still(sc, want=want):
                from host.storm.family import admissible
                if admissible(sc):
                    return False
                try:
                    return judge(sc)["outcome"] == want
                except Exception:
                    return False
            small, st = shrink.shrink(hit["scenario"], still, budget=a.shrink_budget)
            if a.dry_run:
                continue
            rec = regress.save(small, fam, origin.get(fam["name"], "hand-written"), st, len(hit["scenario"]["events"]))
            if rec:
                fam_saved.append(rec["id"])
                saved.append(rec["id"])
                print(f"  saved {rec['id']}: {rec['explanation']}")
        runs.append({"family": fam["name"], "origin": origin.get(fam["name"]), "reason": fam["reason"],
                     "expect": fam["expect"], "evals": res["evals"],
                     "best_margin": res["best"]["margin"] if res["best"] else None,
                     "fooling_points": len(res["found"]), "outcomes": [h["outcome"] for h in res["found"]],
                     "saved": fam_saved})
    optimise.close_pool()
    out = {"detector": regress.detector_id(), "llm": llm_note, "budget_per_family": a.budget, "seed": a.seed,
           "families": runs, "rejected": rejected, "new_regressions": saved,
           "evaluations": sum(r["evals"] for r in runs), "seconds": round(time.time() - t0, 1),
           "split": "dev (IEEE 13) only; held-out guard installed"}
    if a.dry_run:
        print(f"dry run: {out['evaluations']} evaluations, nothing saved")
        return 0
    with open(os.path.join(EVID, "search.json"), "w") as fh:
        json.dump(out, fh, indent=1, sort_keys=True)
        fh.write("\n")
    with open(os.path.join(EVID, "runs.jsonl"), "a") as fh:
        fh.write(json.dumps({k: out[k] for k in ("detector", "llm", "evaluations", "new_regressions", "seconds")},
                            sort_keys=True) + "\n")
    fooled = sum(1 for r in runs if r["fooling_points"])
    print(f"{out['evaluations']} evaluations, {fooled}/{len(runs)} families fooled the relay, "
          f"{len(saved)} new regressions, {out['seconds']} s")
    return 0


def cmd_regress(a) -> int:
    from host.storm import regress
    rows = regress.run_suite()
    bad = 0
    for r in rows:
        state = "fixed" if r["fixed"] else ("still failing (known)" if r["known_failing"] else "FAILING")
        bad += (not r["fixed"]) and (not r["known_failing"])
        print(f"{r['id']} {r['family']:32s} found {r['outcome_when_found']:10s} now {r['outcome_now']:10s} {state}")
    print(f"{len(rows)} regressions, {sum(r['fixed'] for r in rows)} pass, {bad} unexpected failures")
    return 1 if bad else 0


def cmd_families(a) -> int:
    fams, bad, origin = _families()
    for f in fams:
        print(f"{f['name']:32s} {f['expect']:5s} {len(f['params'])} params  {origin[f['name']]}")
    for b in bad:
        print(f"REJECTED {b['name']} ({b['file']}): {b['why']}")
    return 1 if bad else 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="python -m host.storm")
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("search")
    s.add_argument("--llm", choices=["none", "claude", "api"], default="none")
    s.add_argument("--n-families", type=int, default=6)
    s.add_argument("--budget", type=int, default=200)
    s.add_argument("--max-found", type=int, default=2)
    s.add_argument("--shrink-budget", type=int, default=300)
    s.add_argument("--seed", type=int, default=0)
    s.add_argument("--dry-run", action="store_true", help="search and shrink, save nothing")
    sub.add_parser("regress")
    sub.add_parser("families")
    a = ap.parse_args(argv)
    return {"search": cmd_search, "regress": cmd_regress, "families": cmd_families}[a.cmd](a)


if __name__ == "__main__":
    raise SystemExit(main())
