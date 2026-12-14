// The words the HMI shows must match the C side's names and numbers.
import { describe, expect, it } from "vitest";
import mdTypes from "../../qnx/detect/md_types.h?raw";
import settingsC from "../../qnx/detect/settings.c?raw";
import lockCore from "../../qnx/lockoutd/lock_core.h?raw";
import type { Decision } from "./types";
import { causeText, decisionSentence, isBreak, lockCauseText, phaseList, phaseText, recordTime, tripLabel } from "./words";

const cNames = (src: string, table: string) => {
  const m = new RegExp(`${table}[^{]*\\{([^}]*)\\}`).exec(src);
  if (!m) throw new Error(`no ${table}`);
  return [...m[1].matchAll(/"([a-z0-9_]+)"/g)].map((x) => x[1]);
};

describe("names shared with the C side", () => {
  it("has words for every detector cause", () => {
    const names = cNames(settingsC, "cause_names");
    expect(names.length).toBe((mdTypes.match(/MD_CAUSE_[A-Z0-9_]+[,\s]/g) ?? []).filter((n) => !n.startsWith("MD_CAUSE_COUNT")).length);
    for (const n of names) expect(causeText(n)).not.toBe(n.replace(/_/g, " "));
  });
  it("maps lockoutd's numeric causes the same way lock_core.h does", () => {
    const names = cNames(settingsC, "cause_names");
    names.forEach((n, i) => expect(lockCauseText(i)).toBe(causeText(n)));
    const def = (name: string) => Number(new RegExp(`#define ${name} (\\d+)`).exec(lockCore)![1]);
    expect(lockCauseText(def("LK_CAUSE_BOOT_UNKNOWN"))).toMatch(/start-up/);
    expect(lockCauseText(def("LK_CAUSE_BLIND"))).toMatch(/blind/);
    expect(lockCauseText(def("LK_CAUSE_LINECHECK_FAIL"))).toMatch(/line check/);
  });
  it("has a phrase for every decision path bit", () => {
    const bits = cNames(settingsC, "path_names");
    const base: Decision = { trip: true, cause: "break_farend", phases: 1, sample_event: 0, sample_decision: 68,
      decision_ms: 17, margin: 0.3, path: [] };
    const plain = decisionSentence(base);
    for (const b of bits) {
      if (b === "farend_event") continue; // shown as the far-end tag, not a phrase
      expect(decisionSentence({ ...base, path: [b] }), b).not.toBe(plain);
    }
  });
});

describe("phases and causes", () => {
  it("reads phase masks", () => {
    expect(phaseList(0b101)).toEqual(["A", "C"]);
    expect(phaseText(0)).toBe("no phase");
    expect(phaseText(2)).toBe("phase B");
    expect(phaseText(7)).toBe("phases A, B and C");
  });
  it("knows which causes are breaks", () => {
    expect(isBreak("break_farend")).toBe(true);
    expect(isBreak("break_deadline")).toBe(true);
    expect(isBreak("oc51")).toBe(false);
  });
});

describe("decision sentence", () => {
  it("states the measured change and the far-end loss", () => {
    const d: Decision = { trip: true, cause: "break_farend", phases: 1, sample_event: 100, sample_decision: 168,
      decision_ms: 17, margin: 0.3, path: ["drop_a", "v_healthy", "farend_lost"] };
    expect(decisionSentence(d, { i_change: [-0.49, -0.01, -0.08], v_pu: [1, 1, 1], farend_lost_frac: 0.09 })).toBe(
      "Phase A current fell 49%, voltage stayed normal, the far end lost phase A (9% of its live phases). " +
        "Decided 17 ms after the event: broken conductor, confirmed by the far end.");
  });
  it("says no trip when there was none", () => {
    const d: Decision = { trip: false, cause: "none", phases: 0, sample_event: 0, sample_decision: 10,
      decision_ms: 2.5, margin: -1, path: [] };
    expect(decisionSentence(d)).toBe("No detail recorded. Decided 2.5 ms after the event: no trip.");
  });
});

describe("labeller advice", () => {
  const spans = [{ span: "670671", phase: "A" as const, lost_frac: 0.85 }];
  it("uses the newest label when it is a trip", () => {
    const fl = { feeder: 1, span_table: "x", labelled: true, tripped: true, likely_spans: spans };
    expect(tripLabel(fl)?.likely_spans).toEqual(spans);
  });
  it("falls back to the kept trip label after a later event", () => {
    const fl = { feeder: 1, span_table: "x", labelled: true, tripped: false, likely_spans: [],
      last_trip: { labelled: true, tripped: true, likely_spans: spans } };
    expect(tripLabel(fl)?.likely_spans).toEqual(spans);
  });
  it("gives no advice without a trip", () => {
    expect(tripLabel({ feeder: 1, span_table: null, labelled: true, tripped: false, last_trip: null })).toBeNull();
    expect(tripLabel(undefined)).toBeNull();
  });
});

describe("record times", () => {
  it("shows the UTC record name in local time (TZ is Asia/Kolkata in the test script)", () => {
    expect(recordTime("20261214T205937.836")).toBe("2026-12-15 02:29:37.836");
    expect(recordTime("20261214T205937")).toBe("2026-12-15 02:29:37.000");
    expect(recordTime("not a time")).toBe("not a time");
  });
});
