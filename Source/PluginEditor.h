#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"
#include "UI/Widgets.h"

namespace hzui { class HardwareLookAndFeel; }

// The one big screen: the stereo picture (vectorscope, in grey / out lit) | width by frequency (the mono-bass zone,
// the safe limit, in vs out) | correlation in / out and the live mono fold-down check.
class WidthDisplay : public juce::Component, public juce::TooltipClient
{
public:
    explicit WidthDisplay (AutoWidthAudioProcessor& p);
    void paint (juce::Graphics&) override;
    juce::String getTooltip() override;
    void mouseMove (const juce::MouseEvent&) override { lastMouse = getMouseXYRelative(); }
    void tick();
    juce::Rectangle<int> scopeArea() const { return { 0, 0, 250, getHeight() }; }
    juce::Rectangle<int> meterArea() const { return { getWidth() - 220, 0, 220, getHeight() }; }
    juce::Rectangle<int> freqArea() const  { return { 250, 0, getWidth() - 470, getHeight() }; }
    AutoWidthAudioProcessor::Effective eff;
private:
    void paintScope (juce::Graphics&, juce::Rectangle<float>);
    void paintFreq (juce::Graphics&, juce::Rectangle<float>);
    void paintMeters (juce::Graphics&, juce::Rectangle<float>);
    AutoWidthAudioProcessor& proc;
    juce::dsp::FFT fft { 11 };
    std::vector<float> win, bM, bSi, bSo;
    static constexpr int bands = 72;
    std::array<float, bands> wIn {}, wOut {}, lvl {};
    static constexpr int pts = 900;
    std::array<float, pts> sx {}, sy {}, ix {}, iy {};
    float scopeScale = 1.0f, corrIn = 1, corrOut = 1, sideGain = 0;
    juce::Point<int> lastMouse;
};

class AutoWidthAudioProcessorEditor : public juce::AudioProcessorEditor, public juce::Timer
{
public:
    explicit AutoWidthAudioProcessorEditor (AutoWidthAudioProcessor&);
    ~AutoWidthAudioProcessorEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void timerCallback() override;
    void openPro (const juce::String& reason) { proPanel.show (reason); }

private:
    void updateLocks();
    AutoWidthAudioProcessor& proc;
    std::unique_ptr<hzui::HardwareLookAndFeel> laf;
    juce::TooltipWindow tooltips { this, 500 };
    WidthDisplay display;
    hzui::ParamKey monoBassKey, splitAutoKey, highKey, monoKey, originalKey;
    hzui::Dial amount, split;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> amountAtt, splitAtt;
    juce::TextButton licenceButton;
    hzui::ProPanel proPanel;
    juce::Image background;
    juce::Rectangle<int> ledArea, secAmount, secBass, secTop, secListen;
    juce::String ledLabel, ledText, ledRightLabel, ledRightText;
    bool ledWarn = false;
    int seenLicenceVersion = -1;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoWidthAudioProcessorEditor)
};
