#pragma once
// AutoWidth engine. Mid / side, and the mid is never touched:
//   M = (L + R) / 2, S = (L - R) / 2
//   S' = (the sound's own side above the split, raised by g, shaped)  +  k * B
//   B  = the mid above the split, delayed by d   (the width bus: + on the left, polarity-flipped on the right)
//   L' = M + S',  R' = M - S'          ->   (L' + R') / 2 = M exactly: the mono fold-down is the dry mono.
// AUTO sets g and k from the sound (side / mid energy above the split) so the side reaches the AMOUNT target
// without passing the correlation floor; the analysis thread picks d and the split from the sound's spectrum.
// No allocation in process(); everything is sized in prepare().

#include "Features.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <vector>

namespace asw
{
// Topology-preserving state-variable filter (Simper / Zavalishin): safe to retune every block.
struct Svf
{
    float g = 0, k = 1.41421356f, a1 = 0, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;
    void set (double fc, double q, double fs)
    {
        g = (float) std::tan (juce::MathConstants<double>::pi * juce::jlimit (5.0, fs * 0.45, fc) / fs);
        k = (float) (1.0 / q);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void reset() { ic1 = ic2 = 0; }
    // returns lp; bp, hp out
    inline float tick (float x, float& bp, float& hp)
    {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        bp = v1; hp = x - k * v1 - v2;
        return v2;
    }
    inline float lp (float x) { float b, h; return tick (x, b, h); }
    inline float hp (float x) { float b, h; tick (x, b, h); return h; }
};

struct OnePole
{
    float a = 0, z = 0;
    void set (double fc, double fs) { a = (float) std::exp (-juce::MathConstants<double>::twoPi * fc / fs); }
    inline float lp (float x) { z = x + a * (z - x); return z; }
};

struct Settings
{
    float amount = 0.35f;         // 0..1
    bool  monoBass = true;
    float splitHz = 120.0f;       // where the lows go mono (AUTO or manual, already resolved)
    bool  highEnd = false;
    float delayMs = 9.0f;         // the bus delay (picked by the analysis thread)
};

struct Meters
{
    float corrIn = 1, corrOut = 1;          // above the split
    float sideMidInDb = -100, sideMidOutDb = -100;
    float g = 1, k = 0;                     // the side gain and the bus gain AUTO is using
    float energyGainDb = 0;                 // stereo energy out vs in (what ORIGINAL makes up for)
};

// The bass split for the sound's own side, linear phase: lows = an FIR low-pass (Kaiser-windowed sinc, ~8 ms each
// side) run as a uniformly partitioned FFT convolution; highs = the side delayed to match, minus the lows. An IIR
// high-pass would rotate the phase of the side above the split against the (untouched) mid, and on sounds that are
// already wide that tilts each speaker's tone by ~1.5 dB in the low mids. This doesn't: above the split the side
// is the side, only later. Latency = the FIR's half length + one partition (about 11 ms), constant.
class LinearSplit
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        B = fs <= 50000.0 ? 128 : fs <= 100000.0 ? 256 : 512;
        int order = 0; while ((1 << order) < 2 * B) ++order;
        fft = std::make_unique<juce::dsp::FFT> (order);
        D = (int) std::round (firHalfMs * 0.001 * fs);
        N = 2 * D + 1;
        P = (N + B - 1) / B;
        const int F = 2 * B;
        kaiser.resize ((size_t) N);
        const double i0b = bessel0 (beta);
        for (int j = 0; j < N; ++j) { const double r = (j - D) / (double) D; kaiser[(size_t) j] = (float) (bessel0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b); }
        taps.assign ((size_t) N, 0.0f);
        irSpec.assign ((size_t) (P * 2 * F), 0.0f);
        inSpec.assign ((size_t) (P * 2 * F), 0.0f);
        work.assign ((size_t) (2 * F), 0.0f);
        acc.assign ((size_t) (2 * F), 0.0f);
        frame.assign ((size_t) F, 0.0f);
        out.assign ((size_t) B, 0.0f);
        cutoff = -1.0f;
        reset();
    }
    void reset()
    {
        std::fill (inSpec.begin(), inSpec.end(), 0.0f); std::fill (frame.begin(), frame.end(), 0.0f);
        std::fill (out.begin(), out.end(), 0.0f); fill = 0; ring = 0;
    }
    int latency() const { return D + B; }
    // retune (no allocation): a windowed sinc at fc, its partitions transformed
    void setCutoff (float fc)
    {
        if (std::abs (fc - cutoff) < 0.5f) return;
        cutoff = fc;
        const double wc = juce::MathConstants<double>::twoPi * fc / fs;
        double sum = 0;
        for (int j = 0; j < N; ++j)
        {
            const int t = j - D;
            const double v = t == 0 ? wc / juce::MathConstants<double>::pi : std::sin (wc * t) / (juce::MathConstants<double>::pi * t);
            taps[(size_t) j] = (float) (v * kaiser[(size_t) j]); sum += taps[(size_t) j];
        }
        for (auto& x : taps) x = (float) (x / sum);           // exactly 0 dB at DC: the lows null fully
        const int F = 2 * B;
        for (int p = 0; p < P; ++p)
        {
            std::fill (work.begin(), work.end(), 0.0f);
            for (int j = 0; j < B; ++j) { const int t = p * B + j; if (t < N) work[(size_t) j] = taps[(size_t) t]; }
            fft->performRealOnlyForwardTransform (work.data(), true);
            std::copy (work.begin(), work.begin() + 2 * F, irSpec.begin() + (size_t) (p * 2 * F));
        }
    }
    // one sample in, the low-passed side out (B + D samples late)
    inline float tick (float x)
    {
        frame[(size_t) (B + fill)] = x;
        const float y = out[(size_t) fill];
        if (++fill == B) { fill = 0; block(); }
        return y;
    }

    static constexpr double firHalfMs = 8.0, beta = 4.0;
    static constexpr float cutoffOverSplit = 1.25f;   // the FIR's -6 dB point sits a little above the split

private:
    void block()
    {
        const int F = 2 * B, C = F / 2 + 1;
        ring = (ring + P - 1) % P;                          // newest spectrum goes in slot `ring`
        float* X = inSpec.data() + (size_t) (ring * 2 * F);
        std::copy (frame.begin(), frame.end(), X);
        std::fill (X + F, X + 2 * F, 0.0f);
        fft->performRealOnlyForwardTransform (X, true);
        std::fill (acc.begin(), acc.end(), 0.0f);
        for (int p = 0; p < P; ++p)
        {
            const float* Xi = inSpec.data() + (size_t) (((ring + p) % P) * 2 * F);
            const float* H = irSpec.data() + (size_t) (p * 2 * F);
            for (int c = 0; c < C; ++c)
            {
                const float xr = Xi[2 * c], xi = Xi[2 * c + 1], hr = H[2 * c], hi = H[2 * c + 1];
                acc[(size_t) (2 * c)] += xr * hr - xi * hi; acc[(size_t) (2 * c + 1)] += xr * hi + xi * hr;
            }
        }
        fft->performRealOnlyInverseTransform (acc.data());
        for (int j = 0; j < B; ++j) out[(size_t) j] = acc[(size_t) (B + j)];
        std::copy (frame.begin() + B, frame.end(), frame.begin());   // this block becomes the next one's history
    }
    static double bessel0 (double x)
    {
        double s = 1, t = 1;
        for (int k = 1; k < 40; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; if (t < 1.0e-12 * s) break; }
        return s;
    }
    double fs = 44100.0;
    int B = 128, D = 353, N = 707, P = 6, fill = 0, ring = 0;
    float cutoff = -1.0f;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> kaiser, taps, irSpec, inSpec, work, acc, frame, out;
};

class Engine
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        fs = sampleRate;
        const int maxDelay = (int) std::ceil (maxDelayMs * 0.001 * fs) + 4;
        delayLen = 1; while (delayLen < maxDelay + maxBlock + 4) delayLen <<= 1;
        delay.assign ((size_t) delayLen, 0.0f);
        envA = (float) std::exp (-1.0 / (0.40 * fs));     // 400 ms energy average
        xfadeStep = (float) (1.0 / (0.030 * fs));          // 30 ms delay change
        gSmoothUp = (float) std::exp (-1.0 / (0.30 * fs));
        gSmoothDown = (float) std::exp (-1.0 / (0.12 * fs));
        lowTaper.set (350.0, fs); topSplit.set (5000.0, fs);
        split.prepare (fs);
        lat = split.latency();
        alignLen = 1; while (alignLen < lat + 2) alignLen <<= 1;
        alignM.assign ((size_t) alignLen, 0.0f); alignS.assign ((size_t) alignLen, 0.0f);
        reset();
        curSplit = -1.0f;
    }

    void reset()
    {
        std::fill (delay.begin(), delay.end(), 0.0f); wpos = 0;
        split.reset(); std::fill (alignM.begin(), alignM.end(), 0.0f); std::fill (alignS.begin(), alignS.end(), 0.0f); apos = 0;
        for (int j = 0; j < 3; ++j) mHp[j].reset();
        lowTaper.z = 0; topSplit.z = 0;
        eM = eS = eB = eOutS = 0; gCur = 1; kCur = 0;
        tapA = tapB = -1.0f; xfade = 1.0f;
        eInLR = eOutLR = 0;
    }

    // io: 2 channels. dryL / dryR (optional, sized >= n) get the input delayed by latency(): what ORIGINAL plays.
    int latency() const { return lat; }
    void process (float* L, float* R, int n, const Settings& s, bool autoOn = true, float* dryL = nullptr, float* dryR = nullptr)
    {
        // retune the split (glides in the processor; here we only recompute on change)
        if (std::abs (s.splitHz - curSplit) > 0.01f)
        {
            curSplit = s.splitHz;
            // 6th-order Butterworth high-passes (36 dB/oct): an octave under the split the width is down ~36 dB
            const double qs[3] = { 0.51763809, 0.70710678, 1.93185165 };
            for (int j = 0; j < 3; ++j) mHp[j].set (curSplit, qs[j], fs);
            split.setCutoff (curSplit * LinearSplit::cutoffOverSplit);
        }
        const float wantTap = (float) juce::jlimit (1.0, (double) delayLen - 8.0, s.delayMs * 0.001 * fs);
        if (tapA < 0.0f) { tapA = tapB = wantTap; xfade = 1.0f; }
        else if (xfade >= 1.0f && std::abs (wantTap - tapB) > 0.5f) { tapA = tapB; tapB = wantTap; xfade = 0.0f; }

        // AUTO targets from the energies so far (a block late is fine: they move over hundreds of ms)
        const float a = s.amount;
        const float boostPow = std::pow (10.0f, boostDbFor (a) * 0.1f);
        const float rCeil = ratioForCorr (corrFloorFor (a));
        const float rBus = std::pow (10.0f, busTargetDbFor (a) * 0.1f);
        float gT = 1.0f, kT = 0.0f;
        if (autoOn && a > 0.0f && eM > 1.0e-9f)
        {
            const float rIn = eS / eM;
            if (rIn < 1.0f)
            {
                const float rWant = std::max (rIn * boostPow, rBus);
                const float rOut = std::min (rWant, std::max (rIn, rCeil));
                const float g2 = rIn > 1.0e-6f ? juce::jlimit (1.0f, boostPow, rOut / rIn) : 1.0f;
                gT = std::sqrt (g2);
                const float rest = rOut - g2 * rIn;
                kT = rest > 0.0f ? std::min (maxBusGain, std::sqrt (rest * eM / std::max (eB, 1.0e-12f))) : 0.0f;
            }
        }
        const float lowRel = dbToGain (-0.6f * gainToDb (gT)) - 1.0f;                  // the low mids widen less
        const float topRelDb = s.highEnd ? highEndExtra * boostDbFor (a) : 0.0f;
        const float topRel = dbToGain (topRelDb) - 1.0f;

        float sumInS = 0, sumInM = 0, sumOutS = 0;
        for (int i = 0; i < n; ++i)
        {
            // everything runs `lat` samples late, so the linear-phase split lines up (the mono fold is the dry, delayed)
            const float sNow = 0.5f * (L[i] - R[i]);
            alignM[(size_t) apos] = 0.5f * (L[i] + R[i]); alignS[(size_t) apos] = sNow;
            const int rp = (apos - lat) & (alignLen - 1);
            apos = (apos + 1) & (alignLen - 1);
            const float m = alignM[(size_t) rp], sd = alignS[(size_t) rp];
            if (dryL != nullptr) { dryL[i] = m + sd; dryR[i] = m - sd; }
            const float sLow = split.tick (sNow);
            // the sound's own side: with MONO BASS only what's above the split is kept
            const float sHi = s.monoBass ? sd - sLow : sd;
            // the bus source: the mid above the split (the lows stay mono)
            const float mHi = mHp[2].hp (mHp[1].hp (mHp[0].hp (m)));
            delay[(size_t) wpos] = mHi;
            float b;
            {
                const float ba = readTap (tapA), bb = readTap (tapB);
                b = ba + (bb - ba) * xfade;
                if (xfade < 1.0f) xfade = std::min (1.0f, xfade + xfadeStep);
            }
            wpos = (wpos + 1) & (delayLen - 1);

            gCur = gT + (gT > gCur ? gSmoothUp : gSmoothDown) * (gCur - gT);
            kCur = kT + (kT > kCur ? gSmoothUp : gSmoothDown) * (kCur - kT);

            const float lt = lowTaper.lp (sHi);
            const float tp = sHi - topSplit.lp (sHi);
            const float shaped = gCur * (sHi + (gCur > 1.0001f ? lowRel * lt : 0.0f) + topRel * tp);
            const float sOut = shaped + kCur * b;

            L[i] = m + sOut; R[i] = m - sOut;

            eM += (1.0f - envA) * (mHi * mHi - eM);
            eS += (1.0f - envA) * (sHi * sHi - eS);
            eB += (1.0f - envA) * (b * b - eB);
            const float sAbove = shaped + kCur * b;
            eOutS += (1.0f - envA) * (sAbove * sAbove - eOutS);
            eInLR += (1.0f - envA) * (m * m + sd * sd - eInLR);
            eOutLR += (1.0f - envA) * (m * m + sOut * sOut - eOutLR);
            sumInS += sHi * sHi; sumInM += mHi * mHi; sumOutS += sAbove * sAbove;
        }
        juce::ignoreUnused (sumInS, sumInM, sumOutS);
        // kill denormals in the averages
        if (eM < 1.0e-20f) eM = 0; if (eS < 1.0e-20f) eS = 0; if (eB < 1.0e-20f) eB = 0;
        meters.g = gCur; meters.k = kCur;
        if (eM > 1.0e-9f)
        {
            meters.sideMidInDb = 10.0f * std::log10 (eS / eM + 1.0e-10f);
            meters.sideMidOutDb = 10.0f * std::log10 (eOutS / eM + 1.0e-10f);
            meters.corrIn = corrForRatio (eS / eM);
            meters.corrOut = corrForRatio (eOutS / eM);
        }
        if (eInLR > 1.0e-10f) meters.energyGainDb = 10.0f * std::log10 ((eOutLR + 1.0e-12f) / eInLR);
    }

    Meters meters;
    double sampleRate() const { return fs; }

private:
    inline float readTap (float tap) const
    {
        float rp = (float) wpos - tap;
        while (rp < 0.0f) rp += (float) delayLen;
        const int i0 = (int) rp; const float fr = rp - (float) i0;
        const float a0 = delay[(size_t) (i0 & (delayLen - 1))], a1 = delay[(size_t) ((i0 + 1) & (delayLen - 1))];
        return a0 + (a1 - a0) * fr;
    }

    double fs = 44100.0;
    Svf mHp[3];
    LinearSplit split;
    std::vector<float> alignM, alignS; int alignLen = 1, apos = 0, lat = 0;
    OnePole lowTaper, topSplit;
    std::vector<float> delay; int delayLen = 1, wpos = 0;
    float tapA = -1, tapB = -1, xfade = 1, xfadeStep = 0.001f;
    float envA = 0.9999f, gSmoothUp = 0.999f, gSmoothDown = 0.999f;
    float eM = 0, eS = 0, eB = 0, eOutS = 0, eInLR = 0, eOutLR = 0;
    float gCur = 1, kCur = 0, curSplit = -1;
};

// ── Picking the bus delay and the split (analysis thread, from an averaged power spectrum of the mid) ──
// For a bus copy delayed by d with gain k: |L|^2 = |M|^2 (1 + k^2 + 2k cos 2pi f d), |R|^2 = (1 + k^2 - 2k cos 2pi f d).
// Where cos = 0 left and right come out equally loud (pure width); where |cos| = 1 one side peaks while the other
// dips (a comb, and that note gets pulled to one side). So pick the d that puts the sound's energy (above the split,
// weighted to where the ear is most sensitive) as close to cos = 0 as it can, with a gentle preference for 4-14 ms.
struct Picker
{
    // Phase (radians) of the bus high-pass (6th-order Butterworth at splitHz) at f: the bus copy is shifted by this
    // as well as by the delay, so the picker has to count it.
    static double hpPhase (double f, double splitHz)
    {
        const double qs[3] = { 0.51763809, 0.70710678, 1.93185165 };
        double ph = 0;
        const double x = f / std::max (1.0, splitHz);
        for (double q : qs)   // H(jw) = -x^2 / (1 - x^2 + j x / q)
            ph += std::atan2 (0.0, -x * x) - std::atan2 (x / q, 1.0 - x * x);
        return ph;
    }
    // The bins the bus carries: weight (energy, ear sensitivity, the high-pass) and the high-pass phase.
    // band: which third-octave each bin falls in; bandW: each band's weight (sqrt of its energy, normalised)
    struct Bins { std::vector<double> f, w, ph; std::vector<int> band; std::vector<double> bandW, bandDen; double den = 0; };
    static constexpr int numBands = 24;   // third-octaves from 160 Hz
    static Bins binsFor (const std::vector<float>& power, double binHz, float splitHz)
    {
        Bins b;
        for (size_t i = 1; i < power.size(); ++i)
        {
            const double f = (double) i * binHz;
            if (f < splitHz * 0.8 || f > 12000.0) continue;
            const double w = power[i] * (f < 4000.0 ? 1.0 : 4000.0 / f) * std::min (1.0, std::pow (f / splitHz, 6.0));
            if (w <= 0.0) continue;
            b.f.push_back (f); b.w.push_back (w); b.ph.push_back (hpPhase (f, splitHz)); b.den += w;
            b.band.push_back (juce::jlimit (0, numBands - 1, (int) std::floor (3.0 * std::log2 (std::max (f, 160.0) / 160.0))));
        }
        b.bandW.assign (numBands, 0.0); b.bandDen.assign (numBands, 0.0);
        for (size_t i = 0; i < b.f.size(); ++i) b.bandDen[(size_t) b.band[i]] += b.w[i];
        double tot = 0;
        for (int k = 0; k < numBands; ++k) { b.bandW[(size_t) k] = std::sqrt (b.bandDen[(size_t) k]); tot += b.bandW[(size_t) k]; }
        if (tot > 0) for (auto& x : b.bandW) x /= tot;
        return b;
    }
    static float costOf (const Bins& b, float dMs)
    {
        // two things to keep small: each strong partial's pull (cos^2, per bin) and a whole band leaning one way
        // (the signed cos averaged over a third-octave: that's a tone that sits left or right, not width)
        double num = 0;
        double lean[numBands] = {};
        const double d = dMs * 0.001;
        for (size_t i = 0; i < b.f.size(); ++i)
        {
            const double c = std::cos (b.ph[i] - juce::MathConstants<double>::twoPi * b.f[i] * d);
            num += b.w[i] * c * c;
            lean[b.band[i]] += b.w[i] * c;
        }
        double bandCost = 0;
        for (int k = 0; k < numBands; ++k)
            if (b.bandDen[(size_t) k] > 0) { const double l = lean[k] / b.bandDen[(size_t) k]; bandCost += b.bandW[(size_t) k] * l * l; }
        const float spectral = b.den > 0 ? (float) (bandLeanWeight * bandCost + partialWeight * num / b.den) : 0.5f;
        const float pref = dMs < 4.0f ? 0.03f * (4.0f - dMs) : dMs > 14.0f ? 0.015f * (dMs - 14.0f) : 0.0f;
        return spectral + pref;
    }
    static constexpr double bandLeanWeight = 1.0, partialWeight = 0.5;
    static float pickDelayMs (const Bins& b)
    {
        float best = 9.0f, bestCost = 1.0e9f;
        for (int i = 0; i < delayCandidates; ++i)
        {
            const float dMs = minDelayMs * std::pow (maxDelayMs / minDelayMs, (float) i / (delayCandidates - 1));
            const float c = costOf (b, dMs);
            if (c < bestCost) { bestCost = c; best = dMs; }
        }
        return best;
    }
    // The split: low enough to leave low-mid width alone when the sound has little bass, higher when the bass reaches up.
    static float pickSplitHz (const std::vector<float>& power, double binHz)
    {
        double e1 = 0, e2 = 0, e3 = 0;
        for (size_t i = 1; i < power.size(); ++i)
        {
            const double f = (double) i * binHz;
            if (f >= 30.0 && f < 90.0) e1 += power[i]; else if (f >= 90.0 && f < 180.0) e2 += power[i]; else if (f >= 180.0 && f < 360.0) e3 += power[i];
        }
        const double low = e1 + e2, all = low + e3;
        if (all <= 1.0e-12) return 100.0f;
        const float lowShare = (float) (low / all), frac = (float) (e2 / std::max (low, 1.0e-12));
        const float w = juce::jlimit (0.0f, 1.0f, (lowShare - 0.2f) / 0.3f);
        return autoSplitMin + w * (20.0f + 60.0f * juce::jlimit (0.0f, 1.0f, 1.5f * frac));
    }
};
} // namespace asw
