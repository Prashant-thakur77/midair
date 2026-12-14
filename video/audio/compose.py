#!/usr/bin/env python3
"""The film's music bed and its extra sound cues, both made from the film's own timing.

  python audio/compose.py            -> audio/music/bed.wav, audio/sfx_cues.json

The music is composed here in numpy (nothing licensed): a low pad in D minor (i-VI-III-VII), a reversed swell cut
dead on the first freeze, a soft pluck once the product is on screen, a bass pulse under the hood, a riser into the
recap with the only percussion of the film, and a long swell on the close. Section times are read from film.json,
so a re-timed voice moves the music with it.

The cue list starts from tools/cues_from_film.py (transitions, end card) and adds what that script cannot see:
the clock tick that slows to a stop at each freeze, the HMI clicks and the refusal, the packets, the crash, the
landing.
"""
import json, os, subprocess, sys
import numpy as np
import soundfile as sf
from scipy.signal import butter, sosfilt

HERE = os.path.dirname(os.path.abspath(__file__))
VIDEO = os.path.dirname(HERE)
SR = 48000
BPM = 96
BEAT = 60 / BPM
rng = np.random.default_rng(11)


def scenes():
    film = json.load(open(os.path.join(VIDEO, "film", "film.json")))
    out, t = {}, 0.0
    for s in film["scenes"]:
        out[s["id"]] = (t, s)
        t += s["duration"]
    return out, t


def hz(midi):
    return 440.0 * 2 ** ((midi - 69) / 12)


# D minor i-VI-III-VII: Dm, Bb, F, C (MIDI roots around D3)
CHORDS = [(50, [0, 3, 7]), (46, [0, 4, 7]), (53, [0, 4, 7]), (48, [0, 4, 7])]


def lp(x, fc, order=2):
    return sosfilt(butter(order, fc, "low", fs=SR, output="sos"), x)


def hp(x, fc, order=2):
    return sosfilt(butter(order, fc, "high", fs=SR, output="sos"), x)


def saw(f, n, detune=0.0):
    t = np.arange(n) / SR
    ph = (f * (1 + detune)) * t + rng.random()
    return 2 * (ph % 1.0) - 1


def keyframes(n, pts):
    """Gain curve from [(seconds, gain), ...], linear between points."""
    t = np.arange(n) / SR
    xs, ys = zip(*pts)
    return np.interp(t, xs, ys)


def pad(total):
    n = int(total * SR)
    out = np.zeros(n)
    seg = 2 * (4 * BEAT)  # two bars per chord
    k = 0
    t0 = 0.0
    while t0 < total + seg:
        root, iv = CHORDS[k % 4]
        a, b = int(max(0, t0 - 0.6) * SR), int(min(total, t0 + seg + 0.9) * SR)
        if a < n and b > a:
            m = b - a
            v = np.zeros(m)
            for semi in iv + [12]:
                f = hz(root + semi)
                for d in (-0.004, 0.0, 0.005):
                    v += saw(f, m, d)
            v = lp(v, 900)
            e = np.ones(m)
            fa, fr = int(0.9 * SR), int(1.2 * SR)
            e[:fa] = np.linspace(0, 1, min(fa, m))[: min(fa, m)]
            e[-fr:] *= np.linspace(1, 0, min(fr, m))
            out[a:b] += v * e
        t0 += seg
        k += 1
    sub = np.zeros(n)
    t = np.arange(n) / SR
    for i in range(int(total / seg) + 2):
        root = CHORDS[i % 4][0] - 12
        a, b = int(i * seg * SR), int(min(total, (i + 1) * seg) * SR)
        if a < n:
            sub[a:b] = np.sin(2 * np.pi * hz(root) * t[a:b])
    return out / 12 + 0.25 * lp(sub, 200)


def pluck_line(total):
    n = int(total * SR)
    out = np.zeros(n)
    step = BEAT / 2
    pattern = [0, 7, 12, 3, 7, 12, 15, 12]
    i = 0
    t0 = 0.0
    seg = 8 * BEAT
    while t0 < total:
        ci = int(t0 // seg) % 4
        root, iv = CHORDS[ci]
        semi = pattern[i % 8] if ci == 0 else [iv[0], iv[2], 12, iv[1], iv[2], 12, 12 + iv[1], 12][i % 8]
        f = hz(root + 12 + semi)
        m = int(0.45 * SR)
        a = int(t0 * SR)
        if a + m < n:
            tt = np.arange(m) / SR
            v = (np.sin(2 * np.pi * f * tt) + 0.25 * np.sin(4 * np.pi * f * tt)) * np.exp(-tt * 9)
            out[a:a + m] += v
        t0 += step
        i += 1
    d = int(3 * BEAT / 4 * SR)  # dotted echo
    echo = np.zeros(n)
    echo[d:] = out[:-d] * 0.35
    echo[2 * d:] += out[:-2 * d] * 0.12
    return lp(out + echo, 3500)


def bass_pulse(total):
    n = int(total * SR)
    out = np.zeros(n)
    step = BEAT / 2
    seg = 8 * BEAT
    m = int(0.22 * SR)
    tt = np.arange(m) / SR
    t0 = 0.0
    while t0 < total:
        root = CHORDS[int(t0 // seg) % 4][0] - 12
        a = int(t0 * SR)
        if a + m < n:
            f = hz(root)
            out[a:a + m] += (np.sin(2 * np.pi * f * tt) + 0.3 * saw(f, m)) * np.exp(-tt * 14)
        t0 += step
    return lp(out, 500)


def drums(total, start, end):
    n = int(total * SR)
    out = np.zeros(n)
    km = int(0.38 * SR)
    tt = np.arange(km) / SR
    f = 45 + 85 * np.exp(-tt * 28)
    kick = np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-tt * 9)
    hm = int(0.05 * SR)
    hat = hp(rng.standard_normal(hm), 7000) * np.exp(-np.arange(hm) / SR * 70)
    t0 = start
    while t0 < end:
        a = int(t0 * SR)
        if a + km < n:
            out[a:a + km] += kick
        h = int((t0 + BEAT / 2) * SR)
        if h + hm < n:
            out[h:h + hm] += 0.35 * hat
        t0 += BEAT
    return out


def riser(total, end, dur):
    n = int(total * SR)
    out = np.zeros(n)
    m = int(dur * SR)
    a = int((end - dur) * SR)
    tt = np.arange(m) / SR
    noise = rng.standard_normal(m)
    chunks = np.array_split(np.arange(m), 40)
    v = np.zeros(m)
    for j, idx in enumerate(chunks):
        fc = 300 + 5000 * (j / 40) ** 2
        v[idx] = lp(noise, fc)[idx]
    tone = np.sin(2 * np.pi * np.cumsum(220 + 660 * (tt / dur) ** 2) / SR)
    e = (tt / dur) ** 2.2
    out[a:a + m] = (0.6 * v + 0.25 * tone) * e
    return out


def reverse_swell(total, end, dur):
    """The freeze: a swell that grows and is cut dead on the frozen frame."""
    n = int(total * SR)
    out = np.zeros(n)
    m = int(dur * SR)
    a = max(0, int((end - dur) * SR))
    m = int(end * SR) - a
    v = np.zeros(m)
    for semi in (0, 3, 7, 12, 15):
        v += saw(hz(62 + semi), m, 0.003)
    v = lp(v, 2500)
    tt = np.arange(m) / SR
    out[a:a + m] = v * (tt / (m / SR)) ** 3
    return out / 5


def norm(x, peak):
    return x / (np.max(np.abs(x)) + 1e-9) * peak


def main():
    sc, total = scenes()
    T = lambda sid, at=0.0: sc[sid][0] + at
    n = int(total * SR)

    freeze1 = T("S1", 1.6)
    hmi_on = T("S1b")
    hood = T("S9")
    storm = T("S12")
    recap = T("S13")
    land = T("S14")
    end = T("S15")

    p = norm(pad(total), 1.0) * keyframes(n, [
        (0, 0.0), (0.8, 0.55), (freeze1, 0.55), (freeze1 + 0.05, 0.3), (hmi_on, 0.45), (T("S5"), 0.5),
        (hood, 0.55), (storm, 0.6), (recap, 0.75), (land, 0.5), (end, 0.85), (total - 0.2, 0.0), (total, 0.0)])
    pl = norm(pluck_line(total), 1.0) * keyframes(n, [
        (0, 0), (T("S5"), 0), (T("S5", 1.5), 0.32), (T("S6"), 0.2), (T("S6b"), 0.32), (hood, 0.3),
        (recap, 0.42), (land, 0.0), (end, 0.0), (total, 0)])
    bp = norm(bass_pulse(total), 1.0) * keyframes(n, [
        (0, 0), (hood, 0), (T("S9", 6.8), 0.35), (storm, 0.45), (recap, 0.6), (land, 0.0), (total, 0)])
    dr = norm(drums(total, recap, land - BEAT), 1.0) * keyframes(n, [
        (0, 0), (recap, 0.6), (land - 1.0, 0.6), (land, 0), (total, 0)])
    rs = norm(riser(total, recap, 4.5), 0.5)
    sw = norm(reverse_swell(total, freeze1, 1.6), 0.6)
    sw2 = norm(reverse_swell(total, end, 2.6), 0.35)

    mono = p + pl + bp + dr + rs + sw + sw2
    left = mono + 0.08 * np.roll(pl, int(0.011 * SR))
    right = mono + 0.08 * np.roll(pl, int(0.017 * SR))
    st = np.stack([left, right], axis=1)
    st = norm(st, 0.89)
    os.makedirs(os.path.join(HERE, "music"), exist_ok=True)
    sf.write(os.path.join(HERE, "music", "bed.wav"), st.astype(np.float32), SR)

    # cues: the derived ones (transitions softer) plus this film's own
    base = os.path.join(HERE, "sfx_cues.base.json")
    subprocess.run([sys.executable, os.path.join(VIDEO, "tools", "cues_from_film.py"), os.path.join(VIDEO, "film", "film.json"),
                    "--out", base], check=True, capture_output=True)
    cues = [dict(c, db=c["db"] - 4) if c["sfx"] == "whoosh" else c for c in json.load(open(base))["cues"]]

    def ticks(start, stop, first, last):
        t, k, out = start, 0, []
        while t < stop - 0.05:
            out.append({"t": round(t, 3), "sfx": "tick", "db": -16})
            frac = (t - start) / max(stop - start, 1e-6)
            t += first + (last - first) * frac
            k += 1
        return out

    cues += ticks(0.15, freeze1, 0.22, 0.55)                       # the clock slows to the freeze
    cues.append({"t": round(freeze1, 3), "sfx": "flash", "db": -12})
    s6, s6s = sc["S6"]
    resume = s6 + s6s["clock"][1][0]
    cues += ticks(resume, s6 + s6s["duration"] - 0.4, 0.5, 0.22)   # the clock restarts
    cues.append({"t": round(s6 + 1.0 + 0.3, 3), "sfx": "hit", "db": -14})  # breaker open, line dead

    marks = json.load(open(os.path.join(VIDEO, "film", "public", "captures", "hmi.marks.json")))
    events = json.load(open(os.path.join(VIDEO, "film", "public", "captures", "hmi.events.json")))
    for sid in ("S5", "S7"):
        st0, s = sc[sid]
        a, rate = s.get("trimBefore", 0), s.get("playbackRate", 1.0)
        for e in events:
            if e["type"] != "click":
                continue
            t = st0 + (e["t"] - a) / rate
            if st0 + 0.2 < t < st0 + s["duration"] - 0.2:
                cues.append({"t": round(t, 3), "sfx": "click", "db": -16})
    s7, s7s = sc["S7"]
    cues.append({"t": round(s7 + s7s["callouts"][0]["at"], 3), "sfx": "ping", "db": -13})  # the refusal
    s5, s5s = sc["S5"]
    cues.append({"t": round(s5 + s5s["callouts"][0]["at"], 3), "sfx": "ping", "db": -15})

    for sid in ("S9", "S10"):
        st0, s = sc[sid]
        for pk in s.get("packets", []):
            cues.append({"t": round(st0 + pk, 3), "sfx": "tick", "db": -14})
        if s.get("policyAt") is not None:
            cues.append({"t": round(st0 + s["policyAt"], 3), "sfx": "chime", "db": -17})
        if s.get("crash"):
            cues.append({"t": round(st0 + s["crash"]["at"], 3), "sfx": "hit", "db": -11})
            cues.append({"t": round(st0 + s["crash"]["back"], 3), "sfx": "chime", "db": -16})
    st0, s = sc["S12"]
    cues.append({"t": round(st0 + s["verdictAt"], 3), "sfx": "shimmer", "db": -15})
    s14, s14s = sc["S14"]
    k = s14s["clock"]
    cues += ticks(s14 + k[1][0], s14 + k[2][0] - 0.1, 0.3, 0.16)
    cues.append({"t": round(s14 + k[2][0], 3), "sfx": "hit", "db": -9})  # the wire lands on a dead line

    cues.sort(key=lambda c: c["t"])
    json.dump({"duration": round(total, 3), "cues": cues}, open(os.path.join(HERE, "sfx_cues.json"), "w"), indent=1)
    os.remove(base)
    print(f"bed.wav {total:.2f}s, {len(cues)} cues")


if __name__ == "__main__":
    main()
