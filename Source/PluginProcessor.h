#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <vector>
#include "Features.h"
#include "WidthEngine.h"
#include "Licence/Licence.h"

// AutoWidth: a wider sound that still translates in mono. The mid is never touched; the width comes from the
// sound's own side (raised) and a width bus (a delayed copy of the mid, + left / - right) that cancels in mono.
//  Free: AMOUNT + AUTO (safe width, the bus delay picked for the sound), MONO BASS (auto split), MONO, ORIGINAL.
//  Upgrade (key or 7-day trial): set the mono-bass split yourself, HIGH END. The split lives in Features.h (asw::gate).
class AutoWidthAudioProcessor : public juce::AudioProcessor
{
public:
    AutoWidthAudioProcessor();
    ~AutoWidthAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "AutoWidth"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.03; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // ── Licence ─────────────────────────────────────────────────────────────
    hz::Licence licence { asw::licenceProduct };
    hz::LicenceInfo licenceInfo;                 // message thread
    std::atomic<bool> upgraded { false };
    std::atomic<int> licenceVersion { 0 };
    void setLicenceInfo (const hz::LicenceInfo& i) { licenceInfo = i; upgraded.store (i.unlocked()); ++licenceVersion; }
    std::unique_ptr<hz::LicenceWatcher> licenceWatcher;
    bool usesUpgradeSettings() const;

    // ── What actually runs, after the free / upgrade gate ──
    struct Effective
    {
        float amount = 0.35f, splitHz = 120.0f;
        bool monoBass = true, splitAuto = true, highEnd = false, monoListen = false, original = false;
    };
    Effective resolve (bool up) const;
    Effective resolve() const { return resolve (upgraded.load()); }

    // ── Analysis (background thread): the bus delay + the auto split ──
    bool runAnalysisNow();                       // tests: one analysis pass on this thread
    bool manualAnalysis = false;                 // tests: no background thread work
    std::atomic<float> autoDelayMs { 9.0f }, autoSplitHz { 120.0f };
    std::atomic<int> analysisCount { 0 };

    // ── Meters for the editor ─────────────────────────────────────────────
    std::atomic<float> mCorrIn { 1 }, mCorrOut { 1 }, mSideMidIn { -100 }, mSideMidOut { -100 }, mG { 1 }, mK { 0 };
    std::atomic<float> mEnergyGain { 0 }, mSplit { 120 }, mDelay { 9 }, mLevel { 0 }, mMonoNullDb { -200 };
    static constexpr int scopeSize = 4096;
    std::array<std::atomic<float>, scopeSize> scopeM, scopeSIn, scopeSOut;   // base rate
    std::atomic<int> scopeWrite { 0 };
    double getRate() const { return sr; }

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    friend class WidthWorker;
    void analyse();

    std::atomic<float>* pAmount = nullptr; std::atomic<float>* pMonoBass = nullptr; std::atomic<float>* pSplitAuto = nullptr;
    std::atomic<float>* pSplit = nullptr; std::atomic<float>* pHighEnd = nullptr; std::atomic<float>* pMono = nullptr;
    std::atomic<float>* pOriginal = nullptr;

    double sr = 44100.0;
    int maxBlock = 512;
    asw::Engine engine;
public:
    int engineLatency() const { return engine.latency(); }
private:
    juce::AudioBuffer<float> dry;
    float splitCur = 120.0f;
    float origFade = 0.0f, origStep = 0.001f, matchCur = 1.0f, matchCoef = 0.999f;
    float monoFade = 0.0f;

    // analysis
    std::unique_ptr<juce::Thread> worker;
    juce::dsp::FFT fft { 12 };
    std::vector<float> fftBuf, window, power;
    bool powerValid = false;
    int lastAnalysedWrite = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoWidthAudioProcessor)
};
