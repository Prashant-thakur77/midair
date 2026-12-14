// Every number the pictures show comes from public/figures.json, written by video/build_narration.py from the
// claims registry and the recorded take. Nothing is typed in here.
import figures from "../public/figures.json";

const F = figures as Record<string, string | number>;

/** The value as published ("1,920,000", "50/50", "1.234 s"). */
export const figText = (key: string): string => {
  if (!(key in F)) throw new Error(`figure ${key} missing: run video/build_narration.py`);
  return String(F[key]);
};

/** The first number in the value ("50/50" -> 50). A fallback only for the studio before the figures exist. */
export const fig = (key: string, fallback?: number): number => {
  if (!(key in F)) {
    if (fallback !== undefined) return fallback;
    throw new Error(`figure ${key} missing: run video/build_narration.py`);
  }
  const v = F[key];
  return typeof v === "number" ? v : Number(String(v).split("/")[0].replace(/[^0-9.]/g, ""));
};

/** "a/b" -> [a, b]. */
export const figPair = (key: string): [number, number] => {
  const [a, b] = figText(key).split("/");
  return [Number(a), Number(b)];
};

/** "{heldout.both.breaks} breaks" -> "481 breaks". */
export const fillFigs = (s: string): string => s.replace(/\{([a-z0-9_.]+)\}/g, (_, k) => figText(k));
