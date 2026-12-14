"""Waveform synthesis at 4 kHz from solved circuit states.

Output per scenario (deterministic from the scenario seed):
  samples  int32 (n, 8): Ia Ib Ic In Va Vb Vc Vn in 9-2LE units (1 mA, 10 mV).
           In carries the ground-contact current and Vn the break flag: these
           are ground truth with "test" quality, never read by the relay.
  vpres    list of far-end VPRES messages (arrival time, node, present bits, RMS mV)
  truth    labels and exact event times

Physics included: harmonics, noise, CT/VT gain and phase error, off-nominal
frequency, inductive DC offset on switching, interruption at a current zero
after an arc for a broken conductor or an opening switch, capacitor inrush,
and a high-impedance arc (two-diode Emanuel model with cycle-to-cycle
randomness and build-up) once the conductor lands.
"""
from __future__ import annotations

import math

import numpy as np

FS = 4000
PRESENT_PU = 0.6           # far-end node: phase present above this RMS (per unit)
VPRES_PERIOD_S = 0.004
HALF_CYCLE = 40            # samples at 4 kHz, 50 Hz


def _zero_after(r_phasor: complex, w: float, t0: float) -> float:
    """First time >= t0 where Re{sqrt2 * r * e^{jwt}} crosses zero."""
    ang = math.atan2(r_phasor.imag, r_phasor.real)
    # zeros at w t + ang = pi/2 + k pi
    k = math.ceil((w * t0 + ang - math.pi / 2) / math.pi)
    return (math.pi / 2 + k * math.pi - ang) / w


def synthesize(sc: dict, solved: dict) -> dict:
    rng = np.random.default_rng(sc["seed"])
    dur = sc["duration_s"]
    n = int(round(dur * FS))
    t = np.arange(n) / FS
    f_hz = sc["f_hz"]
    w = 2 * math.pi * f_hz
    stages = solved["stages"]
    overlays = solved["overlays"]
    vnom = solved["v_ln_nom"]

    # ---- draw every random parameter in a fixed order ----
    tau_dc = rng.uniform(0.010, 0.060)
    ct_gain = 1 + rng.normal(0, 0.003, 3)
    ct_phase = np.deg2rad(rng.normal(0, 0.2, 3))
    vt_gain = 1 + rng.normal(0, 0.002, 3)
    vt_phase = np.deg2rad(rng.normal(0, 0.1, 3))
    h_i = {h: (rng.uniform(lo, hi, 3), rng.uniform(0, 2 * np.pi, 3))
           for h, lo, hi in ((3, 0.01, 0.05), (5, 0.01, 0.04), (7, 0.005, 0.02))}
    h_v = {h: (rng.uniform(lo, hi, 3), rng.uniform(0, 2 * np.pi, 3))
           for h, lo, hi in ((3, 0.002, 0.012), (5, 0.003, 0.015))}
    i_scale = max(1.0, float(np.max(np.abs(stages[0]["i_relay"]))))
    noise_i = 0.002 * i_scale + 0.05
    noise_v = 0.001 * vnom
    arc = {}
    for k, ov in enumerate(overlays):
        if ov["kind"] == "arc_break":
            arc[k] = {"ms": rng.uniform(1.0, 15.0), "b": rng.uniform(0.05, 0.5),
                      "f": rng.uniform(300, 1500, 3), "ph": rng.uniform(0, 2 * np.pi, 3), "tau": rng.uniform(0.002, 0.006)}
        elif ov["kind"] == "arc_switch":
            arc[k] = {"ms": rng.uniform(0.0, 8.0), "b": rng.uniform(0.0, 0.3),
                      "f": rng.uniform(300, 1500, 3), "ph": rng.uniform(0, 2 * np.pi, 3), "tau": rng.uniform(0.002, 0.006)}
        elif ov["kind"] == "cap_inrush":
            arc[k] = {"fr": rng.uniform(300, 900), "k": rng.uniform(2.0, 8.0), "tau": rng.uniform(0.002, 0.008),
                      "vk": rng.uniform(0.2, 0.8), "dt": rng.uniform(0, 0.02)}
        elif ov["kind"] == "hif":
            arc[k] = {"ap": rng.uniform(0.15, 0.4), "an": rng.uniform(0.15, 0.4), "build": rng.uniform(0.1, 1.0),
                      "flick": rng.uniform(0.0, 0.2), "jit": rng.uniform(0.05, 0.15)}
    node_off = rng.integers(0, HALF_CYCLE, len(solved["farends"]))
    node_lat = [rng.uniform(0.0002, 0.001, 10000) for _ in solved["farends"]]
    noise_seed = int(rng.integers(0, 2**31))

    # ---- phasor time series per channel ----
    nst = len(stages)
    idx = np.searchsorted([s["t"] for s in stages], t, side="right") - 1
    P_i = np.array([s["i_relay"] for s in stages])          # (nst, 3)
    P_v = np.array([s["v_relay"] for s in stages])
    nodes = solved["farends"]
    P_f = np.array([s["v_far"] for s in stages]).reshape(nst, len(nodes), 3) if nodes else None
    Pi = P_i[idx].copy()
    Pv = P_v[idx].copy()
    Pf = P_f[idx].copy() if nodes else None
    i_wave_extra = np.zeros((n, 3))
    truth = dict(solved["truth"])

    def ac(P):
        return np.real(math.sqrt(2) * P * np.exp(1j * w * t)[:, None] if P.ndim == 2 else
                       math.sqrt(2) * P * np.exp(1j * w * t)[:, None, None])

    # transitions
    for k in range(1, nst):
        s = stages[k]
        t0 = s["t"]
        i0 = int(math.ceil(t0 * FS))
        if i0 >= n:
            continue
        prev_i, new_i = P_i[k - 1], P_i[k]
        if s["transition"] in ("zero_cross", "zero_cross_all"):
            ov_k = [j for j, ov in enumerate(overlays) if ov["kind"] in ("arc_break", "arc_switch") and abs(ov["t"] - t0) < 1e-9]
            a = arc[ov_k[0]] if ov_k else {"ms": 0.0, "b": 0.0, "f": np.zeros(3), "ph": np.zeros(3), "tau": 0.003}
            phases = [s["phase"]] if s["transition"] == "zero_cross" else [1, 2, 3]
            t_ext_all = []
            for p in phases:
                r = prev_i[p - 1] - new_i[p - 1]
                if abs(r) < 1e-9:
                    continue
                t_ext = _zero_after(r, w, t0 + a["ms"] / 1000.0)
                t_ext_all.append(t_ext)
                j0, j1 = i0, min(n, int(math.ceil(t_ext * FS)))
                Pi[j0:j1, p - 1] = prev_i[p - 1]
                # arc: high-frequency burst while the gap arcs
                if j1 > j0 and a["b"] > 0:
                    tt = t[j0:j1] - t0
                    amp = a["b"] * math.sqrt(2) * abs(r)
                    burst = sum(np.sin(2 * np.pi * a["f"][m] * tt + a["ph"][m]) for m in range(3)) / 3.0
                    i_wave_extra[j0:j1, p - 1] += amp * burst * np.exp(-tt / a["tau"])
            t_ext = max(t_ext_all) if t_ext_all else t0
            if s["transition"] == "zero_cross" and truth.get("kind") == "break" and abs(truth.get("t_break", -1) - t0) < 1e-9:
                truth["t_interrupt"] = t_ext
            je = min(n, int(math.ceil(t_ext * FS)))
            # other phases and voltages change when the arc goes out
            Pv[i0:je] = P_v[k - 1]
            if nodes:
                Pf[i0:je] = P_f[k - 1]
            for p in range(1, 4):
                if p in phases:
                    continue
                Pi[i0:je, p - 1] = prev_i[p - 1]
                jump = np.real(math.sqrt(2) * (prev_i[p - 1] - new_i[p - 1]) * np.exp(1j * w * t_ext))
                if je < n:
                    i_wave_extra[je:, p - 1] += jump * np.exp(-(t[je:] - t_ext) / tau_dc)
        elif s["transition"] == "inductive":
            jump = np.real(math.sqrt(2) * (prev_i - new_i) * np.exp(1j * w * t0))
            i_wave_extra[i0:] += jump[None, :] * np.exp(-(t[i0:] - t0) / tau_dc)[:, None]
        elif s["transition"] == "ramp":
            j1 = min(n, int(math.ceil((t0 + max(s["ramp_s"], 1e-3)) * FS)))
            if k + 1 < nst:
                # a ramp stops where the next stage starts: a later event (a break
                # during a cold-load decay) is never painted over
                j1 = min(j1, int(math.ceil(stages[k + 1]["t"] * FS)))
            frac = np.clip((t[i0:j1] - t0) / max(s["ramp_s"], 1e-3), 0, 1)[:, None]
            Pi[i0:j1] = P_i[k - 1] + (P_i[k] - P_i[k - 1]) * frac
            Pv[i0:j1] = P_v[k - 1] + (P_v[k] - P_v[k - 1]) * frac
            if nodes:
                Pf[i0:j1] = P_f[k - 1] + (P_f[k] - P_f[k - 1]) * frac[:, :, None]

    # sensor errors
    Pi_m = Pi * (ct_gain * np.exp(1j * ct_phase))[None, :]
    Pv_m = Pv * (vt_gain * np.exp(1j * vt_phase))[None, :]
    i_w = ac(Pi_m) + i_wave_extra * ct_gain[None, :]
    v_w = ac(Pv_m)
    for h, (r, ph) in h_i.items():
        i_w += np.real(math.sqrt(2) * np.abs(Pi_m) * r[None, :] * np.exp(1j * (h * w * t[:, None] + ph[None, :])))
    for h, (r, ph) in h_v.items():
        v_w += np.real(math.sqrt(2) * np.abs(Pv_m) * r[None, :] * np.exp(1j * (h * w * t[:, None] + ph[None, :])))

    # overlays
    ground = np.zeros(n)
    for k, ov in enumerate(overlays):
        if ov["kind"] == "cap_inrush":
            a = arc[k]
            t0 = ov["t"]
            i0 = int(math.ceil(t0 * FS))
            if i0 >= n:
                continue
            tt = t[i0:] - t0
            icap = ov["kvar"] * 1000.0 / (3 * vnom) if ov["on"] else 0.1 * ov["kvar"] * 1000.0 / (3 * vnom)
            env = np.exp(-tt / a["tau"])
            for p in ov["phases"]:
                theta = w * t0 + np.angle(Pv[i0, p - 1]) - 2 * np.pi * (p - 1) / 3
                sv = abs(math.sin(theta))
                i_w[i0:, p - 1] += a["k"] * math.sqrt(2) * icap * sv * env * np.sin(2 * np.pi * a["fr"] * tt)
                v_w[i0:, p - 1] -= a["vk"] * math.sqrt(2) * abs(Pv[i0, p - 1]) * sv * env * np.cos(2 * np.pi * a["fr"] * tt) * (1 if ov["on"] else 0.2)
        elif ov["kind"] == "hif":
            a = arc[k]
            t0 = ov["t"]
            i0 = int(math.ceil(t0 * FS))
            if i0 < n and str(ov.get("surface", "")).startswith("recorded:"):
                from . import vegetation
                rec = vegetation.overlay(vegetation.h5_path(), ov["surface"].split(":", 1)[1], abs(ov["v_contact"]), n - i0)
                i_w[i0:, ov["phase"] - 1] += rec
                ground[i0:] = rec
                truth["t_ground_contact"] = t0
                continue
            if i0 >= n or ov["i_target"] <= 0:
                truth["t_ground_contact"] = t0
                continue
            p = ov["phase"]
            vc = ov["v_contact"]
            vpk = math.sqrt(2) * abs(vc)
            tt = t[i0:]
            v_c = np.real(math.sqrt(2) * vc * np.exp(1j * w * tt))
            ncyc = int(math.ceil(len(tt) / 80)) + 1
            hrng = np.random.default_rng(sc["seed"] + 7919)
            jit_p = 1 + a["jit"] * hrng.standard_normal(ncyc)
            jit_n = 1 + a["jit"] * hrng.standard_normal(ncyc)
            jit_r = 1 + a["jit"] * hrng.standard_normal(ncyc)
            on = (hrng.random(ncyc) >= a["flick"]).astype(float)
            cyc = np.minimum((np.arange(len(tt)) // 80), ncyc - 1)
            vp = a["ap"] * vpk * jit_p[cyc]
            vn = a["an"] * vpk * jit_n[cyc]
            # resistance chosen so the steady RMS is near the target current
            ph_ = np.linspace(0, 2 * np.pi, 400, endpoint=False)
            vv = vpk * np.sin(ph_)
            ii = np.where(vv > a["ap"] * vpk, vv - a["ap"] * vpk, 0) + np.where(vv < -a["an"] * vpk, vv + a["an"] * vpk, 0)
            r_arc = math.sqrt(np.mean(ii ** 2)) / ov["i_target"]
            i_h = (np.where(v_c > vp, v_c - vp, 0) + np.where(v_c < -vn, v_c + vn, 0)) / (r_arc * jit_r[cyc])
            build = np.clip((tt - t0) / a["build"], 0, 1)
            i_h *= build * on[cyc]
            i_w[i0:, p - 1] += i_h
            ground[i0:] = i_h
            truth["t_ground_contact"] = t0

    nrng = np.random.default_rng(noise_seed)
    i_w += nrng.normal(0, noise_i, i_w.shape)
    v_w += nrng.normal(0, noise_v, v_w.shape)

    samples = np.zeros((n, 8), np.int32)
    samples[:, 0:3] = np.clip(np.round(i_w * 1000.0), -2**31 + 1, 2**31 - 1).astype(np.int32)
    samples[:, 3] = np.round(ground * 1000.0).astype(np.int32)
    samples[:, 4:7] = np.clip(np.round(v_w * 100.0), -2**31 + 1, 2**31 - 1).astype(np.int32)
    if truth.get("kind") == "break":
        samples[int(math.ceil(truth["t_break"] * FS)):, 7] = 1

    # ---- far-end nodes: half-cycle RMS, publish every 4 ms and on change ----
    vpres = []
    if nodes:
        fw = ac(Pf.reshape(n, -1)).reshape(n, len(nodes), 3)
        fw += nrng.normal(0, 1.0, fw.shape) * np.array([fe["v_ln_nom"] for fe in nodes])[None, :, None] * 0.002
        for j, fe in enumerate(nodes):
            mask_cfg = sum(1 << (p - 1) for p in fe["phases"])
            evals = np.arange(node_off[j] + HALF_CYCLE, n, HALF_CYCLE)
            sq = fw[:, j, :] ** 2
            cs = np.vstack([np.zeros((1, 3)), np.cumsum(sq, axis=0)])
            rms = np.sqrt(np.maximum(cs[evals] - cs[evals - HALF_CYCLE], 0.0) / HALF_CYCLE)
            # A phase is present when its own RMS is above 0.6 pu and its
            # line-to-line RMS to every other measured phase that also has full
            # magnitude is above 0.6 pu of the line-to-line base. The second
            # test catches an open phase back-fed through a delta load, which
            # keeps full magnitude but sits in phase with its neighbour; a dead
            # phase fails the first test and does not take its neighbour with it.
            cfg_ph = [p for p in range(3) if mask_cfg >> p & 1]
            mag = {p: rms[:, p] > PRESENT_PU * fe["v_ln_nom"] for p in cfg_ph}
            ok = dict(mag)
            for a in cfg_ph:
                for b in cfg_ph:
                    if b <= a:
                        continue
                    dsq = (fw[:, j, a] - fw[:, j, b]) ** 2
                    cd = np.vstack([np.zeros((1,)), np.cumsum(dsq)[:, None]])[:, 0]
                    ll = np.sqrt(np.maximum(cd[evals] - cd[evals - HALF_CYCLE], 0.0) / HALF_CYCLE)
                    bad = mag[a] & mag[b] & ~(ll > PRESENT_PU * math.sqrt(3) * fe["v_ln_nom"])
                    ok[a] = ok[a] & ~bad
                    ok[b] = ok[b] & ~bad
            present = np.zeros(len(evals), int)
            for p in cfg_ph:
                present |= (ok[p].astype(int) << p)
            # periodic sends plus immediate sends on change
            t_eval = evals / FS
            msgs = []
            tp = node_off[j] / FS + VPRES_PERIOD_S
            last = present[0]
            ei = 0
            while tp < dur:
                while ei + 1 < len(t_eval) and t_eval[ei + 1] <= tp:
                    ei += 1
                    if present[ei] != last:
                        msgs.append((t_eval[ei], ei))
                        last = present[ei]
                msgs.append((tp, ei))
                tp += VPRES_PERIOD_S
            for m, (ts, ei_) in enumerate(sorted(msgs)):
                lat = node_lat[j][m % len(node_lat[j])]
                vpres.append((ts + lat, j, int(present[ei_]), [int(round(x * 1000)) for x in rms[ei_]]))
        vpres.sort(key=lambda x: x[0])
    return {"samples": samples, "vpres": vpres, "truth": truth,
            "farend_phases": [sum(1 << (p - 1) for p in fe["phases"]) for fe in nodes],
            "farend_vthr": [PRESENT_PU * fe["v_ln_nom"] for fe in nodes]}
