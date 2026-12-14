"""LLM proposer: asks a language model for families of hard scenarios.

The model only writes families (data). Every family it returns goes through
the physics validator; rejected ones are logged with the reason and never run.
The model never sees or influences a trip decision: the relay code decides.

Backends:
  claude  Claude Code headless: claude -p --output-format json
  api     the Anthropic API through the official SDK (pip install anthropic;
          credentials from ANTHROPIC_API_KEY or an `ant auth login` profile)
  none    no model: the hand-written families only

Every prompt and raw answer is kept in host/storm/proposals/ so a run can be
audited and repeated without calling the model again.
"""
from __future__ import annotations

import hashlib
import json
import os
import re
import subprocess

from host.sim import scenario as scn

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PROP_DIR = os.path.join(ROOT, "host", "storm", "proposals")
API_MODEL = "claude-opus-5-5"


def feeder_brief(f) -> str:
    lines = [f"Feeder {f.name}: relay at the substation on line {f.relay_line}, nominal {f.v_ln_nom:.0f} V phase-to-neutral, "
             f"total load {f.total_load_kw():.0f} kW at load_scale 1.0."]
    lines.append("Spans (name: from bus -> to bus, phases; 'covered' means a far-end node downstream sees a break there):")
    for s in f.spans:
        cov = [p for p in s.phases if f.covered(s, p)]
        lines.append(f"  {s.name}: {s.bus1} -> {s.bus2}, phases {sorted(s.phases)}, covered phases {sorted(cov)}")
    lines.append("Far-end voltage nodes (bus, phases): " +
                 ", ".join(f"{fe.bus} {list(fe.phases)}" for fe in f.farends))
    lines.append("Buses in the protected zone with their phases: " +
                 ", ".join(f"{b} {f.bus_phases(b)}" for b in sorted(f.zone) if f.bus_phases(b)))
    lines.append("Loads (bus, phases, kW): " + ", ".join(f"{ld['bus']} {ld['phases']} {ld['kw']:.0f}" for ld in f.loads))
    return "\n".join(lines)


SCHEMA = """A family is a JSON object:
{
 "name": "snake_case_name",
 "reason": "one or two sentences: the physical reason this could fool a broken-conductor relay",
 "expect": "break" or "none"   (break: a correct relay trips before the wire lands; none: it must not trip),
 "base": {"feeder": "<feeder>", "seed": <int>, "duration_s": <s>, "load_scale": <x>, "f_hz": <Hz>, "events": [ ... ]},
 "params": [ {"at": "<path>", "lo": <x>, "hi": <x>, "log": true|false, "int": false, "after": <event index, only for times>} ]
}
Event kinds and fields:
  break:       t, span, phase (1..3, on the span), height_m, surface (one of SURFACES)  - at most one per scenario
  load_step:   t, bus, phases (list), kw_frac (fraction of feeder load), pf, on (true/false)
  motor_start: t, bus, phases, hp, lr_mult, accel_s, pf_lr
  cap_switch:  t, bus, phases, kvar, on
  der_trip:    t, bus, phases, kw_frac
  fuse_blow:   t, span, phase, r_ohm, clear_cycles
  cold_load:   t, span, mult, decay_s
Physical ranges (every value and every parameter range must stay inside):
RANGES
SURFACES: SURF
Parameter paths: "load_scale", "f_hz", "duration_s", or "events.<i>.<field>" for a numeric field of event i.
A time parameter with "after": j gives event i's time as an offset (seconds, within +-5) from event j's time.
Rules: event times >= 0.25 s and <= duration_s - 0.2; a break's record must run at least 1 s past the moment
the wire lands (fall time sqrt(2 h / 9.81)); only covered span phases for breaks; buses must be in the zone and
have the phases named; do not use fault_main; 1 to 8 parameters."""


def build_prompt(feeder, existing: list[dict], n: int) -> str:
    rng = "\n".join(f"  {k}: {v[0]} .. {v[1] if v[1] is not None else '(duration - 0.2)'}" for k, v in scn.RANGES.items())
    schema = SCHEMA.replace("RANGES", rng).replace("SURF", ", ".join(scn.SURFACES)).replace("<feeder>", feeder.name)
    names = ", ".join(sorted(f["name"] for f in existing)) or "(none)"
    return (
        "You are helping test a protection relay for overhead distribution feeders. The relay must trip a broken, "
        "falling conductor before it reaches the ground (within about 1 s) using the station currents and voltages "
        "plus small far-end voltage nodes that report whether each phase is present, and it must never trip for "
        "normal switching, load changes, motor starts, capacitor switching, inverter trips, cold-load pickup or a "
        "fault that a downstream fuse clears.\n\n"
        f"Propose {n} new FAMILIES of hard scenarios for the feeder below, each built around a distinct physical "
        "mechanism that could make the relay either miss or delay a break, or trip when nothing broke. An optimiser "
        "will search each family's parameters, so give ranges wide enough to explore. Prefer mechanisms not already "
        f"covered by these existing families: {names}.\n\n"
        + feeder_brief(feeder) + "\n\n" + schema +
        "\n\nAnswer with only a JSON array of the families, no other text."
    )


def extract_json(text: str):
    m = re.search(r"```(?:json)?\s*(\[.*?\])\s*```", text, re.S)
    if m:
        return json.loads(m.group(1))
    i, j = text.find("["), text.rfind("]")
    if i < 0 or j <= i:
        raise ValueError("no JSON array in the answer")
    return json.loads(text[i:j + 1])


def call_claude(prompt: str, timeout_s: int = 900) -> str:
    import tempfile
    with tempfile.TemporaryDirectory() as empty:     # no project files in reach: the prompt is all it gets
        r = subprocess.run(["claude", "-p", "--output-format", "json"], input=prompt, capture_output=True,
                           text=True, timeout=timeout_s, cwd=empty)
    if r.returncode != 0:
        raise RuntimeError(f"claude exited {r.returncode}: {r.stderr.strip()[:300]}")
    env = json.loads(r.stdout)
    if env.get("is_error"):
        raise RuntimeError(f"claude: {env.get('result')}")
    return env["result"]


def call_api(prompt: str) -> str:
    try:
        import anthropic
    except ImportError as e:
        raise RuntimeError("the api backend needs the SDK: pip install anthropic") from e
    client = anthropic.Anthropic()
    with client.beta.messages.stream(
        model=API_MODEL, max_tokens=64000,
        output_config={"effort": "high"},
        betas=["server-side-fallback-2026-07-01"], fallbacks="default",
        messages=[{"role": "user", "content": prompt}],
    ) as stream:
        msg = stream.get_final_message()
    if msg.stop_reason == "refusal":
        raise RuntimeError("the model declined the request")
    return "".join(b.text for b in msg.content if b.type == "text")


def propose(feeder, existing: list[dict], n: int = 6, backend: str = "claude") -> tuple[str, list]:
    """Ask the model; returns (path of the saved proposal file, raw families)."""
    prompt = build_prompt(feeder, existing, n)
    key = hashlib.sha256((backend + prompt).encode()).hexdigest()[:12]
    os.makedirs(PROP_DIR, exist_ok=True)
    path = os.path.join(PROP_DIR, f"{backend}-{key}.json")
    if os.path.exists(path):
        with open(path, encoding="utf-8") as fh:
            rec = json.load(fh)
        return path, rec["families"]
    if backend == "claude":
        text = call_claude(prompt)
    elif backend == "api":
        text = call_api(prompt)
    else:
        raise ValueError(f"unknown backend {backend}")
    fams = extract_json(text)
    rec = {"backend": backend, "model": API_MODEL if backend == "api" else "claude-code-default",
           "prompt": prompt, "answer": text, "families": fams}
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(rec, fh, indent=1)
        fh.write("\n")
    return path, fams
