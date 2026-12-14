"""Run one scenario through the relay and say how close it came to a wrong decision.

The relay is the detection library itself (host/mdetect.py, the same object
code feederd runs) in MIDAIR full mode with the dev-tuned settings. The
outcome comes from host/eval/metrics.py, so "fooled" here means exactly what
the evaluation counts as wrong:

  break expected: early_trip, missed, or tripped too late to be dead before ground
  none expected:  any trip (false_trip)

The decision margin m is positive when the relay is right and negative when it
is fooled; the optimiser minimises it. For a break the relay got right, m falls
as the time to spare before landing shrinks and as the trip verdict's own margin
falls. For a non-break event it falls as the nearest no-trip verdict approaches
the trip threshold.
"""
from __future__ import annotations

from host import mdetect
from host.eval import metrics
from host.eval.settings import settings_for
from host.sim import render

MODE = "full"
WRONG = {"early_trip", "missed", "ground", "false_trip", "oc_missed"}


def _clip(x: float, lo: float, hi: float) -> float:
    return lo if x < lo else hi if x > hi else x


def margin(row: dict, res: dict) -> float:
    if row["outcome"] in WRONG:
        return -1.0
    if row["expected"] == "break":
        slack_s = row["t_land"] - row["t_break"] - row["dead_ms"] / 1000.0
        tm = _clip(res["trip"]["margin"], -1.0, 1.0)
        return 0.05 + 0.5 * _clip(slack_s, 0.0, 1.0) + 0.45 * (tm + 1.0) / 2.0
    if row["expected"] == "oc":
        return 1.0
    near = res["closest"]["margin"] if res.get("closest") else -1.0
    return 0.05 + 0.95 * _clip(-near, 0.0, 1.0)


def judge(sc: dict, tuned: dict | None = None, extra: dict | None = None) -> dict:
    """Render sc, replay it and score it. Raises ScenarioError for an invalid scenario."""
    scv, out = render.run(sc)
    s = settings_for(scv["feeder"], MODE, tuned, extra)
    res = mdetect.replay(s, out["samples"], out["vpres"], out["farend_phases"], out["farend_vthr"])
    row = metrics.score(scv, out["truth"], res, MODE)
    return {"scenario": scv, "outcome": row["outcome"], "fooled": row["outcome"] in WRONG,
            "margin": margin(row, res), "row": row, "trip": res["trip"], "closest": res.get("closest"),
            "covered": out["truth"].get("covered")}


def judge_safe(sc: dict) -> dict:
    """judge() for worker processes: an invalid point (outside the scenario
    language, or a circuit whose power flow has no solution) scores as not fooled."""
    from host.sim.scenario import ScenarioError
    try:
        return judge(sc)
    except (ScenarioError, RuntimeError) as e:
        return {"scenario": sc, "outcome": "invalid", "fooled": False, "margin": 2.0, "error": str(e)}
