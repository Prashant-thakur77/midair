"""Fill the narration's numbers from the claims registry, check every rule the wording leans on, write narration.json.

  python3 video/build_narration.py [--check]

narration.src.json holds the lines with {claim.key} placeholders ({key|n} and {key|d} split an "a/b" value).
Every number spoken or captioned in the film comes from here, so a re-run of the evidence cannot leave an old
number in the film: --check fails when narration.json is stale or a rule no longer holds.
Also writes film/public/figures.json: every claim the film's pictures read, with its value.
"""
from __future__ import annotations

import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, ROOT)

from tools.claims_registry import FAULTS, REGISTRY  # noqa: E402


# how the narrators say what the captions spell
SAY = [(r"\bQNX 8\.0\b", "Q N X eight point oh"), (r"\bQNX\b", "Q N X"), (r"\bMIDAIR's\b", "mid-air's"),
       (r"\bMIDAIR\b", "mid-air"), (r"\bsamplerd\b", "sampler D"), (r"\bfeederd\b", "feeder D"),
       (r"\blockoutd\b", "lockout D"), (r"\bPIN\b", "pin"), (r"\bAI\b", "A I"), (r"\bstorm-maker\b", "storm maker")]

# claims the pictures read (proof bars, counters, labels)
FIGURES = [
    "heldout.both.breaks", "heldout.both.full.air", "heldout.both.full.not_air", "heldout.both.single.air",
    "heldout.both.base_46bc.air", "heldout.both.base_51.air", "heldout.both.full.covered_breaks",
    "heldout.both.full.false_trips", "heldout.both.nonbreak",
    "heldout.ieee34.full.breaks", "heldout.ieee123.full.breaks",
    "heldout.ieee34.full.air", "heldout.ieee123.full.air", "heldout.ieee34.single.air", "heldout.ieee123.single.air",
    "heldout.ieee34.base_46bc.air", "heldout.ieee123.base_46bc.air", "heldout.ieee34.base_51.air",
    "heldout.ieee123.base_51.air", "heldout.ieee34.full.covered_breaks", "heldout.ieee123.full.covered_breaks",
    "storm.cases_found", "storm.fixed", "storm.still_failing", "storm.evaluations",
    "faults.per_fault", "faults.power_cut.isolated.lock_held", "faults.power_cut.monolith.lock_held",
    "demo.host.dead_before_ground", "soak.feeder_hours", "soak.false_trips", "lost.8f.sent", "lost.8f.lost",
    "lockout.checks", "pipeline.checks",
]


def value(key: str) -> str:
    if key not in REGISTRY:
        raise SystemExit(f"narration: unknown claim {key}")
    try:
        return REGISTRY[key](ROOT)
    except (OSError, KeyError):         # the evidence is not there (yet)
        return "?"


def part(v: str, which: str) -> str:
    if v == "?":
        return "?"
    if "/" not in v:
        raise SystemExit(f"narration: {v!r} is not an a/b value")
    a, b = v.split("/", 1)
    return a if which == "n" else b


def fill(text: str) -> str:
    def sub(m):
        key, _, which = m.group(1).partition("|")
        v = value(key)
        return part(v, which) if which else v
    return re.sub(r"\{([a-z0-9_.]+(?:\|[nd])?)\}", sub, text)


def number(v: str) -> float:
    return float(re.sub(r"[^0-9.]", "", v.split("/")[0]) or "nan")


def holds(rule) -> str | None:
    key, op, ref, why = rule
    v = value(key)
    if "?" in v:
        return f"{key} has no value yet ({why})"
    if op == "all":
        a, b = v.replace(" of ", "/").split("/")
        return None if a == b and int(b) > 0 else f"{key} = {v}: {why}"
    x = number(v)
    ok = {"==": x == ref, ">=": x >= ref, "<=": x <= ref, ">": x > ref}[op]
    return None if ok else f"{key} = {v}: {why}"


def spoken(caption: str) -> str:
    s = caption
    for pat, rep in SAY:
        s = re.sub(pat, rep, s)
    return s.replace(",000", " thousand")


def build() -> tuple[list[dict], dict, list[str]]:
    src = json.load(open(os.path.join(HERE, "narration.src.json")))
    problems = [p for p in (holds(r) for r in src["holds"]) if p]
    lines = []
    for ln in src["lines"]:
        cap = fill(ln["caption"])
        if "?" in re.sub(r"[A-Za-z]\?", "", cap):
            problems.append(f"{ln['id']}: a claim has no value yet: {cap}")
        out = {"scene": ln["scene"], "id": ln["id"], "voice": ln["voice"], "caption": cap, "spoken": spoken(cap)}
        for k in ("exaggeration", "cfg", "pauseBefore"):
            if k in ln:
                out[k] = ln[k]
        lines.append(out)
    figs = {k: value(k) for k in FIGURES}
    for f in FAULTS:
        for b in ("isolated", "monolith"):
            figs[f"faults.{f}.{b}.dead"] = value(f"faults.{f}.{b}.dead")
    figs.update(fall_figures())
    rep = json.load(open(os.path.join(ROOT, "evidence", "storm", "report.json")))
    figs["storm.found_by_ai"] = str(rep["found_by"].get("llm-proposed families", 0))
    return lines, figs, problems


def storm_cases() -> list[dict]:
    """The storm-maker's fooling cases as the film draws them (evidence/storm/report.json)."""
    rep = json.load(open(os.path.join(ROOT, "evidence", "storm", "report.json")))
    return [{"id": c["id"], "family": c["family"].replace("_", " "), "found": c["outcome_when_found"].replace("_", " "),
             "now": c["outcome_now"].replace("_", " "), "fixed": bool(c["fixed"])} for c in rep["cases"]]


def fall_figures() -> dict:
    """The fall clock of the recorded take, rounded as the HMI shows it: measured decision and breaker
    times from the relay, the landing time from the free-fall model, as the HMI's fall.ts computes them."""
    path = os.path.join(HERE, "film", "public", "captures", "hmi.marks.json")
    if not os.path.exists(path):
        return {}
    fall = json.load(open(path)).get("fall") or {}
    if fall.get("decision_ms") is None or fall.get("open_after_trip_ms") is None or not fall.get("height_m"):
        return {}
    land = (2 * fall["height_m"] / 9.81) ** 0.5 * 1000
    open_ms = fall["decision_ms"] + fall["open_after_trip_ms"]
    return {"fall.decision_ms": round(fall["decision_ms"], 1), "fall.open_ms": round(open_ms),
            "fall.land_ms": round(land), "fall.margin_ms": round(land - open_ms), "fall.height_m": fall["height_m"]}


def main() -> int:
    lines, figs, problems = build()
    out = os.path.join(HERE, "narration.json")
    fig_path = os.path.join(HERE, "film", "public", "figures.json")
    if "--check" in sys.argv:
        stale = []
        if json.load(open(out)) != lines:
            stale.append("narration.json is stale: run video/build_narration.py")
        if os.path.exists(fig_path) and json.load(open(fig_path)) != figs:
            stale.append("film/public/figures.json is stale: run video/build_narration.py")
        for p in problems + stale:
            print("narration:", p)
        return 1 if problems or stale else 0
    for p in problems:
        print("narration:", p)
    with open(out, "w") as fh:
        json.dump(lines, fh, indent=1)
        fh.write("\n")
    os.makedirs(os.path.dirname(fig_path), exist_ok=True)
    with open(fig_path, "w") as fh:
        json.dump(figs, fh, indent=1)
        fh.write("\n")
    with open(os.path.join(HERE, "film", "public", "storm.json"), "w") as fh:
        json.dump(storm_cases(), fh, indent=1)
        fh.write("\n")
    words = sum(len(re.findall(r"[A-Za-z0-9']+", ln["caption"])) for ln in lines)
    print(f"{len(lines)} lines, {words} words, written to {out}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
