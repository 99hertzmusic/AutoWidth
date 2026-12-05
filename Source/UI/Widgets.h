#pragma once
// 99Hertz plugin widgets shared by AutoWidth, AutoDeEss and AutoCheck (keep this file identical across them).
// ParamKey: a lit key bound to a bool parameter. Dial: a knurled dial that can be padlocked.
// ProPanel: the upgrade card (what the upgrade adds, 7-day trial, paste a key, activate / move this computer).
// The look itself (colours, fonts, the LookAndFeel with the family menus) lives in Look.h.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include "../Licence/Licence.h"

namespace hzui
{
// One lamp key bound to a bool parameter. A locked key opens the upgrade panel instead.
class ParamKey : public juce::TextButton
{
public:
    ParamKey (juce::RangedAudioParameter& param, const juce::String& label);
    void setLocked (bool l);
    void showValue (bool on);                         // the value that actually runs
    std::function<void()> onLockedClick;
    bool locked = false;
private:
    void clicked() override;
    juce::ParameterAttachment attachment;
    bool value = false;
};

// Dial that can be padlocked: a click on a locked dial opens the upgrade panel instead of turning it.
class Dial : public juce::Slider
{
public:
    bool locked = false;
    std::function<void()> onLockedClick;
    void mouseDown (const juce::MouseEvent& e) override        { if (locked) { if (onLockedClick) onLockedClick(); return; } Slider::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override        { if (! locked) Slider::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override          { if (! locked) Slider::mouseUp (e); }
    void mouseDoubleClick (const juce::MouseEvent& e) override { if (! locked) Slider::mouseDoubleClick (e); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { if (! locked) Slider::mouseWheelMove (e, w); }
    void setLockedShown (bool l) { locked = l; getProperties().set ("locked", l); repaint(); }
};

// What the panel needs from the plugin.
struct LicenceHost
{
    const hz::Licence* licence = nullptr;
    std::function<hz::LicenceInfo()> info;                     // current licence (message thread)
    std::function<void (const hz::LicenceInfo&)> setInfo;      // store a new one
    juce::String title;        // "AUTOWIDTH"
    juce::StringArray features;  // up to 4 lines of what the upgrade adds
    juce::String buyUrl;
};

// Upgrade panel: what the upgrade adds, start the 7-day trial, paste a key, or get it.
class ProPanel : public juce::Component
{
public:
    explicit ProPanel (LicenceHost host);
    void show (const juce::String& reason);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;   // click outside the card closes it
    void licenceChanged();
    std::function<void()> onLicenceChanged;
    void setMessage (const juce::String& text, bool isError);
private:
    void refresh();
    void licenceResult (const juce::String& error, const juce::String& okMessage);
    juce::Rectangle<int> card() const;
    LicenceHost host;
    juce::String reason, message;
    bool messageIsError = false, busy = false;
    juce::TextEditor emailBox, keyBox;
    juce::ToggleButton subscribe { "Send me tips and offers" };
    juce::TextButton trialButton { "START 7-DAY FREE TRIAL" }, unlockButton { "UNLOCK" },
                     buyButton { "GET THE UPGRADE" }, closeButton { "CLOSE" },
                     activateButton { "ACTIVATE THIS COMPUTER" }, moveButton { "MOVE TO ANOTHER COMPUTER" };
};
} // namespace hzui
