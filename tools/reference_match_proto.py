"""Offline prototype for TurdPolish Reference Match.

Compares a raw voice recording (source) against a reference voice clip (target):
  - speech-frame selection (energy gate + clipping reject)
  - 1/3-octave LTAS (median of speech frames), F0, crest / loudness spread, sibilance ratio
  - clamped EQ delta + Match Amount
  - checks how well (a) an ideal EQ curve and (b) 4 peaking bands (TurdPolish's EQ)
    reduce the LTAS error on the actual source recording.

Usage:
  python reference_match_proto.py <source.wav> <reference.wav> [--amount 0.75]
"""

import argparse
import numpy as np
import soundfile as sf
from scipy import signal

TARGET_SR = 48000
N_FFT = 4096
HOP = 1024
BANDS = np.array(
    [100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000,
     1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500],
    dtype=float,
)
HPF_HZ = 70.0


def db(x):
    return 20.0 * np.log10(np.maximum(x, 1e-12))


def load_mono(path):
    x, sr = sf.read(path, always_2d=False)
    x = x.astype(np.float64)
    if x.ndim > 1:
        x = x.mean(axis=1)
    if sr != TARGET_SR:
        g = np.gcd(sr, TARGET_SR)
        x = signal.resample_poly(x, TARGET_SR // g, sr // g)
        sr = TARGET_SR
    return x, sr


def frame_signal(x, n_fft=N_FFT, hop=HOP):
    if len(x) < n_fft:
        x = np.pad(x, (0, n_fft - len(x)))
    frames = np.lib.stride_tricks.sliding_window_view(x, n_fft)[::hop].copy()
    return frames


def speech_frames(x, sr):
    """Returns (active mask over STFT frames, frame rms dB)."""
    frames = frame_signal(x)
    rms = np.sqrt(np.mean(frames.astype(np.float32) ** 2, axis=1))
    rdb = db(rms)
    noise = np.percentile(rdb, 5)
    loud = np.percentile(rdb, 95)
    thresh = max(noise + 12.0, loud - 35.0, -55.0)
    active = rdb > thresh
    # reject clipped frames
    peak = np.max(np.abs(frames), axis=1)
    active &= peak < 0.999
    if active.sum() < 8:  # fallback for constant-level material
        active = rdb > (np.percentile(rdb, 50) - 6.0)
    return active, rdb, frames


def band_powers(frames, sr, n_fft=N_FFT):
    win = np.hanning(n_fft)
    n_frames = frames.shape[0]
    freqs = np.fft.rfftfreq(n_fft, 1.0 / sr)
    edges = np.zeros((len(BANDS), 2))
    for i, fc in enumerate(BANDS):
        edges[i] = (fc / 2 ** (1 / 6), fc * 2 ** (1 / 6))
    out = np.zeros((n_frames, len(BANDS)), dtype=np.float32)
    chunk = 512
    for s in range(0, n_frames, chunk):
        f = frames[s:s + chunk] * win
        spec = np.abs(np.fft.rfft(f, axis=1)) ** 2
        for i, (lo, hi) in enumerate(edges):
            idx = (freqs >= lo) & (freqs < hi)
            if idx.any():
                out[s:s + chunk, i] = spec[:, idx].sum(axis=1)
    return out


def estimate_f0(x, sr):
    """Median autocorrelation F0 over voiced frames (approximate, octave errors possible)."""
    y = signal.resample_poly(x, 1, 3)  # 16 kHz
    fs = sr // 3
    n, hop = int(0.064 * fs), int(0.032 * fs)
    if len(y) < n:
        return 0.0
    frames = np.lib.stride_tricks.sliding_window_view(y, n)[::hop]
    rms = np.sqrt(np.mean(frames ** 2, axis=1))
    active = rms > np.percentile(rms, 70) * 0.5
    lag_lo, lag_hi = int(fs / 350), int(fs / 65)
    f0s = []
    for fr in frames[active][:400]:
        fr = fr - fr.mean()
        ac = np.correlate(fr, fr, mode="full")[n - 1:]
        if ac[0] <= 0:
            continue
        ac = ac / ac[0]
        seg = ac[lag_lo:lag_hi]
        j = int(np.argmax(seg))
        if seg[j] > 0.45:
            f0s.append(fs / (lag_lo + j))
    return float(np.median(f0s)) if f0s else 0.0


def analyze(x, sr, label):
    active, rdb, frames = speech_frames(x, sr)
    bp = band_powers(frames, sr)
    ltas = 10.0 * np.log10(np.median(bp[active], axis=0) + 1e-20)

    # 50 ms short-term RMS spread (performance dynamics)
    w = int(0.050 * sr)
    n = len(x) // w
    if n > 2:
        r = np.sqrt(np.mean(x[:n * w].reshape(n, w) ** 2, axis=1))
        noise = np.percentile(r, 5)
        act = r > max(noise * 2.0, np.percentile(r, 95) * 0.02)
        spread = db(np.percentile(r[act], 90)) - db(np.percentile(r[act], 10))
        speech_rms = np.sqrt(np.mean(r[act] ** 2))
    else:
        spread, speech_rms = 0.0, np.sqrt(np.mean(x ** 2))

    peak = np.max(np.abs(x))
    crest_db = db(peak) - db(speech_rms)

    # sibilance: 5-9 kHz burst power vs 1-4 kHz body per active frame
    freqs = np.fft.rfftfreq(N_FFT, 1.0 / sr)
    win = np.hanning(N_FFT)
    idx_hf = (freqs >= 5000) & (freqs < 9000)
    idx_body = (freqs >= 1000) & (freqs < 4000)
    specs = np.abs(np.fft.rfft(frames[active] * win, axis=1)) ** 2
    ratio = 10.0 * np.log10((specs[:, idx_hf].sum(axis=1) + 1e-20)
                            / (specs[:, idx_body].sum(axis=1) + 1e-20))
    sib_med = float(np.percentile(ratio, 50))
    sib_burst = float(np.percentile(ratio, 90))

    f0 = estimate_f0(x, sr)
    return {
        "label": label,
        "ltas": ltas,
        "active_frac": float(active.mean()),
        "speech_rms_db": float(db(speech_rms)),
        "peak_db": float(db(peak)),
        "crest_db": float(crest_db),
        "spread_db": float(spread),
        "sib_med_db": sib_med,
        "sib_burst_db": sib_burst,
        "f0": f0,
    }


def debug_print(label, a):
    print(f"\n[{label}]")
    print(f"  voice frames: {100 * a['active_frac']:.0f}% | speech RMS {a['speech_rms_db']:.1f} dBFS | peak {a['peak_db']:.1f} dBFS")
    print(f"  dynamics: crest {a['crest_db']:.1f} dB | p90-p10 short-term spread {a['spread_db']:.1f} dB")
    print(f"  sibilance (5-9k / 1-4k): median {a['sib_med_db']:+.1f} dB | burst p90 {a['sib_burst_db']:+.1f} dB")
    print(f"  median F0 ~ {a['f0']:.0f} Hz")


def shape_normalise(ltas_db):
    sel = (BANDS >= 300) & (BANDS <= 4000)
    return ltas_db - ltas_db[sel].mean()


def ideal_eq(x, sr, delta_db, amount):
    """Zero-phase ideal EQ for validating the target curve (not a real-time implementation)."""
    n = len(x)
    freqs = np.fft.rfftfreq(n, 1.0 / sr)
    logf = np.log2(np.maximum(freqs, 1.0))
    log_centers = np.log2(BANDS)
    gain_db = np.interp(logf, log_centers, delta_db * amount, left=0.0, right=0.0)
    # smooth edges outside the matched band
    gain_db[freqs < BANDS[0] / 2 ** (1 / 6)] = 0.0
    gain_db[freqs > 13000] = 0.0
    X = np.fft.rfft(x)
    y = np.fft.irfft(X * 10 ** (gain_db / 20.0), n=n)
    return y


def peaking_response(f, f0, q, gain_db):
    """Magnitude (dB) of an RBJ peaking biquad at frequencies f."""
    A = 10 ** (gain_db / 40.0)
    w0 = 2 * np.pi * f0
    alpha = np.sin(w0) / (2 * q)  # placeholder; digital response below uses sr-normalised w0
    return A, alpha


def peaking_mag_db(freqs, sr, f0, q, gain_db):
    A = 10 ** (gain_db / 40.0)
    w0 = 2 * np.pi * f0 / sr
    alpha = np.sin(w0) / (2 * q)
    cw = np.cos(w0)
    b = np.array([1 + alpha * A, -2 * cw, 1 - alpha * A])
    a = np.array([1 + alpha / A, -2 * cw, 1 - alpha / A])
    z = np.exp(-1j * 2 * np.pi * freqs / sr)
    num = b[0] + b[1] * z + b[2] * z ** 2
    den = a[0] + a[1] * z + a[2] * z ** 2
    return 20.0 * np.log10(np.maximum(np.abs(num / den), 1e-12))


def fit_4_bands(delta_db, sr, amount, max_gain=6.0):
    from scipy.optimize import least_squares

    target = np.clip(delta_db, -max_gain, max_gain) * amount
    in_band = BANDS >= 120
    fb = BANDS[in_band]
    tb = target[in_band]

    # 4 regions -> initial centre at largest |delta| in region
    regions = [(120, 315), (315, 800), (800, 2500), (2500, 11000)]
    p0, lo, hi = [], [], []
    for (a, b) in regions:
        m = (fb >= a) & (fb < b)
        if not m.any():
            m = np.zeros_like(fb, dtype=bool)
            m[np.argmin(np.abs(np.log(fb / ((a * b) ** 0.5))))] = True
        k = np.argmax(np.abs(tb[m]))
        fc = fb[m][k]
        g = np.clip(tb[m][k], -max_gain * amount, max_gain * amount)
        p0 += [np.log(fc), 1.0, g]
        lo += [np.log(a), 0.5, -max_gain * amount]
        hi += [np.log(b), 4.0, max_gain * amount]

    def residual(p):
        resp = np.zeros_like(fb)
        for i in range(4):
            lf, q, g = p[3 * i:3 * i + 3]
            resp += peaking_mag_db(fb, sr, np.exp(lf), q, g)
        return resp - tb

    res = least_squares(residual, p0, bounds=(lo, hi), max_nfev=400)
    bands = []
    for i in range(4):
        lf, q, g = res.x[3 * i:3 * i + 3]
        bands.append((float(np.exp(lf)), float(q), float(g)))
    return bands


def apply_biquads(x, bands, sr):
    y = x.copy()
    for (f0, q, g) in bands:
        A = 10 ** (g / 40.0)
        w0 = 2 * np.pi * f0 / sr
        alpha = np.sin(w0) / (2 * q)
        cw = np.cos(w0)
        b = np.array([1 + alpha * A, -2 * cw, 1 - alpha * A]) / (1 + alpha / A)
        a = np.array([1 + alpha / A, -2 * cw, 1 - alpha / A]) / (1 + alpha / A)
        y = signal.lfilter(b, a, y)
    return y


def ltas_of(x, sr, active_mask=None):
    active, rdb, frames = speech_frames(x, sr)
    if active_mask is not None:
        active = active_mask[:frames.shape[0]]
    bp = band_powers(frames, sr)
    return 10.0 * np.log10(np.median(bp[active], axis=0) + 1e-20)


def band_error_db(achieved_db, target_db):
    sel = (BANDS >= 125) & (BANDS <= 10000)
    d = achieved_db[sel] - target_db[sel]
    return float(np.sqrt(np.mean(d ** 2))), float(np.max(np.abs(d)))


def dynamics_metrics(x, sr):
    """Fast crest / 50 ms spread / speech RMS (no STFT)."""
    w = int(0.050 * sr)
    n = len(x) // w
    r = np.sqrt(np.mean(x[:n * w].reshape(n, w) ** 2, axis=1))
    noise = np.percentile(r, 5)
    act = r > max(noise * 2.0, np.percentile(r, 95) * 0.02)
    rms = np.sqrt(np.mean(r[act] ** 2)) if act.any() else np.sqrt(np.mean(x ** 2))
    spread = float(db(np.percentile(r[act], 90)) - db(np.percentile(r[act], 10))) if act.any() else 0.0
    crest = float(db(np.max(np.abs(x))) - db(rms))
    return crest, spread, float(db(rms))


def compress_block(x, sr, thr_db, ratio, attack_ms=10.0, release_ms=120.0):
    """Simple feed-forward compressor driven by 5 ms RMS blocks. Returns (y, max_gr_db, mean_gr_db)."""
    hop = max(1, int(0.005 * sr))
    n = len(x) // hop
    blocks = x[:n * hop].reshape(n, hop)
    lvl = np.sqrt(np.mean(blocks ** 2, axis=1)) + 1e-12
    c_att = np.exp(-0.005 / (attack_ms / 1000.0))
    c_rel = np.exp(-0.005 / (release_ms / 1000.0))
    env = lvl[0]
    gain_db = np.zeros(n)
    slope = 1.0 - 1.0 / ratio
    for i in range(n):
        c = c_att if lvl[i] > env else c_rel
        env = c * env + (1.0 - c) * lvl[i]
        over = max(0.0, 20.0 * np.log10(env) - thr_db)
        gain_db[i] = -slope * over
    # interpolate block gain to samples
    centres = (np.arange(n) + 0.5) * hop
    g = np.interp(np.arange(len(x)), centres, gain_db)
    y = x * 10 ** (g / 20.0)
    active = lvl > (np.median(lvl) * 0.5)
    mean_gr = float(-np.mean(gain_db[active])) if active.any() else 0.0
    max_gr = float(-np.min(gain_db))
    return y, max_gr, mean_gr


def dynamics_controls(sr):
    hop = max(1, int(0.005 * sr))
    return hop


def make_compressed(x, sr, thr_db, ratio, attack_ms, release_ms, makeup_db):
    y, max_gr, mean_gr = compress_block(x, sr, thr_db, ratio, attack_ms, release_ms)
    y = y * 10 ** (makeup_db / 20.0)
    return y, max_gr, mean_gr


def match_dynamics(src, sr, t_crest, t_spread, t_rms):
    """Closed-loop grid search over compressor attack/release/threshold/ratio to hit target
    crest factor + short-term loudness spread, with output makeup aimed at target speech RMS."""
    hop = int(0.005 * sr)
    n = len(src) // hop
    lvl = np.sqrt(np.mean(src[:n * hop].reshape(n, hop) ** 2, axis=1)) + 1e-12
    ldb = 20 * np.log10(lvl)
    active = lvl > np.median(lvl) * 0.5
    thr_candidates = np.percentile(ldb[active], [40, 50, 60, 70, 80, 90])
    ratios = [1.2, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0, 8.0]
    attacks = [1.0, 2.0, 5.0, 10.0]
    releases = [60.0, 120.0]

    results = []
    for thr in thr_candidates:
        for ratio in ratios:
            for att in attacks:
                for rel in releases:
                    y, max_gr, mean_gr = compress_block(src, sr, float(thr), ratio, att, rel)
                    crest0, spread0, rms0 = dynamics_metrics(y, sr)
                    makeup = t_rms - rms0
                    # keep peaks under -0.1 dBFS if possible (limiter in the real chain handles this)
                    peak0 = db(np.max(np.abs(y))) + makeup
                    if peak0 > -0.1:
                        makeup -= (peak0 + 0.1)
                    y = y * 10 ** (makeup / 20.0)
                    crest, spread, rms = dynamics_metrics(y, sr)
                    err = np.sqrt((crest - t_crest) ** 2 + (spread - t_spread) ** 2)
                    results.append({
                        "thr": float(thr), "ratio": ratio, "att": att, "rel": rel,
                        "max_gr": max_gr, "mean_gr": mean_gr, "makeup": makeup,
                        "crest": crest, "spread": spread, "err": float(err),
                        "peak": float(db(np.max(np.abs(y)))),
                    })

    def pick(key):
        ok = [r for r in results if key(r)]
        return min(ok, key=lambda r: r["err"]) if ok else None

    best = min(results, key=lambda r: r["err"])
    picks = [
        ("unconstrained", best),
        ("avg GR <= 8 dB", pick(lambda r: r["mean_gr"] <= 8.0)),
        ("avg GR <= 6 dB", pick(lambda r: r["mean_gr"] <= 6.0)),
        ("peak GR <= 8 dB", pick(lambda r: r["max_gr"] <= 8.0)),
    ]

    print("\nDynamics matching (closed loop, target crest/spread):")
    print(f"  input crest/spread {dynamics_metrics(src, sr)[0]:.1f}/{dynamics_metrics(src, sr)[1]:.1f} dB "
          f"-> target {t_crest:.1f}/{t_spread:.1f} dB @ {t_rms:.1f} dBFS speech RMS")
    for label, r in picks:
        if r is None:
            print(f"  {label:16s}: no feasible setting")
            continue
        print(f"  {label:16s}: att {r['att']:.1f} ms rel {r['rel']:.0f} ms thr {r['thr']:+.1f} dBFS ratio {r['ratio']:.1f}:1 "
              f"makeup {r['makeup']:+.1f} dB | peakGR {r['max_gr']:.1f} avgGR {r['mean_gr']:.1f} -> "
              f"crest {r['crest']:.1f} spread {r['spread']:.1f} (err {r['err']:.2f} dB)")

    y, _, _ = make_compressed(src, sr, best["thr"], best["ratio"], best["att"], best["rel"], best["makeup"])
    return best, y


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("source")
    ap.add_argument("reference")
    ap.add_argument("--amount", type=float, default=0.75)
    ap.add_argument("--gain-cap", type=float, default=6.0)
    args = ap.parse_args()

    src, sr = load_mono(args.source)
    ref, _ = load_mono(args.reference)

    src_info = analyze(src, sr, "source")
    ref_info = analyze(ref, sr, "reference")
    debug_print("SOURCE (raw user)", src_info)
    debug_print("REFERENCE (target)", ref_info)

    src_shape = shape_normalise(src_info["ltas"])
    ref_shape = shape_normalise(ref_info["ltas"])
    delta = ref_shape - src_shape
    clipped = np.clip(delta, -args.gain_cap, args.gain_cap)
    capped = int(np.sum(np.abs(delta) > args.gain_cap))
    print(f"\nMetric gaps (reference - source):")
    print(f"  crest {ref_info['crest_db'] - src_info['crest_db']:+.1f} dB | "
          f"spread {ref_info['spread_db'] - src_info['spread_db']:+.1f} dB | "
          f"sibilance median {ref_info['sib_med_db'] - src_info['sib_med_db']:+.1f} dB | "
          f"burst {ref_info['sib_burst_db'] - src_info['sib_burst_db']:+.1f} dB")
    print(f"  suggested HPF anchor: {np.clip(0.7 * src_info['f0'], 60, 110):.0f} Hz")

    print(f"\n1/3-octave LTAS delta (target - source, dB), cap +/-{args.gain_cap:.0f} dB, "
          f"match amount {100 * args.amount:.0f}%:")
    print("  Hz     delta   capped  applied")
    for fc, d, c in zip(BANDS, delta, clipped):
        print(f"  {fc:6.0f} {d:+6.1f}  {c:+6.1f}  {c * args.amount:+6.1f}")
    if capped:
        print(f"  ({capped} band(s) hit the +/-{args.gain_cap:.0f} dB cap)")

    # HPF + EQ on source; evaluate on source active frames for consistency
    b_hp, a_hp = signal.butter(2, HPF_HZ, btype="highpass", fs=sr)
    src_hp = signal.lfilter(b_hp, a_hp, src)
    active_src, _, _ = speech_frames(src, sr)

    target_shape = ref_shape
    base_err = band_error_db(src_shape, target_shape)
    print(f"\nLTAS error vs target (125 Hz-10 kHz, RMS / max): before {base_err[0]:.2f} / {base_err[1]:.2f} dB")

    for label, amount in (("ideal EQ @100%", 1.0), ("ideal EQ @amount", args.amount)):
        y = ideal_eq(src_hp, sr, clipped, amount)
        ach = shape_normalise(ltas_of(y, sr, active_src))
        rms_e, max_e = band_error_db(ach, target_shape)
        print(f"  {label:16s}: {rms_e:.2f} / {max_e:.2f} dB error")

    bands = fit_4_bands(delta, sr, args.amount, args.gain_cap)
    print("\n4-band peaking fit (TurdPolish EQ layout):")
    for i, (f0, q, g) in enumerate(bands, 1):
        print(f"  band {i}: {f0:6.0f} Hz  Q={q:.2f}  gain={g:+.1f} dB")
    y = apply_biquads(src_hp, bands, sr)
    ach = shape_normalise(ltas_of(y, sr, active_src))
    rms_e, max_e = band_error_db(ach, target_shape)
    print(f"  4-band EQ @amount: {rms_e:.2f} / {max_e:.2f} dB error (after {max(0, len(bands))} biquads)")

    # Closed-loop dynamics on the EQ'd source; final preview = EQ + best dynamics.
    ref_dyn = dynamics_metrics(ref, sr)
    eq_dyn = dynamics_metrics(y, sr)
    best_dyn, y_final = match_dynamics(y, sr, ref_dyn[0], ref_dyn[1], ref_dyn[2])
    print(f"  best dynamics applied to preview: thr {best_dyn['thr']:+.1f} dBFS ratio {best_dyn['ratio']:.1f}:1 "
          f"att {best_dyn['att']:.1f} ms rel {best_dyn['rel']:.0f} ms makeup {best_dyn['makeup']:+.1f} dB "
          f"(eq'd input {eq_dyn[0]:.1f}/{eq_dyn[1]:.1f} dB)")

    out_dir = "build"
    import os
    os.makedirs(out_dir, exist_ok=True)
    stem = os.path.splitext(os.path.basename(args.source))[0].replace(" ", "_")
    ref_stem = os.path.splitext(os.path.basename(args.reference))[0].replace(" ", "_")
    preview = os.path.join(out_dir, f"refmatch_{stem}_to_{ref_stem}.wav")
    sf.write(preview, y_final.astype(np.float32), sr, subtype="PCM_16")
    print(f"\nPreview written: {preview} (4-band EQ + matched dynamics; listen vs reference)")


if __name__ == "__main__":
    main()
