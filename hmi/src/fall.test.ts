import { describe, expect, it } from "vitest";
import { G, fallTimeMs, heightAt, timeline } from "./fall";

describe("fall model", () => {
  it("free fall time follows t = sqrt(2h/g)", () => {
    expect(fallTimeMs(8.46)).toBeCloseTo(Math.sqrt((2 * 8.46) / G) * 1000, 9);
    expect(fallTimeMs(0)).toBe(0);
  });
  it("height is the start height at t=0 and ground at and after landing", () => {
    expect(heightAt(9, 0)).toBe(9);
    expect(heightAt(9, fallTimeMs(9))).toBeCloseTo(0, 9);
    expect(heightAt(9, fallTimeMs(9) + 500)).toBe(0);
  });
  it("adds the breaker time to the decision and measures the margin to landing", () => {
    const tl = timeline(17, 123, 8.46);
    expect(tl.openMs).toBe(140);
    expect(tl.marginMs).toBeCloseTo(fallTimeMs(8.46) - 140, 9);
    expect(tl.heightAtDeadM).toBeCloseTo(8.46 - 0.5 * G * 0.14 * 0.14, 9);
  });
  it("has no margin until the breaker reports open", () => {
    const tl = timeline(17, null, 8.46);
    expect(tl.openMs).toBeNull();
    expect(tl.marginMs).toBeNull();
    expect(tl.heightAtDeadM).toBeNull();
  });
  it("a breaker slower than the fall gives a negative margin", () => {
    expect(timeline(17, 2000, 5).marginMs!).toBeLessThan(0);
  });
});
