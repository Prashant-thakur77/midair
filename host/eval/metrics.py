"""Score one replay against the scenario's ground truth.

Breaker model (stated in every report): trip decision, then 5 ms to the
breaker's trip coil (GOOSE or hardwired output), then 60 ms (3 cycles) for
the breaker to open and the arc to clear. The line is dead at
t_dead = t_decision + 0.065 s. Dead before ground iff t_dead < t_land.
Height at de-energisation uses free fall from the break (labelled so).
"""
from __future__ import annotations

from host.sim import scenario as scn

FS = 4000
G = 9.81
T_IO_S = 0.005
T_BREAKER_S = 0.060


def score(sc: dict, truth: dict, res: dict, mode: str) -> dict:
    exp = scn.expected(sc)
    trip = res["trip"]
    t_dec = trip["sample_decision"] / FS if trip["trip"] else None
    out = {"id": sc["id"], "feeder": sc["feeder"], "mode": mode, "expected": exp,
           "kind": sc["events"][0]["kind"], "trip": trip["trip"], "cause": trip["cause"],
           "t_decision": t_dec, "path": trip["path"], "margin": trip["margin"],
           "first_event": res["first_event"]["cause"] if res["n_events"] else None,
           "first_event_margin": res["first_event"]["margin"] if res["n_events"] else None,
           "n_events": res["n_events"]}
    if exp == "break":
        tb, tl = truth["t_break"], truth["t_land"]
        out.update({"t_break": tb, "t_land": tl, "covered": truth.get("covered"),
                    "span": truth.get("span"), "phase": truth.get("phase"), "height_m": truth.get("height_m"),
                    "load_scale": sc["load_scale"]})
        if t_dec is not None and t_dec < tb:
            out["outcome"] = "early_trip"
        elif t_dec is not None:
            t_dead = t_dec + T_IO_S + T_BREAKER_S
            out["decision_ms"] = (t_dec - tb) * 1000.0
            out["dead_ms"] = (t_dead - tb) * 1000.0
            if t_dead < tl:
                out["outcome"] = "air"
                fall = t_dead - tb
                out["height_at_dead_m"] = max(0.0, truth["height_m"] - 0.5 * G * fall * fall)
            else:
                out["outcome"] = "ground"
        else:
            out["outcome"] = "missed"
    elif exp == "oc":
        out["outcome"] = "oc_trip" if trip["trip"] else "oc_missed"
    else:
        out["outcome"] = "false_trip" if trip["trip"] else "ok"
    return out


def summarize(rows: list[dict]) -> dict:
    """Aggregate per (feeder, mode)."""
    groups: dict[tuple, list] = {}
    for r in rows:
        groups.setdefault((r["feeder"], r["mode"]), []).append(r)
    out = {}
    for (fd, mode), rs in sorted(groups.items()):
        brk = [r for r in rs if r["expected"] == "break"]
        non = [r for r in rs if r["expected"] == "none"]
        oc = [r for r in rs if r["expected"] == "oc"]
        dec = sorted(r["decision_ms"] for r in brk if r.get("outcome") == "air")

        def pctl(xs, q):
            if not xs:
                return None
            k = min(len(xs) - 1, max(0, int(round(q * (len(xs) - 1)))))
            return xs[k]
        s = {"breaks": len(brk),
             "air": sum(r["outcome"] == "air" for r in brk),
             "ground": sum(r["outcome"] == "ground" for r in brk),
             "missed": sum(r["outcome"] == "missed" for r in brk),
             "early_trip": sum(r["outcome"] == "early_trip" for r in brk),
             "nonbreak": len(non),
             "false_trips": sum(r["outcome"] == "false_trip" for r in non),
             "false_by_kind": {},
             "nonbreak_by_kind": {},
             "oc_events": len(oc), "oc_trips": sum(r["outcome"] == "oc_trip" for r in oc),
             "decision_ms_p50": pctl(dec, 0.5), "decision_ms_p99": pctl(dec, 0.99),
             "decision_ms_max": dec[-1] if dec else None,
             "covered_breaks": sum(1 for r in brk if r.get("covered")),
             "air_covered": sum(1 for r in brk if r.get("covered") and r["outcome"] == "air"),
             "air_uncovered": sum(1 for r in brk if not r.get("covered") and r["outcome"] == "air")}
        for r in non:
            s["nonbreak_by_kind"][r["kind"]] = s["nonbreak_by_kind"].get(r["kind"], 0) + 1
            if r["outcome"] == "false_trip":
                s["false_by_kind"][r["kind"]] = s["false_by_kind"].get(r["kind"], 0) + 1
        s["dead_before_ground_pct"] = 100.0 * s["air"] / s["breaks"] if s["breaks"] else None
        out[f"{fd}/{mode}"] = s
    return out
