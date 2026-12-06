// AutoWidth offline tests (not shipped).
//   AutoWidthTest <outdir> [only]          every test; UI snapshots go to <outdir>
//   AutoWidthTest ui <outdir>              UI snapshots only
//   AutoWidthTest promo3d <outdir> <mono.wav> <bpm>   the take for the Blender 3D promo (frames + audio + layout.json)
//   AutoWidthTest render <in.wav> <out.wav> <amount %> [highEnd 0/1] [monoBass 0/1]   render a file (A/B material)
// Real sources: AUTOWIDTH_SOURCES = a folder of WAVs (Splice / pack audio, never committed). Without it the tests
// run on synthetic sources only.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "LicenceTests.h"
#include "Promo3D.h"
#include <atomic>
#include <cstdio>
#include <new>

static thread_local bool countAllocs = false;
static std::atomic<int> allocCount { 0 };
void* operator new (std::size_t n)
{
    if (countAllocs) ++allocCount;
    if (void* p = std::malloc (n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t n) { return operator new (n); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

using APP = AutoWidthAudioProcessor;
using Buf = juce::AudioBuffer<float>;
static double SR = 44100.0;
static constexpr int BS = 512;
static int failures = 0;
static const double twoPi = juce::MathConstants<double>::twoPi;

static void check (bool ok, const juce::String& what)
{
    std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}
static juce::String f1 (double v) { return juce::String (v, 1); }
static juce::String f2 (double v) { return juce::String (v, 2); }

// ── Sources ──────────────────────────────────────────────────────────────────
static Buf monoSynth (double secs)   // a mono chord (saws with a filter), the classic "make this wide" case
{
    Buf b (2, (int) (secs * SR)); juce::Random r (1);
    const double notes[] = { 220.0, 261.63, 329.63, 392.0 };
    float lp = 0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        double v = 0; const double t = i / SR;
        for (double f : notes) v += 2.0 * std::fmod (t * f * (1.0 + 0.002 * std::sin (t * 0.7)), 1.0) - 1.0;
        lp += 0.25f * ((float) v * 0.08f - lp);
        b.setSample (0, i, lp); b.setSample (1, i, lp);
    }
    return b;
}
static Buf stereoPad (double secs, float width)   // two detuned voices panned apart (already a bit stereo)
{
    Buf b (2, (int) (secs * SR));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / SR;
        const float a = (float) (0.15 * std::sin (twoPi * 330.0 * t) + 0.1 * std::sin (twoPi * 495.0 * t) + 0.05 * std::sin (twoPi * 1320.0 * t));
        const float c = (float) (0.15 * std::sin (twoPi * 331.5 * t + 0.4) + 0.1 * std::sin (twoPi * 497.1 * t) + 0.05 * std::sin (twoPi * 1327.0 * t));
        b.setSample (0, i, a + (1.0f - width) * c); b.setSample (1, i, c + (1.0f - width) * a);
    }
    return b;
}
static Buf drumsBass (double secs)   // mono kick + bass, stereo hats
{
    Buf b (2, (int) (secs * SR)); juce::Random r (5);
    const int beat = (int) (SR * 0.5);
    float hp = 0, prev = 0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const int k = i % beat; const double tk = k / SR;
        const float kick = (float) (0.7 * std::exp (-tk * 9.0) * std::sin (twoPi * (50.0 * tk + 60.0 * (1 - std::exp (-tk * 30.0)) / 30.0)));
        const float bass = (float) (0.3 * std::sin (twoPi * 55.0 * i / SR));
        const int h = (i + beat / 2) % (beat / 2); const float env = (float) std::exp (-h / SR * 40.0);
        const float nz = r.nextFloat() * 2 - 1; hp = nz - prev; prev = nz;
        const float hatL = 0.15f * env * hp, hatR = 0.15f * env * (r.nextFloat() * 2 - 1) * 0.6f + 0.6f * hatL;
        b.setSample (0, i, kick + bass + hatL); b.setSample (1, i, kick + bass + hatR);
    }
    return b;
}
static Buf wideAlready (double secs)   // two uncorrelated noises: correlation ~0
{
    Buf b (2, (int) (secs * SR)); juce::Random r (9);
    for (int i = 0; i < b.getNumSamples(); ++i) { b.setSample (0, i, 0.2f * (r.nextFloat() * 2 - 1)); b.setSample (1, i, 0.2f * (r.nextFloat() * 2 - 1)); }
    return b;
}
static Buf readWav (const juce::File& f, double secs = 20.0)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
    if (rd == nullptr) return {};
    const int n = (int) juce::jmin ((juce::int64) (secs * rd->sampleRate), rd->lengthInSamples);
    Buf b (2, n); rd->read (&b, 0, n, 0, true, true);
    return b;
}

// ── Host stand-in ────────────────────────────────────────────────────────────
static void setParam (APP& p, const char* id, float plain)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
}
static void setLicence (APP& p, int kind)
{
    hz::LicenceInfo li; li.kind = (hz::LicenceInfo::Kind) kind; li.email = "buyer@example.com";
    li.expires = kind == hz::LicenceInfo::trial ? juce::Time::currentTimeMillis() / 1000 + 5 * 86400 - 60 : 0;
    p.setLicenceInfo (li);
}
static std::unique_ptr<APP> makeProc (int licKind, double fs = SR, int bs = BS)
{
    auto p = std::make_unique<APP>();
    p->manualAnalysis = true;
    p->licenceWatcher.reset();
    setLicence (*p, licKind);
    p->setRateAndBufferSizeDetails (fs, bs);
    p->prepareToPlay (fs, bs);
    return p;
}
// Runs `in` (looped) for len samples, the output shifted back by the reported latency (as a host does);
// the analysis runs every ~0.5 s of audio on this thread (deterministic).
static Buf run (APP& p, const Buf& in, int len, int bs = BS)
{
    const int lat = p.getLatencySamples();
    Buf out (2, len), blk (2, bs); out.clear(); juce::MidiBuffer m;
    const int n = in.getNumSamples(); int sinceAnalysis = 0;
    for (int pos = 0; pos < len + lat; pos += bs)
    {
        const int k = juce::jmin (bs, len + lat - pos);
        blk.setSize (2, k, false, false, true);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < k; ++i) blk.setSample (c, i, in.getSample (juce::jmin (c, in.getNumChannels() - 1), (pos + i) % n));
        p.processBlock (blk, m);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < k; ++i) { const int o = pos + i - lat; if (o >= 0 && o < len) out.setSample (c, o, blk.getSample (c, i)); }
        sinceAnalysis += k;
        if (sinceAnalysis >= (int) (0.5 * p.getRate())) { p.runAnalysisNow(); sinceAnalysis = 0; }
    }
    return out;
}
static Buf looped (const Buf& in, int len)
{
    Buf b (2, len);
    for (int c = 0; c < 2; ++c) for (int i = 0; i < len; ++i) b.setSample (c, i, in.getSample (juce::jmin (c, in.getNumChannels() - 1), i % in.getNumSamples()));
    return b;
}

// ── Measures ─────────────────────────────────────────────────────────────────
// side / mid energy (dB) and correlation, above `hp` Hz (2nd-order high-pass on both), from `from`
struct Width { double sideMidDb = -200, corr = 1, lowSideDb = -200; };
static Width widthOf (const Buf& b, int from, double hp = 160.0)
{
    juce::IIRFilter fm, fs_, ls[4];
    fm.setCoefficients (juce::IIRCoefficients::makeHighPass (SR, hp)); fs_.setCoefficients (juce::IIRCoefficients::makeHighPass (SR, hp));
    for (auto& f : ls) f.setCoefficients (juce::IIRCoefficients::makeLowPass (SR, 60.0));   // 48 dB/oct: only the real lows
    double em = 0, es = 0, el = 0, eAll = 0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const float m = 0.5f * (b.getSample (0, i) + b.getSample (1, i)), s = 0.5f * (b.getSample (0, i) - b.getSample (1, i));
        const float mh = fm.processSingleSampleRaw (m), sh = fs_.processSingleSampleRaw (s);
        float sl = s; for (auto& f : ls) sl = f.processSingleSampleRaw (sl);
        if (i < from) continue;
        em += mh * mh; es += sh * sh; el += sl * sl; eAll += m * m + s * s;
    }
    Width w;
    w.sideMidDb = 10.0 * std::log10 (es / std::max (em, 1e-20) + 1e-20);
    w.corr = (em - es) / std::max (em + es, 1e-20);
    w.lowSideDb = 10.0 * std::log10 (el / std::max (eAll, 1e-20) + 1e-20);
    return w;
}
// the mono fold-down of `out` vs the mono of `in`: worst residual relative to the peak (dB)
static double monoNullDb (const Buf& in, const Buf& out, int from)
{
    double worst = 0, peak = 1e-9;
    for (int i = from; i < out.getNumSamples(); ++i)
    {
        const double mi = 0.5 * (in.getSample (0, i) + in.getSample (1, i)), mo = 0.5 * (out.getSample (0, i) + out.getSample (1, i));
        worst = std::max (worst, std::abs (mo - mi)); peak = std::max (peak, std::abs (mi));
    }
    return 20.0 * std::log10 (worst / peak + 1e-20);
}

// ── 1. The mono fold-down is the dry mono (Sam's test) ───────────────────────
static void monoTests (const juce::File& srcDir)
{
    std::printf ("\n== Mono fold-down = dry mono, at every setting ==\n");
    std::vector<std::pair<juce::String, Buf>> srcs = { { "mono synth", monoSynth (6) }, { "stereo pad", stereoPad (6, 0.4f) },
                                                       { "drums + bass", drumsBass (6) }, { "already wide", wideAlready (6) } };
    for (auto& f : srcDir.findChildFiles (juce::File::findFiles, false, "*.wav"))
        if (auto b = readWav (f, 12.0); b.getNumSamples() > 0) srcs.push_back ({ f.getFileNameWithoutExtension(), b });
    double worst = -300;
    for (auto& [name, src] : srcs)
        for (float amt : { 35.0f, 70.0f, 100.0f })
            for (int variant = 0; variant < 3; ++variant)
            {
                auto p = makeProc (hz::LicenceInfo::pro);
                setParam (*p, "amount", amt);
                if (variant == 1) setParam (*p, "highEnd", 1.0f);
                if (variant == 2) { setParam (*p, "monoBass", 0.0f); }
                const int len = src.getNumSamples();
                auto y = run (*p, src, len);
                worst = std::max (worst, monoNullDb (looped (src, len), y, 0));
            }
    check (worst < -100.0, "mono fold-down vs dry mono, worst over " + juce::String ((int) srcs.size()) + " sources x 3 amounts x HIGH END / mono bass off: "
           + f1 (worst) + " dB (target < -60; it is float rounding)");
}

// ── 2. Wider, within the safe limit ─────────────────────────────────────────
static void widthTests()
{
    std::printf ("\n== Width + the safe limit ==\n");
    auto measure = [] (const Buf& src, float amt, Width& wi, Width& wo)
    {
        auto p = makeProc (hz::LicenceInfo::pro);
        setParam (*p, "amount", amt);
        const int len = src.getNumSamples();
        auto y = run (*p, src, len);
        wi = widthOf (looped (src, len), len / 2); wo = widthOf (y, len / 2);
        return p->autoDelayMs.load();
    };
    Width wi, wo;
    for (float amt : { 35.0f, 70.0f, 100.0f })
    {
        const float d = measure (monoSynth (8), amt, wi, wo);
        const float floor = asw::corrFloorFor (amt / 100.0f);
        check (wo.sideMidDb > -30.0 && wo.corr >= floor - 0.05 && wo.corr < 0.95,
               "mono synth at " + juce::String ((int) amt) + " %: side/mid " + f1 (wi.sideMidDb) + " -> " + f1 (wo.sideMidDb) + " dB, correlation "
               + f2 (wi.corr) + " -> " + f2 (wo.corr) + " (floor " + f2 (floor) + "), bus delay " + f2 (d) + " ms");
    }
    measure (stereoPad (8, 0.4f), 35.0f, wi, wo);
    check (wo.sideMidDb > wi.sideMidDb + 1.0 && wo.corr >= asw::corrFloorFor (0.35f) - 0.05,
           "stereo pad, default: side/mid " + f1 (wi.sideMidDb) + " -> " + f1 (wo.sideMidDb) + " dB, correlation " + f2 (wi.corr) + " -> " + f2 (wo.corr));
    measure (wideAlready (8), 100.0f, wi, wo);
    check (std::abs (wo.sideMidDb - wi.sideMidDb) < 0.5, "already wide (corr " + f2 (wi.corr) + "): left as it is even at 100 % (side/mid "
           + f1 (wi.sideMidDb) + " -> " + f1 (wo.sideMidDb) + ")");
    {   // a sound that is already wide: each speaker's own sound above the split comes out as it went in (the
        // linear-phase bass split doesn't twist the side against the mid, so no tone tilt per speaker)
        auto src = wideAlready (8);
        auto p = makeProc (hz::LicenceInfo::pro);
        const int len = src.getNumSamples();
        auto y = run (*p, src, len);
        auto x = looped (src, len);
        juce::IIRFilter h[4];
        for (auto& f : h) f.setCoefficients (juce::IIRCoefficients::makeHighPass (SR, 400.0));
        double ed = 0, ex = 0;
        for (int i = 0; i < len; ++i)
        {
            const float d = h[1].processSingleSampleRaw (h[0].processSingleSampleRaw (y.getSample (0, i) - x.getSample (0, i)));
            const float r = h[3].processSingleSampleRaw (h[2].processSingleSampleRaw (x.getSample (0, i)));
            if (i > len / 2) { ed += d * d; ex += r * r; }
        }
        const double res = 10.0 * std::log10 (ed / std::max (ex, 1e-20) + 1e-20);
        check (res < -30.0, "already wide, MONO BASS on: left speaker above 400 Hz vs the dry left " + f1 (res) + " dB (untouched)");
        check (p->getLatencySamples() == p->engineLatency(), "latency reported: " + juce::String (p->getLatencySamples()) + " samples ("
               + f1 (1000.0 * p->getLatencySamples() / SR) + " ms, the linear-phase bass split)");
    }
    measure (monoSynth (8), 0.0f, wi, wo);
    check (wo.sideMidDb < -100.0, "AMOUNT 0: nothing added (side/mid " + f1 (wo.sideMidDb) + " dB)");
    // the lows stay mono
    {
        auto src = drumsBass (8);
        auto p = makeProc (hz::LicenceInfo::pro);
        setParam (*p, "amount", 100.0f);
        const int len = src.getNumSamples();
        auto y = run (*p, src, len);
        const auto a = widthOf (looped (src, len), len / 2), b = widthOf (y, len / 2);
        check (b.lowSideDb < -45.0, "MONO BASS at 100 %: side under 60 Hz " + f1 (b.lowSideDb) + " dB of the total (in " + f1 (a.lowSideDb) + ")");
    }
}

// ── 3. The bus delay is picked so the notes don't comb ──────────────────────────
// Per partial of the mono synth: left vs right level (dB) with the picked delay vs Sam's fixed delays.
static double worstLrSplit (const Buf& y, const std::vector<double>& freqs, int from)
{
    double worst = 0, wsum = 0;
    for (double f : freqs)
    {
        double lr = 0, li = 0, rr = 0, ri = 0;
        for (int i = from; i < y.getNumSamples(); ++i)
        {
            const double c = std::cos (twoPi * f * i / SR), s = std::sin (twoPi * f * i / SR);
            lr += y.getSample (0, i) * c; li += y.getSample (0, i) * s; rr += y.getSample (1, i) * c; ri += y.getSample (1, i) * s;
        }
        const double e = lr * lr + li * li + rr * rr + ri * ri;
        worst += e * std::abs (10.0 * std::log10 ((lr * lr + li * li + 1e-20) / (rr * rr + ri * ri + 1e-20))); wsum += e;
    }
    return worst / std::max (wsum, 1e-20);   // energy-weighted mean |L - R| (dB) over the partials
}
static void delayTests()
{
    std::printf ("\n== The bus delay (no combing on the notes) ==\n");
    auto src = monoSynth (8);
    const int len = src.getNumSamples();
    std::vector<double> partials;
    for (double f0 : { 220.0, 261.63, 329.63, 392.0 }) for (int h = 1; h <= 4; ++h) partials.push_back (f0 * h);
    auto p = makeProc (hz::LicenceInfo::pro);
    setParam (*p, "amount", 70.0f);
    auto y = run (*p, src, len);
    const double autoSplit = worstLrSplit (y, partials, len / 2);
    // Sam's bus by hand: the same bus gain AUTO ended up with, fixed delays
    const float k = p->mK.load();
    double worstFixed = 0, sumFixed = 0; int nFixed = 0; juce::String which;
    for (double dMs : { 1.0, 5.0, 10.0, 15.0 })
    {
        Buf z (2, len); const int d = (int) (dMs * 0.001 * SR);
        juce::IIRFilter h1, h2; h1.setCoefficients (juce::IIRCoefficients::makeHighPass (SR, 120.0)); h2.setCoefficients (juce::IIRCoefficients::makeHighPass (SR, 120.0));
        std::vector<float> bus ((size_t) len);
        for (int i = 0; i < len; ++i) bus[(size_t) i] = h2.processSingleSampleRaw (h1.processSingleSampleRaw (0.5f * (src.getSample (0, i) + src.getSample (1, i))));
        for (int i = 0; i < len; ++i)
        {
            const float bd = i >= d ? bus[(size_t) (i - d)] : 0.0f, m = 0.5f * (src.getSample (0, i) + src.getSample (1, i));
            z.setSample (0, i, m + k * bd); z.setSample (1, i, m - k * bd);
        }
        const double w = worstLrSplit (z, partials, len / 2);
        sumFixed += w; ++nFixed;
        if (w > worstFixed) { worstFixed = w; which = juce::String (dMs, 0) + " ms"; }
        std::printf ("    Sam's bus, fixed %4.1f ms: notes pulled %.2f dB to one side on average\n", dMs, w);
    }
    check (autoSplit < sumFixed / nFixed, "picked delay " + f2 (p->autoDelayMs.load()) + " ms: notes pulled " + f2 (autoSplit)
           + " dB on average (fixed delays: " + f2 (sumFixed / nFixed) + " dB average, worst " + f2 (worstFixed) + " at " + which + ")");
}

// ── 4. State, gate, allocations, CPU ────────────────────────────────────────
static void stateTests()
{
    std::printf ("\n== State ==\n");
    auto p = makeProc (hz::LicenceInfo::pro);
    setParam (*p, "amount", 62.0f); setParam (*p, "splitAuto", 0.0f); setParam (*p, "split", 180.0f); setParam (*p, "highEnd", 1.0f);
    run (*p, monoSynth (3), (int) (3 * SR));
    juce::MemoryBlock mb; p->getStateInformation (mb);
    auto q = makeProc (hz::LicenceInfo::pro);
    q->setStateInformation (mb.getData(), (int) mb.getSize());
    check (std::abs (q->apvts.getRawParameterValue ("amount")->load() - 62.0f) < 0.01f && q->apvts.getRawParameterValue ("splitAuto")->load() < 0.5f
           && std::abs (q->apvts.getRawParameterValue ("split")->load() - 180.0f) < 0.6f && q->apvts.getRawParameterValue ("highEnd")->load() > 0.5f,
           "settings come back");
    check (std::abs (q->autoDelayMs.load() - p->autoDelayMs.load()) < 0.01f, "the picked delay comes back (" + f2 (q->autoDelayMs.load()) + " ms)");
}

static void gateTests()
{
    std::printf ("\n== Free / upgrade gate ==\n");
    auto src = drumsBass (4);
    auto render = [&] (int lic, std::function<void (APP&)> set)
    {
        auto p = makeProc (lic); if (set) set (*p);
        return run (*p, src, src.getNumSamples());
    };
    auto same = [] (const Buf& a, const Buf& b)
    {
        double d = 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < a.getNumSamples(); ++i) d = std::max (d, (double) std::abs (a.getSample (c, i) - b.getSample (c, i)));
        return d < 1.0e-6;
    };
    const auto base = render (hz::LicenceInfo::none, nullptr);
    check (same (base, render (hz::LicenceInfo::none, [] (APP& p) { setParam (p, "splitAuto", 0.0f); setParam (p, "split", 250.0f); })), "free: a manual split plays as AUTO");
    check (same (base, render (hz::LicenceInfo::trialExpired, [] (APP& p) { setParam (p, "highEnd", 1.0f); })), "trial ended: HIGH END plays as off");
    check (! same (base, render (hz::LicenceInfo::trial, [] (APP& p) { setParam (p, "highEnd", 1.0f); })), "trial: HIGH END plays");
    check (! same (base, render (hz::LicenceInfo::pro, [] (APP& p) { setParam (p, "splitAuto", 0.0f); setParam (p, "split", 250.0f); })), "upgrade: the manual split plays");
    auto p = makeProc (hz::LicenceInfo::none);
    setParam (*p, "highEnd", 1.0f);
    check (p->usesUpgradeSettings(), "free: a HIGH END session is flagged as using upgrade settings");
}

static void allocationTests()
{
    std::printf ("\n== No allocations in processBlock + CPU ==\n");
    auto p = makeProc (hz::LicenceInfo::pro);
    Buf b (2, BS); juce::MidiBuffer m; juce::Random r (3);
    allocCount = 0;
    for (int k = 0; k < 1200; ++k)
    {
        if (k == 200) setParam (*p, "highEnd", 1.0f);
        if (k == 300) { setParam (*p, "splitAuto", 0.0f); setParam (*p, "split", 200.0f); }
        if (k == 400) setParam (*p, "original", 1.0f);
        if (k == 500) { setParam (*p, "original", 0.0f); setParam (*p, "monoListen", 1.0f); }
        if (k == 600) setParam (*p, "monoBass", 0.0f);
        if (k == 700) setParam (*p, "amount", 100.0f);
        for (int c = 0; c < 2; ++c) for (int s = 0; s < BS; ++s) b.setSample (c, s, (r.nextFloat() * 0.4f - 0.2f) * (c == 0 ? 1.0f : 0.7f));
        countAllocs = true; p->processBlock (b, m); countAllocs = false;
        if (k % 40 == 39) p->runAnalysisNow();
    }
    check (allocCount.load() == 0, "every setting change + delay changes: " + juce::String (allocCount.load()) + " allocations");

    auto q = makeProc (hz::LicenceInfo::pro);
    setParam (*q, "highEnd", 1.0f);
    auto src = drumsBass (10);
    run (*q, src, (int) (2 * SR));
    double ms = 0; const int blocks = (int) (10 * SR / BS);
    for (int k = 0; k < blocks; ++k)
    {
        for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, src, c, (k * BS) % (src.getNumSamples() - BS), BS);
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        q->processBlock (b, m);
        ms += juce::Time::getMillisecondCounterHiRes() - t0;
    }
    const double cpu = 100.0 * ms / 10000.0;
    double tA = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 20; ++i) { run (*q, src, BS * 2); q->runAnalysisNow(); }
    const double an = (juce::Time::getMillisecondCounterHiRes() - tA) / 20.0;
    std::printf ("  audio thread: %.3f %% of one core (44.1 kHz, 512, stereo); analysis pass: %.2f ms every 0.5 s (%.2f %% of a background core)\n", cpu, an, an / 5.0);
    check (cpu < 1.0, "CPU under 1 % of one core (" + f2 (cpu) + " %)");
}

// ── 5. Editor + UI snapshots ─────────────────────────────────────────────────
static juce::Button* findButton (juce::Component& c, const juce::String& t)
{
    for (auto* ch : c.getChildren())
    {
        if (auto* b = dynamic_cast<juce::Button*> (ch)) if (b->getButtonText() == t && b->isVisible()) return b;
        if (auto* r = findButton (*ch, t)) return r;
    }
    return nullptr;
}
static void editorTests()
{
    std::printf ("\n== Editor ==\n");
    auto p = makeProc (hz::LicenceInfo::none);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    int tips = 0, items = 0;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            const bool inPanel = dynamic_cast<hzui::ProPanel*> (ch->getParentComponent()) != nullptr;
            if (auto* b = dynamic_cast<juce::Button*> (ch)) { ++items; if (b->getTooltip().isNotEmpty() || ! b->isVisible() || inPanel) ++tips; }
            if (auto* s = dynamic_cast<juce::Slider*> (ch)) { ++items; if (s->getTooltip().isNotEmpty()) ++tips; }
            walk (*ch);
        }
    };
    walk (*ed);
    check (tips == items, "every key and dial has a tooltip (" + juce::String (tips) + " / " + juce::String (items) + ")");
    if (auto* b = findButton (*ed, "HIGH END")) { b->triggerClick(); hztest::pump (200); }
    bool panelUp = false;
    for (auto* c : ed->getChildren()) if (auto* pp = dynamic_cast<hzui::ProPanel*> (c)) panelUp = pp->isVisible();
    check (panelUp && p->apvts.getRawParameterValue ("highEnd")->load() < 0.5f, "free: the locked HIGH END key opens the upgrade card");
    if (auto* b = findButton (*ed, "MONO")) { b->triggerClick(); hztest::pump (50); }
    check (p->apvts.getRawParameterValue ("monoListen")->load() > 0.5f, "free: MONO key works");
    check (findButton (*ed, "UPGRADE") != nullptr, "the licence button reads UPGRADE");
}

static void snapshots (const juce::File& outDir, const juce::File& srcDir)
{
    std::printf ("\n== UI snapshots ==\n");
    Buf music = drumsBass (8);
    for (auto& f : srcDir.findChildFiles (juce::File::findFiles, false, "*mix*.wav")) { music = readWav (f, 10.0); break; }
    Buf synth = monoSynth (8);
    auto snap = [&] (const char* name, int licKind, std::function<void (APP&)> setup, const Buf& src, bool play = true, const char* panel = nullptr)
    {
        auto p = makeProc (licKind);
        if (setup) setup (*p);
        if (play) run (*p, src, (int) (3.0 * SR));
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        for (int i = 0; i < 40; ++i)
        {
            if (auto* t = dynamic_cast<juce::Timer*> (ed.get())) t->timerCallback();
            if (play)
            {
                const int seg = (int) (SR / 30);
                Buf part (2, seg); for (int c = 0; c < 2; ++c) part.copyFrom (c, 0, src, c, ((int) (3.0 * SR) + i * seg) % (src.getNumSamples() - seg), seg);
                run (*p, part, seg);
            }
        }
        if (panel != nullptr) for (auto* c : ed->getChildren()) if (auto* pp = dynamic_cast<hzui::ProPanel*> (c)) pp->show (panel);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
        juce::FileOutputStream fo (outDir.getChildFile (name)); fo.setPosition (0); fo.truncate();
        juce::PNGImageFormat().writeImageToStream (img, fo);
        std::printf ("  %s\n", name);
    };
    snap ("ui-1-new-press-play.png", hz::LicenceInfo::none, nullptr, music, false);
    snap ("ui-2-free-mix-default.png", hz::LicenceInfo::none, nullptr, music);
    snap ("ui-3-mono-synth-made-wide.png", hz::LicenceInfo::none, [] (APP& p) { setParam (p, "amount", 60.0f); }, synth);
    snap ("ui-4-upgrade-high-end-manual-split.png", hz::LicenceInfo::pro, [] (APP& p) { setParam (p, "highEnd", 1.0f); setParam (p, "splitAuto", 0.0f); setParam (p, "split", 150.0f); setParam (p, "amount", 80.0f); }, music);
    snap ("ui-5-already-wide.png", hz::LicenceInfo::pro, [] (APP& p) { setParam (p, "amount", 50.0f); }, wideAlready (8));
    snap ("ui-6-original.png", hz::LicenceInfo::pro, [] (APP& p) { setParam (p, "original", 1.0f); }, music);
    snap ("ui-7-mono-listen.png", hz::LicenceInfo::pro, [] (APP& p) { setParam (p, "monoListen", 1.0f); }, music);
    snap ("ui-8-upgrade-card.png", hz::LicenceInfo::none, nullptr, music, true, "HIGH END IS PART OF THE UPGRADE");
    snap ("ui-9-trial-ended.png", hz::LicenceInfo::trialExpired, nullptr, music);
}

// ── Render a file (A/B material, deterministic analysis) ─────────────────────
static int renderFile (const juce::File& in, const juce::File& out, float amount, bool highEnd, bool monoBass)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (in));
    if (rd == nullptr) { std::printf ("can't read %s\n", in.getFullPathName().toRawUTF8()); return 1; }
    SR = rd->sampleRate;
    Buf src (2, (int) rd->lengthInSamples); rd->read (&src, 0, src.getNumSamples(), 0, true, true);
    auto p = makeProc (hz::LicenceInfo::pro, SR);
    setParam (*p, "amount", amount); setParam (*p, "highEnd", highEnd ? 1.0f : 0.0f); setParam (*p, "monoBass", monoBass ? 1.0f : 0.0f);
    // the plugin has been playing this sound before the bounce starts (like a host): one pass to settle, then render
    run (*p, src, juce::jmin (src.getNumSamples(), (int) (4.0 * SR)));
    auto y = run (*p, src, src.getNumSamples());
    out.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (out), SR, 2, 32, {}, 0));
    w->writeFromAudioSampleBuffer (y, 0, y.getNumSamples());
    std::printf ("delay %.2f ms split %.0f Hz g %.2f k %.3f\n", p->autoDelayMs.load(), p->mSplit.load(), p->mG.load(), p->mK.load());
    return 0;
}

// ── 3D promo take (Blender): every change a real press or dial turn on the real editor ──
//   AutoWidthTest promo3d <outdir> <mono.wav> <bpm>
// A mono synth at AMOUNT 0; AMOUNT turned up (it gets wide); MONO (the fold is the dry mono); ORIGINAL A/B; tail.
static int promo3dTake (char** argv)
{
    const juce::File od { juce::String (argv[2]) };
    double rate = 48000.0;
    auto src = promo3d::load (juce::File (juce::String::fromUTF8 (argv[3])), rate);
    const double bpm = juce::String (argv[4]).getDoubleValue();
    if (src.getNumSamples() == 0 || bpm <= 0.0) return 1;
    SR = rate;
    const double bar = 240.0 / bpm;
    const double amtAt = 1.5 * bar, monoAt = 4.0 * bar, stereoAt = 5.0 * bar, origAt = 6.0 * bar, withAt = 7.0 * bar;
    const double stopAt = 7.5 * bar, seconds = stopAt + 3.4;
    const int len = (int) std::ceil ((seconds + 1.0) * rate);
    auto input = promo3d::loopTo (src, len);

    auto pp = makeProc (hz::LicenceInfo::pro, rate, 256);
    auto& p = *pp;
    setParam (p, "amount", 0.0f);
    promo3d::Head head; head.bpm = bpm;
    p.setPlayHead (&head);
    // it has heard the sound once before the take starts (the analysis settles), like a host that's been playing
    run (p, src, juce::jmin (src.getNumSamples(), (int) (4.0 * rate)), 256);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());

    promo3d::Job job;
    job.proc = &p; job.editor = ed.get(); job.input = &input; job.sr = rate; job.block = 256; job.bpm = bpm;
    job.seconds = seconds; job.stopAt = stopAt;
    job.accent = juce::Colour (0xff3cc8e8);
    job.outDir = od;
    auto* amount = promo3d::findKnob (*ed, p, "amount");
    auto* mono = promo3d::find (*ed, "MONO");
    auto* orig = promo3d::find (*ed, "ORIGINAL");
    if (amount == nullptr || mono == nullptr || orig == nullptr) { std::printf ("promo3d: AMOUNT / MONO / ORIGINAL not found\n"); return 1; }
    job.events.push_back ({ 0.0, nullptr, 0, 0, "A mono synth. AMOUNT at 0." });
    job.events.push_back ({ amtAt, amount, 70.0, 1.4, "Turn AMOUNT up. It gets wide." });
    job.events.push_back ({ monoAt, mono, 0, 0, "MONO: it folds back to the dry sound." });
    job.events.push_back ({ stereoAt, mono, 0, 0, "Back to stereo." });
    job.events.push_back ({ origAt, orig, 0, 0, "ORIGINAL: without it." });
    job.events.push_back ({ withAt, orig, 0, 0, "With it. Same loudness, just wider." });
    juce::int64 lastA = 0;
    job.atBlock = [&] (juce::int64 pos)
    {
        head.ppq = (double) pos / rate * bpm / 60.0; head.samples = pos;
        if (pos - lastA >= (juce::int64) (0.5 * rate)) { p.runAnalysisNow(); lastA = pos; }
    };
    return promo3d::run (job) ? 0 : 1;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String mode = argc > 1 ? juce::String (argv[1]) : juce::String();
    const juce::File srcDir (hztest::env ("AUTOWIDTH_SOURCES").isNotEmpty() ? hztest::env ("AUTOWIDTH_SOURCES") : juce::String ("/nonexistent"));
    if (mode == "promo3d" && argc > 4) return promo3dTake (argv);
    if (mode == "render" && argc > 4)
        return renderFile (juce::File (juce::String::fromUTF8 (argv[2])), juce::File (juce::String::fromUTF8 (argv[3])), (float) juce::String (argv[4]).getDoubleValue(),
                           argc > 5 && juce::String (argv[5]) == "1", ! (argc > 6 && juce::String (argv[6]) == "0"));
    if (mode == "ui" && argc > 2) { const juce::File d { juce::String (argv[2]) }; d.createDirectory(); snapshots (d, srcDir); return 0; }
    const juce::File outDir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    outDir.createDirectory();
    const juce::String only = argc > 2 ? juce::String (argv[2]) : juce::String();
    auto want = [&] (const char* n) { return only.isEmpty() || only.contains (n); };
    if (want ("mono"))   monoTests (srcDir);
    if (want ("width"))  widthTests();
    if (want ("delay"))  delayTests();
    if (want ("state"))  stateTests();
    if (want ("gate"))   gateTests();
    if (want ("alloc"))  allocationTests();
    if (want ("editor")) editorTests();
    if (want ("ui"))     snapshots (outDir, srcDir);
    std::printf ("\n== Licence keys ==\n");
    if (hztest::env ("HZ_KEY_PRO").isNotEmpty() && hztest::env ("HZ_TEST_SERVER").isNotEmpty())
    {
        hztest::runLicenceTests<APP> (asw::licenceProduct, [] (APP& p) { return p.upgraded.load(); });
        failures += hztest::failures;
    }
    else std::printf ("  (skipped: the test keys + activation test server aren't in the environment)\n");
    std::printf ("\n%s: %d failure(s)\n", failures == 0 ? "ALL PASS" : "FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
