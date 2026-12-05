#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

using namespace asw;

// Background thread: every 0.5 s, the spectrum of the mid -> the bus delay and the auto split.
class WidthWorker : public juce::Thread
{
public:
    explicit WidthWorker (AutoWidthAudioProcessor& p) : juce::Thread ("AutoWidth analysis"), proc (p) {}
    void run() override
    {
        while (! threadShouldExit())
        {
            wait (500);
            if (! threadShouldExit() && ! proc.manualAnalysis) proc.analyse();
        }
    }
private:
    AutoWidthAudioProcessor& proc;
};

AutoWidthAudioProcessor::AutoWidthAudioProcessor()
    : AudioProcessor (BusesProperties()
          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "AutoWidthState", createParameterLayout())
{
    pAmount    = apvts.getRawParameterValue ("amount");
    pMonoBass  = apvts.getRawParameterValue ("monoBass");
    pSplitAuto = apvts.getRawParameterValue ("splitAuto");
    pSplit     = apvts.getRawParameterValue ("split");
    pHighEnd   = apvts.getRawParameterValue ("highEnd");
    pMono      = apvts.getRawParameterValue ("monoListen");
    pOriginal  = apvts.getRawParameterValue ("original");
    for (auto* arr : { &scopeM, &scopeSIn, &scopeSOut }) for (auto& a : *arr) a.store (0.0f);

    const int N = 1 << 12;
    fftBuf.assign ((size_t) N * 2, 0.0f); window.resize ((size_t) N); power.assign ((size_t) N / 2, 0.0f);
    for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * i / N);

    setLicenceInfo (licence.check());
    licenceWatcher = std::make_unique<hz::LicenceWatcher> (licence, licenceInfo, [this] (const hz::LicenceInfo& i) { setLicenceInfo (i); });
    worker = std::make_unique<WidthWorker> (*this);
    worker->startThread (juce::Thread::Priority::low);
}

AutoWidthAudioProcessor::~AutoWidthAudioProcessor()
{
    worker->signalThreadShouldExit();
    worker->notify();
    worker->stopThread (5000);
}

juce::AudioProcessorValueTreeState::ParameterLayout AutoWidthAudioProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto id = [] (const char* s) { return ParameterID { s, 1 }; };
    auto pct = AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)); });
    l.add (std::make_unique<AudioParameterFloat> (id ("amount"), "Amount", NormalisableRange<float> (0.0f, 100.0f, 0.1f), asw::defaultAmount, pct));
    l.add (std::make_unique<AudioParameterBool> (id ("monoBass"), "Mono bass", true));
    l.add (std::make_unique<AudioParameterBool> (id ("splitAuto"), "Auto split", true));
    l.add (std::make_unique<AudioParameterFloat> (id ("split"), "Mono below", NormalisableRange<float> (40.0f, 300.0f, 1.0f, 0.5f), 120.0f,
               AudioParameterFloatAttributes().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)); })));
    l.add (std::make_unique<AudioParameterBool> (id ("highEnd"), "High end", false));
    l.add (std::make_unique<AudioParameterBool> (id ("monoListen"), "Mono", false));
    l.add (std::make_unique<AudioParameterBool> (id ("original"), "Original", false));
    return l;
}

bool AutoWidthAudioProcessor::usesUpgradeSettings() const
{
    using namespace asw::gate;
    return (upgradeManualBass && pSplitAuto->load() < 0.5f) || (upgradeHighEnd && pHighEnd->load() > 0.5f);
}

AutoWidthAudioProcessor::Effective AutoWidthAudioProcessor::resolve (bool up) const
{
    using namespace asw::gate;
    Effective e;
    e.amount     = juce::jlimit (0.0f, 1.0f, pAmount->load() / 100.0f);
    e.monoBass   = pMonoBass->load() > 0.5f;
    e.splitAuto  = ! ((up || ! upgradeManualBass) && pSplitAuto->load() < 0.5f);
    e.splitHz    = e.splitAuto ? autoSplitHz.load() : pSplit->load();
    e.highEnd    = (up || ! upgradeHighEnd) && pHighEnd->load() > 0.5f;
    e.monoListen = pMono->load() > 0.5f;
    e.original   = pOriginal->load() > 0.5f;
    return e;
}

void AutoWidthAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    maxBlock = juce::jmax (1, samplesPerBlock);
    engine.prepare (sr, maxBlock);
    dry.setSize (2, maxBlock, false, true, true);
    origStep = (float) (1.0 / (0.025 * sr));
    matchCoef = (float) std::exp (-1.0 / (0.5 * sr));
    splitCur = resolve().splitHz;
    setLatencySamples (engine.latency());   // the linear-phase bass split (~11 ms), constant
}

void AutoWidthAudioProcessor::reset()
{
    engine.reset();
    origFade = pOriginal->load() > 0.5f ? 1.0f : 0.0f;
}

bool AutoWidthAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo()) return false;   // a widener needs two channels out
    const auto in = layouts.getMainInputChannelSet();
    return in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void AutoWidthAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int inCh = getTotalNumInputChannels(), n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n == 0) return;
    if (inCh == 1) buffer.copyFrom (1, 0, buffer, 0, 0, n);
    const auto e = resolve();

    // the split glides (no jumps when AUTO moves it): at most 60 Hz per second
    const float maxStep = 60.0f * (float) n / (float) sr;
    splitCur += juce::jlimit (-maxStep, maxStep, e.splitHz - splitCur);

    asw::Settings s;
    s.amount = e.amount; s.monoBass = e.monoBass; s.splitHz = splitCur; s.highEnd = e.highEnd; s.delayMs = autoDelayMs.load();

    for (int pos = 0; pos < n; pos += maxBlock)
    {
        const int k = juce::jmin (maxBlock, n - pos);
        float* L = buffer.getWritePointer (0, pos);
        float* R = buffer.getWritePointer (1, pos);
        engine.process (L, R, k, s, true, dry.getWritePointer (0), dry.getWritePointer (1));   // dry = the input, same delay
        int w = scopeWrite.load (std::memory_order_relaxed);
        {
            const float* il = dry.getReadPointer (0); const float* ir = dry.getReadPointer (1);
            for (int i = 0; i < k; ++i)
            {
                scopeM[(size_t) ((w + i) & (scopeSize - 1))].store (0.5f * (il[i] + ir[i]), std::memory_order_relaxed);
                scopeSIn[(size_t) ((w + i) & (scopeSize - 1))].store (0.5f * (il[i] - ir[i]), std::memory_order_relaxed);
            }
        }
        const float target = asw::dbToGain (juce::jlimit (-6.0f, 6.0f, engine.meters.energyGainDb));   // energy dB -> amplitude: the same dB
        float nullMax = 0.0f;
        const float* dl = dry.getReadPointer (0); const float* dr = dry.getReadPointer (1);
        for (int i = 0; i < k; ++i)
        {
            // the proof, live: the mono fold of what comes out vs the dry mono
            nullMax = std::max (nullMax, std::abs ((L[i] + R[i]) - (dl[i] + dr[i])) * 0.5f);
            matchCur = target + matchCoef * (matchCur - target);
            const float want = e.original ? 1.0f : 0.0f;
            if (origFade != want) origFade = want > origFade ? std::min (want, origFade + origStep) : std::max (want, origFade - origStep);
            if (origFade > 0.0f)
            {
                // ORIGINAL: the dry sound, brought to the same loudness as the widened one (a fair A/B)
                L[i] += origFade * (dl[i] * matchCur - L[i]);
                R[i] += origFade * (dr[i] * matchCur - R[i]);
            }
            const float mw = e.monoListen ? 1.0f : 0.0f;
            if (monoFade != mw) monoFade = mw > monoFade ? std::min (mw, monoFade + origStep) : std::max (mw, monoFade - origStep);
            if (monoFade > 0.0f)
            {
                const float m = 0.5f * (L[i] + R[i]);
                L[i] += monoFade * (m - L[i]); R[i] += monoFade * (m - R[i]);
            }
            scopeSOut[(size_t) ((w + i) & (scopeSize - 1))].store (0.5f * (L[i] - R[i]), std::memory_order_relaxed);
        }
        scopeWrite.store ((w + k) & (scopeSize - 1), std::memory_order_relaxed);
        float lev = 0.0f; for (int i = 0; i < k; ++i) lev = std::max (lev, std::abs (dl[i]) + std::abs (dr[i]));
        if (! e.original && ! e.monoListen)
        {
            const float nDb = lev > 1.0e-4f ? asw::gainToDb (nullMax / (0.5f * lev) + 1.0e-12f) : -200.0f;
            mMonoNullDb.store (lev > 1.0e-4f ? std::max (nDb, mMonoNullDb.load() - 1.0f) : mMonoNullDb.load());
        }
        mLevel.store (0.5f * lev);
    }
    const auto& m = engine.meters;
    mCorrIn.store (m.corrIn); mCorrOut.store (m.corrOut); mSideMidIn.store (m.sideMidInDb); mSideMidOut.store (m.sideMidOutDb);
    mG.store (m.g); mK.store (m.k); mEnergyGain.store (m.energyGainDb); mSplit.store (splitCur); mDelay.store (s.delayMs);
}

// ── Analysis: an averaged spectrum of the mid -> the bus delay (with hysteresis) and the auto split ──
void AutoWidthAudioProcessor::analyse() { runAnalysisNow(); }

bool AutoWidthAudioProcessor::runAnalysisNow()
{
    const int N = 1 << 12;
    const int w = scopeWrite.load();
    if (w == lastAnalysedWrite) return false;
    lastAnalysedWrite = w;
    double e = 0;
    std::fill (fftBuf.begin(), fftBuf.end(), 0.0f);
    for (int i = 0; i < N; ++i)
    {
        const float x = scopeM[(size_t) ((w - N + i + scopeSize * 2) & (scopeSize - 1))].load (std::memory_order_relaxed);
        fftBuf[(size_t) i] = x * window[(size_t) i];
        e += (double) x * x;
    }
    if (e / N < 1.0e-8) return false;   // silence: keep what we have
    fft.performFrequencyOnlyForwardTransform (fftBuf.data());
    for (int i = 0; i < N / 2; ++i)
    {
        const float p = fftBuf[(size_t) i] * fftBuf[(size_t) i];
        power[(size_t) i] = powerValid ? 0.6f * power[(size_t) i] + 0.4f * p : p;
    }
    powerValid = true;
    const double binHz = sr / N;
    const float split = asw::Picker::pickSplitHz (power, binHz);
    autoSplitHz.store (split);
    const float cur = autoDelayMs.load();
    const auto bins = asw::Picker::binsFor (power, binHz, split);
    const float best = asw::Picker::pickDelayMs (bins);
    // only move when clearly better (no hopping between near-equal delays)
    if (asw::Picker::costOf (bins, best) < asw::Picker::costOf (bins, cur) - 0.03f)
        autoDelayMs.store (best);
    ++analysisCount;
    return true;
}

void AutoWidthAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("delayMs", autoDelayMs.load(), nullptr);
    state.setProperty ("autoSplit", autoSplitHz.load(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void AutoWidthAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (! xml || ! xml->hasTagName (apvts.state.getType())) return;
    auto tree = juce::ValueTree::fromXml (*xml);
    // a saved session starts with the delay and split it had (they keep adapting from there)
    autoDelayMs.store (juce::jlimit (asw::minDelayMs, asw::maxDelayMs, (float) (double) tree.getProperty ("delayMs", 9.0)));
    autoSplitHz.store (juce::jlimit (asw::autoSplitMin, asw::autoSplitMax, (float) (double) tree.getProperty ("autoSplit", 120.0)));
    apvts.replaceState (tree);
}

juce::AudioProcessorEditor* AutoWidthAudioProcessor::createEditor() { return new AutoWidthAudioProcessorEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AutoWidthAudioProcessor(); }
