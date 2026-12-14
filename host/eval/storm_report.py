"""Storm-maker report: what it found, what was fixed, what still fails, and the
held-out results before and after the fixes.

  python -m host.eval.storm_report

Reads (never writes) the storm-maker's outputs and two held-out evaluations
made by host/eval/report.py:
  evidence/storm/heldout_before/results.json   detector and settings before the fixes
  evidence/heldout/results.json                detector and settings now
Both use the same simulator and the same hashed held-out set. Writes
evidence/storm/report.json and evidence/storm/REPORT.md.

This is an evaluation script, not part of the storm-maker: the storm-maker
process never opens data/heldout (host/sim/guard.py, tests/py/test_storm.py).
"""
from __future__ import annotations

import json
import os

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
EVID = os.path.join(ROOT, "evidence", "storm")
BEFORE = os.path.join(EVID, "heldout_before", "results.json")
AFTER = os.path.join(ROOT, "evidence", "heldout", "results.json")
KEYS = ["breaks", "air", "ground", "missed", "nonbreak", "false_trips", "dead_before_ground_pct",
        "decision_ms_p50", "decision_ms_p99"]

# Changes made in response to the storm-maker's cases (what, where, which cases).
CHANGES = [
    {"what": "detector: a far-end node reporting a lost phase opens an event at once, even in the hold-off after a "
             "no-break verdict (the hold-off mutes current-triggered events only); the far-end picture a verdict "
             "covered is marked as seen", "where": "qnx/detect/feeder.c", "cases": ["R001", "R002", "R008"]},
    {"what": "detector: the far-end method vetoes a break only when the phases that went missing rose in current "
             "more than the other phases (a fuse clearing a fault), not on any recent overcurrent or rise "
             "(setting fault_rise_pu, tuned on dev and the regressions)", "where": "qnx/detect/break_far.c",
     "cases": ["R001", "R002", "R005", "R006"]},
    {"what": "simulator: a cold-load pickup's decay steps are solved in time order, and a ramp stops where the next "
             "stage starts, so a break during the decay is no longer painted over", "where": "host/sim/solve.py, "
             "host/sim/synth.py", "cases": ["R003", "R004"]},
    {"what": "far-end node rule (firmware and simulator): the line-to-line test only applies to two phases that "
             "both have full magnitude, so a dead phase no longer takes its healthy neighbours with it",
     "where": "firmware/farend/fe_logic.c, host/sim/synth.py", "cases": ["R002"]},
]


def _load(p):
    with open(p) as fh:
        return json.load(fh)


def main() -> int:
    from host.storm import regress
    rows = regress.run_suite()
    known = regress.known_failing()
    recs = {r["id"]: r for r in regress.existing()}
    search = _load(os.path.join(EVID, "search.json"))
    runs = []
    with open(os.path.join(EVID, "runs.jsonl")) as fh:
        runs = [json.loads(ln) for ln in fh if ln.strip()]
    before, after = _load(BEFORE), _load(AFTER)

    def origin(r):
        return "llm" if r["found_by"].startswith("host/storm/proposals/") else "hand-written"
    fams = search["families"]
    heldout = {}
    for key in sorted(after["summary"]):
        b, a = before["summary"].get(key), after["summary"][key]
        if b is None:
            continue
        heldout[key] = {"before": {k: b[k] for k in KEYS}, "after": {k: a[k] for k in KEYS},
                        "change": {k: a[k] - b[k] for k in ("air", "ground", "missed", "false_trips")}}
    full = {k: v for k, v in heldout.items() if k.endswith("/full")}
    rep = {
        "split": "storm-maker runs on dev (IEEE 13) only; held-out (IEEE 34, IEEE 123) evaluated separately",
        "fooling_cases_found": len(rows),
        "found_by": {"hand-written families": sum(origin(recs[r["id"]]) == "hand-written" for r in rows),
                     "llm-proposed families": sum(origin(recs[r["id"]]) == "llm" for r in rows)},
        "fixed": [r["id"] for r in rows if r["fixed"]],
        "still_failing": [{"id": r["id"], "family": r["family"], "outcome": r["outcome_now"], "why": known.get(r["id"])}
                          for r in rows if not r["fixed"]],
        "unexpected_failures": [r["id"] for r in rows if not r["fixed"] and not r["known_failing"]],
        "cases": rows,
        "changes": CHANGES,
        "search": {"runs": len(runs), "evaluations_all_runs": sum(r["evaluations"] for r in runs),
                   "last_run": {"families": len(fams),
                                "hand_written": sum(f["origin"] == "hand-written" for f in fams),
                                "llm_proposed": sum(f["origin"] != "hand-written" for f in fams),
                                "rejected_by_validator": len(search["rejected"]),
                                "families_that_fooled_the_relay": sum(1 for f in fams if f["fooling_points"]),
                                "evaluations": search["evaluations"], "seconds": search["seconds"],
                                "detector": search["detector"], "llm": search["llm"]}},
        "heldout_before_after": heldout,
        "heldout_midair_full_change": {k: v["change"] for k, v in full.items()},
        "heldout_meta": {"before": {k: before["meta"].get(k) for k in ("git", "label", "tuned_sha256_16", "scenarios")},
                         "after": {k: after["meta"].get(k) for k in ("git", "label", "tuned_sha256_16", "scenarios")}},
    }
    os.makedirs(EVID, exist_ok=True)
    with open(os.path.join(EVID, "report.json"), "w") as fh:
        json.dump(rep, fh, indent=1, sort_keys=True)
        fh.write("\n")
    lines = ["# Storm-maker report", "",
             "Generated by `python -m host.eval.storm_report` from the regression suite, the storm-maker's run logs "
             "and two held-out evaluations made with the same simulator and the same hashed held-out set.", "",
             f"Fooling cases found on dev: {rep['fooling_cases_found']} "
             f"({rep['found_by']['hand-written families']} from hand-written families, "
             f"{rep['found_by']['llm-proposed families']} from LLM-proposed families). "
             f"Fixed: {len(rep['fixed'])}. Still failing: {len(rep['still_failing'])}.", "",
             "| Case | Family | When found | Now | Why still failing |", "|---|---|---|---|---|"]
    for r in rows:
        lines.append(f"| {r['id']} | {r['family']} | {r['outcome_when_found']} | {r['outcome_now']} | "
                     f"{'' if r['fixed'] else known.get(r['id'], 'not explained')} |")
    lines += ["", "Held-out, MIDAIR with far-end nodes, before and after the fixes:", "",
              "| Feeder | Breaks | Dead before ground (before / after) | Missed (before / after) | "
              "False trips (before / after) |", "|---|---|---|---|---|"]
    for k, v in full.items():
        b, a = v["before"], v["after"]
        lines.append(f"| {k.split('/')[0]} | {a['breaks']} | {b['air']} / {a['air']} | {b['missed']} / {a['missed']} | "
                     f"{b['false_trips']} / {a['false_trips']} |")
    lines += ["", "Changes made in response:", ""] + [f"- {c['what']} ({c['where']}; {', '.join(c['cases'])})"
                                                      for c in CHANGES]
    with open(os.path.join(EVID, "REPORT.md"), "w") as fh:
        fh.write("\n".join(lines) + "\n")
    print("\n".join(lines))
    return 1 if rep["unexpected_failures"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
