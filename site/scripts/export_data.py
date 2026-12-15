#!/usr/bin/env python3
"""Copy the parts of evidence/ the site draws (timelines, cases, checks, maps) into site/src/data/site.json.

Only published evidence outputs are read; nothing is computed or typed here.
Usage: python3 site/scripts/export_data.py
"""
import json
import os
import re

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
EV = os.path.join(ROOT, "evidence")


def load(p):
    with open(os.path.join(EV, p), encoding="utf-8") as f:
        return json.load(f)


def coverage_map(name):
    kind = {"#2bd9a0": "air", "#ffb020": "some", "#ff4d6d": "blind", "#3a4250": "untested", "#56606e": "untested"}
    svg = open(os.path.join(EV, "coverage", f"{name}.svg"), encoding="utf-8").read()
    lines, nodes = [], []
    for m in re.finditer(r'<line x1="([\d.]+)" y1="([\d.]+)" x2="([\d.]+)" y2="([\d.]+)" stroke="(#[0-9a-f]+)"', svg):
        x1, y1, x2, y2, c = m.groups()
        lines.append([float(x1), float(y1), float(x2), float(y2), kind.get(c, "untested")])
    for m in re.finditer(r'<circle cx="([\d.]+)" cy="([\d.]+)" r="9"', svg):
        nodes.append([float(m.group(1)), float(m.group(2))])
    sub = re.search(r'<rect x="([\d.]+)" y="([\d.]+)" width="16" height="16"', svg)
    return {"lines": lines, "nodes": nodes, "station": [float(sub.group(1)) + 8, float(sub.group(2)) + 8] if sub else None}


def priorities():
    """Process priorities and cores, read from the source the processes are built with."""
    txt = open(os.path.join(ROOT, "qnx", "common", "rt.h"), encoding="utf-8").read()
    prio = {m.group(1).lower(): int(m.group(2)) for m in re.finditer(r"#define RT_PRIO_([A-Z]+) (\d+)", txt)}
    prot = {"lockoutd", "samplerd", "feederd", "edged"}
    return [{"name": k, "prio": v, "cores": "1-3" if k in prot else "0"} for k, v in sorted(prio.items(), key=lambda kv: -kv[1])]


def where_qnx():
    """The QNX API map, read from docs/WHERE_QNX.md (itself written by tools/where_qnx.py from the source)."""
    txt = open(os.path.join(ROOT, "docs", "WHERE_QNX.md"), encoding="utf-8").read()
    groups, cur = [], None
    for line in txt.splitlines():
        if line.startswith("## "):
            cur = {"group": line[3:].strip(), "rows": []}
            groups.append(cur)
        elif cur is not None and line.startswith("| `"):
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cells) >= 3:
                where = [re.sub(r"`", "", w).strip() for w in cells[2].split("<br>")]
                cur["rows"].append({"api": cells[0].strip("`"), "for": cells[1], "where": where})
    return [g for g in groups if g["rows"]]


def hmi_images():
    """Control-room captures from the host build, resized for the web (evidence/hmi/*.png)."""
    from PIL import Image
    out_dir = os.path.join(ROOT, "site", "public", "hmi")
    os.makedirs(out_dir, exist_ok=True)
    names = []
    for f in sorted(os.listdir(os.path.join(EV, "hmi"))):
        if not f.endswith(".png"):
            continue
        im = Image.open(os.path.join(EV, "hmi", f)).convert("RGB")
        w = 1280 if im.width > im.height else 640
        im = im.resize((w, round(im.height * w / im.width)), Image.LANCZOS)
        name = f[:-4] + ".webp"
        im.save(os.path.join(out_dir, name), "WEBP", quality=82, method=6)
        names.append({"name": name, "w": im.width, "h": im.height})
    return names


def hdr(rel, name):
    """An integer #define from a C header, so a limit on the site is the one the code builds with."""
    return int(re.search(r"#define %s\s+(\d+)" % name, open(os.path.join(ROOT, rel)).read()).group(1))


def md_tables(rel):
    """Every markdown table in a doc, as rows of {header: cell}, with the ## heading it sits under."""
    rows, head, group = [], None, ""
    with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if line.startswith("## "):
                group, head = line[3:].strip(), None
                continue
            if not line.startswith("|"):
                head = None
                continue
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if head is None:
                head = [c.lower() for c in cells]
            elif set("".join(cells)) <= set("-: "):
                continue
            else:
                rows.append({"group": group, **dict(zip(head, cells))})
    return rows


def storm_origin(case_id):
    """Who proposed the event family that found a case: the regression record keeps the proposal file it came from."""
    rec = json.load(open(os.path.join(ROOT, "host", "storm", "regressions", f"{case_id}.json")))
    return "model" if str(rec.get("found_by", "")).startswith("host/storm/proposals/") else "hand"


def main():
    demo = load("demo/host.json")
    storm = load("storm/report.json")
    lock = load("lockout/host_e2e.json")
    faults = load("faults/summary.json")
    out = {
        "demo": {"slots": demo["slots"], "platform": demo["platform"]},
        "storm": {"cases": [dict(c, origin=storm_origin(c["id"])) for c in storm["cases"]], "changes": storm.get("changes", [])},
        "lockout": {"checks": [{"check": c["check"], "pass": c["pass"]} for c in lock["checks"]], "passed": lock["passed"], "total": lock["total"]},
        "faults": {k: {side: {"dead": v[side]["dead_before_ground"], "trials": v[side]["trials"], "wrong_closes": v[side]["wrong_closes"]}
                       for side in ("isolated", "monolith") if side in v}
                   for k, v in faults["summary"].items()},
        "coverage": {n: coverage_map(n) for n in ("ieee34", "ieee123")},
        "processes": priorities(),
        "where_qnx": where_qnx(),
        "storm_heldout": storm.get("heldout_before_after", {}),
        "storm_search": {k: storm["search"][k] for k in ("evaluations_all_runs", "runs") if k in storm["search"]},
        "hmi": hmi_images(),
        "policy": (lambda p: {"checks": [{"check": c["check"], "pass": c["pass"]} for c in p["checks"]],
                              "passed": p["passed"], "total": p["total"]})(load("policy/static_check.json")),
        "requirements": md_tables("docs/REQUIREMENTS.md"),
        "hazards": md_tables("docs/HAZARDS.md"),
        "bom": [r for r in md_tables("hardware/BOM.md") if "item" in r],    # the parts table; printed parts live in hardware/cad
        "limits": {
            "farend_nodes_per_feeder": hdr("qnx/common/feconf.h", "FECONF_MAX_NODES"),
            "feeders": hdr("qnx/common/msgs.h", "MIDAIR_MAX_FEEDERS"),
            "sample_hz": hdr("qnx/detect/md_types.h", "MD_FS_HZ"),
        },
    }
    dst = os.path.join(ROOT, "site", "src", "data", "site.json")
    with open(dst, "w", encoding="utf-8") as f:
        json.dump(out, f, indent=1)
        f.write("\n")
    print("site data ->", os.path.relpath(dst, ROOT), {k: len(json.dumps(v)) for k, v in out.items()})


if __name__ == "__main__":
    main()
