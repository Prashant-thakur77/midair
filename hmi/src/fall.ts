// The fall clock's arithmetic. The landing time is a model (free fall from
// the conductor height); the decision and breaker times are measured.
export const G = 9.81;

export function fallTimeMs(heightM: number): number {
  return Math.sqrt((2 * heightM) / G) * 1000;
}

export function heightAt(heightM: number, tMs: number): number {
  const t = tMs / 1000;
  return Math.max(0, heightM - 0.5 * G * t * t);
}

export interface FallTimeline {
  decisionMs: number;
  openMs: number | null; // breaker open = current zero, after the event
  landMs: number;
  marginMs: number | null; // land - open: positive = dead before it lands
  heightAtDeadM: number | null;
}

export function timeline(decisionMs: number, openAfterTripMs: number | null, heightM: number): FallTimeline {
  const landMs = fallTimeMs(heightM);
  const openMs = openAfterTripMs == null ? null : decisionMs + openAfterTripMs;
  return {
    decisionMs,
    openMs,
    landMs,
    marginMs: openMs == null ? null : landMs - openMs,
    heightAtDeadM: openMs == null ? null : heightAt(heightM, openMs),
  };
}
