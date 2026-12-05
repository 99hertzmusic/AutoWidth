#!/usr/bin/env python3
"""AutoWidth benchmark: AutoWidth vs Sam's manual width bus vs Ozone Imager 2 (and Waves S1 if it loads), on the same
sources, measured the same way, level-matched for listening.

    python bench_width.py <sources dir> <out dir> <AutoWidthTest binary>

Needs numpy, scipy, soundfile, pedalboard (the framework Python on Sam's Mac has them). Sources are Splice / pack
audio: analysis and test material only, never shipped.

Measures (all above 150 Hz unless said):
  mono_null_db     the mono fold-down (L+R)/2 of the render minus the dry mono, RMS, relative to the dry mono (dB)
  side_mid_db      side / mid energy;  corr  the L/R correlation
  low_side_db      side energy under 80 Hz as a share of everything (dB): how mono the lows are
  colour_db        how much each speaker's own tone changes (1/3-octave, 315 Hz-10 kHz, std of L_out/L_dry, dB, L and R averaged)
  pull_db          how far notes get pulled to one side (1/3-octave mean |L/R balance change|, dB)
  loud_db          stereo loudness change (K-weighted), what the A/B files are matched for
"""
import json, os, subprocess, sys
import numpy as np, soundfile as sf
from scipy import signal

def kweight(x, sr):
    # ITU-R BS.1770 K-weighting (pre-filter shelf + RLB high-pass), designed for any rate
    f0, G, Q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    K = np.tan(np.pi * f0 / sr); Vh = 10 ** (G / 20); Vb = Vh ** 0.4996667741545416
    a0 = 1 + K / Q + K * K
    b1 = [(Vh + Vb * K / Q + K * K) / a0, 2 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0]
    a1 = [1, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0]
    f0, Q = 38.13547087602444, 0.5003270373238773
    K = np.tan(np.pi * f0 / sr)
    b2 = [1, -2, 1]; a2 = [1, 2 * (K * K - 1) / (1 + K / Q + K * K), (1 - K / Q + K * K) / (1 + K / Q + K * K)]
    return signal.lfilter(b2, a2, signal.lfilter(b1, a1, x, axis=0), axis=0)

def loud_db(x, sr):
    y = kweight(x, sr)
    return 10 * np.log10(np.mean(np.sum(y ** 2, axis=1)) + 1e-20)

def hp(x, sr, f, order=4):
    return signal.sosfilt(signal.butter(order, f, 'hp', fs=sr, output='sos'), x, axis=0)

def lp(x, sr, f, order=8):
    return signal.sosfilt(signal.butter(order, f, 'lp', fs=sr, output='sos'), x, axis=0)

def thirds(x, sr):
    f, P = signal.welch(x, sr, nperseg=8192, axis=0)
    centres = 315 * 2 ** (np.arange(0, 15) / 3)   # 315 Hz .. 10 kHz (above the mono-bass region)
    out = []
    for c in centres:
        m = (f >= c / 2 ** (1 / 6)) & (f < c * 2 ** (1 / 6))
        out.append(P[m].sum(axis=0))
    return np.array(out)

def measure(dry, wet, sr):
    n = min(len(dry), len(wet)); dry, wet = dry[:n], wet[:n]
    md, mw = dry.mean(1), wet.mean(1)
    res = mw - md
    null = 10 * np.log10(np.mean(res ** 2) / (np.mean(md ** 2) + 1e-20) + 1e-30)
    wh = hp(wet, sr, 150)
    m, s = wh.mean(1), (wh[:, 0] - wh[:, 1]) / 2
    em, es = np.sum(m ** 2), np.sum(s ** 2)
    low = lp((wet[:, 0] - wet[:, 1]) / 2, sr, 80)
    td, tw = thirds(dry, sr), thirds(wet, sr)
    ok = (td[:, 0] > 1e-14) & (td[:, 1] > 1e-14)
    colL = 10 * np.log10(tw[ok, 0] / td[ok, 0]); colR = 10 * np.log10(tw[ok, 1] / td[ok, 1])
    colour = 0.5 * (np.std(colL) + np.std(colR))
    pull = np.mean(np.abs((colL - colR) - 0))  # dry balance cancels: L/R change in each band
    return dict(mono_null_db=round(float(null), 1), side_mid_db=round(float(10 * np.log10(es / em + 1e-20)), 1),
                corr=round(float((em - es) / (em + es)), 2),
                low_side_db=round(float(10 * np.log10(np.sum(low ** 2) / (np.sum(wet ** 2) / 2 + 1e-20) + 1e-20)), 1),
                colour_db=round(float(colour), 2), pull_db=round(float(pull), 2),
                loud_db=round(float(loud_db(wet, sr) - loud_db(dry, sr)), 2))

def sam_bus(dry, sr, delay_samples, k):
    """Sam's width bus by hand: mono -> small delay -> + left / polarity-flipped right, blended in. No filters."""
    m = dry.mean(1)
    d = np.concatenate([np.zeros(delay_samples), m[:-delay_samples]]) if delay_samples > 0 else m
    out = dry.copy(); out[:, 0] += k * d; out[:, 1] -= k * d
    return out

def side_mid(x, sr):
    xh = hp(x, sr, 150); m = xh.mean(1); s = (xh[:, 0] - xh[:, 1]) / 2
    return 10 * np.log10(np.sum(s ** 2) / np.sum(m ** 2) + 1e-20)

def match_k(dry, sr, target_db, fn):
    lo, hi = 0.0, 1.5
    for _ in range(22):
        k = 0.5 * (lo + hi)
        if side_mid(fn(k), sr) < target_db: lo = k
        else: hi = k
    return 0.5 * (lo + hi)

def main():
    src_dir, out_dir, test_bin = sys.argv[1], sys.argv[2], sys.argv[3]
    os.makedirs(out_dir, exist_ok=True)
    results = {}
    ozone = None
    try:
        from pedalboard import load_plugin
        ozone = load_plugin("/Library/Audio/Plug-Ins/VST3/Ozone Imager 2.vst3")
    except Exception as e:
        print("Ozone Imager 2 not loaded:", e)
    for name in sorted(os.listdir(src_dir)):
        if not name.endswith(".wav"): continue
        base = name[:-4]
        dry, sr = sf.read(os.path.join(src_dir, name), always_2d=True)
        dry = dry[:, :2] if dry.shape[1] >= 2 else np.repeat(dry, 2, 1)
        r = {}
        renders = {"0 dry": dry}
        for amt in (35, 70):
            p = os.path.join(out_dir, f"_aw{amt}.wav")
            info = subprocess.run([test_bin, "render", os.path.join(src_dir, name), p, str(amt)], capture_output=True, text=True).stdout.strip().splitlines()[-1]
            y, _ = sf.read(p, always_2d=True); os.remove(p)
            renders[f"1 AutoWidth {amt}%"] = y
            r[f"AutoWidth {amt}%"] = dict(measure(dry, y, sr), info=info)
        target = side_mid(renders["1 AutoWidth 70%"], sr)
        # Sam's bus at three delays, gain matched to AutoWidth 70 %'s side / mid (above 150 Hz)
        for label, ds in (("20 samples", 20), ("5 ms", int(0.005 * sr)), ("15 ms", int(0.015 * sr))):
            k = match_k(dry, sr, target, lambda k: sam_bus(dry, sr, ds, k))
            y = sam_bus(dry, sr, ds, k)
            renders[f"2 Sam bus {label}"] = y
            r[f"Sam bus {label}"] = dict(measure(dry, y, sr), k=round(k, 3))
        if ozone is not None:
            # Ozone Imager 2: width (stereo sources) or Stereoize (mono sources), matched to the same side / mid
            mono_src = side_mid(dry, sr) < -40
            def oz(v):
                ozone.reset()
                ozone.enable_stereoize = bool(mono_src)
                if mono_src: ozone.stereoize_amt_ms = 10.0
                ozone.width = float(v)
                return ozone.process(dry.T.astype(np.float32), sr).T
            lo, hi = (-100.0, 100.0) if mono_src else (0.0, 100.0)
            for _ in range(16):
                v = 0.5 * (lo + hi)
                if side_mid(oz(v), sr) < target: lo = v
                else: hi = v
            y = oz(0.5 * (lo + hi))
            renders["3 Ozone Imager 2"] = y
            r["Ozone Imager 2"] = dict(measure(dry, y, sr), setting=("stereoize 10 ms + width " if mono_src else "width ") + f"{0.5 * (lo + hi):.1f}")
        r["dry"] = measure(dry, dry, sr)
        results[base] = r
        # level-matched A/B files (each render at the dry's K-weighted loudness), peaks kept under -1 dBFS
        ref = loud_db(dry, sr)
        d = os.path.join(out_dir, base); os.makedirs(d, exist_ok=True)
        scaled = {k: v * 10 ** ((ref - loud_db(v, sr)) / 20) for k, v in renders.items()}
        peak = max(np.max(np.abs(v)) for v in scaled.values())
        trim = min(1.0, 10 ** (-1 / 20) / peak)
        for k, v in scaled.items():
            sf.write(os.path.join(d, f"{k}.wav"), v * trim, sr, subtype="PCM_24")
            if k != "0 dry":
                mono = (v * trim).mean(1, keepdims=True)
                sf.write(os.path.join(d, f"{k} (MONO).wav"), np.repeat(mono, 2, 1), sr, subtype="PCM_24")
        sf.write(os.path.join(d, "0 dry (MONO).wav"), np.repeat((scaled["0 dry"] * trim).mean(1, keepdims=True), 2, 1), sr, subtype="PCM_24")
        print(base, json.dumps(r, indent=1))
    with open(os.path.join(out_dir, "benchmark.json"), "w") as f:
        json.dump(results, f, indent=1)

if __name__ == "__main__":
    main()
