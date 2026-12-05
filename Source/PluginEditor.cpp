// AutoWidth – UI (99Hertz hardware look)
#define HZ_ACCENT 0xff3cc8e8   // AutoWidth: wide-sky cyan
#include "PluginEditor.h"
#include "UI/Look.h"

using namespace hzui;

static juce::String amountWord (float pct)
{
    if (pct < 0.5f)  return "OFF";
    if (pct < 15.0f) return "A HINT";
    if (pct < 30.0f) return "A TOUCH WIDER";
    if (pct < 45.0f) return "OPEN";
    if (pct < 60.0f) return "WIDE";
    if (pct < 75.0f) return "VERY WIDE";
    if (pct < 90.0f) return "HUGE";
    return "AS WIDE AS IS SAFE";
}

// ── WidthDisplay ──────────────────────────────────────────────────────────────
WidthDisplay::WidthDisplay (AutoWidthAudioProcessor& p) : proc (p)
{
    const int N = 1 << 11;
    win.resize ((size_t) N); bM.resize ((size_t) N * 2); bSi.resize ((size_t) N * 2); bSo.resize ((size_t) N * 2);
    for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * i / N);
    wIn.fill (-60.0f); wOut.fill (-60.0f); lvl.fill (-100.0f);
}

void WidthDisplay::tick()
{
    const int N = 1 << 11, S = AutoWidthAudioProcessor::scopeSize;
    const int w = proc.scopeWrite.load();
    float peak = 1.0e-4f;
    for (int i = 0; i < pts; ++i)
    {
        const int idx = (w - pts + i + S * 2) % S;
        const float m = proc.scopeM[(size_t) idx].load (std::memory_order_relaxed);
        const float si = proc.scopeSIn[(size_t) idx].load (std::memory_order_relaxed);
        const float so = proc.scopeSOut[(size_t) idx].load (std::memory_order_relaxed);
        sx[(size_t) i] = so; sy[(size_t) i] = m; ix[(size_t) i] = si; iy[(size_t) i] = m;
        peak = std::max (peak, std::abs (m) + std::abs (so));
    }
    scopeScale += 0.15f * (1.0f / peak - scopeScale);
    for (int i = 0; i < N; ++i)
    {
        const int idx = (w - N + i + S * 2) % S;
        bM[(size_t) i]  = proc.scopeM[(size_t) idx].load (std::memory_order_relaxed) * win[(size_t) i];
        bSi[(size_t) i] = proc.scopeSIn[(size_t) idx].load (std::memory_order_relaxed) * win[(size_t) i];
        bSo[(size_t) i] = proc.scopeSOut[(size_t) idx].load (std::memory_order_relaxed) * win[(size_t) i];
    }
    std::fill (bM.begin() + N, bM.end(), 0.0f); std::fill (bSi.begin() + N, bSi.end(), 0.0f); std::fill (bSo.begin() + N, bSo.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform (bM.data());
    fft.performFrequencyOnlyForwardTransform (bSi.data());
    fft.performFrequencyOnlyForwardTransform (bSo.data());
    const double fs = proc.getRate();
    for (int b = 0; b < bands; ++b)
    {
        const double f0 = 30.0 * std::pow (18000.0 / 30.0, (double) b / bands), f1 = 30.0 * std::pow (18000.0 / 30.0, (double) (b + 1) / bands);
        const int i0 = juce::jlimit (1, N / 2, (int) (f0 / fs * N)), i1 = juce::jlimit (i0 + 1, N / 2 + 1, (int) (f1 / fs * N) + 1);
        double m = 0, si = 0, so = 0;
        for (int i = i0; i < i1; ++i) { m += bM[(size_t) i] * bM[(size_t) i]; si += bSi[(size_t) i] * bSi[(size_t) i]; so += bSo[(size_t) i] * bSo[(size_t) i]; }
        const float lv = (float) (10.0 * std::log10 ((m + si) / (i1 - i0) + 1.0e-12) - 54.0);
        lvl[(size_t) b] += 0.3f * (lv - lvl[(size_t) b]);
        if (m > 1.0e-9 * (i1 - i0))
        {
            wIn[(size_t) b]  += 0.25f * ((float) juce::jlimit (-60.0, 10.0, 10.0 * std::log10 (si / m + 1.0e-9)) - wIn[(size_t) b]);
            wOut[(size_t) b] += 0.25f * ((float) juce::jlimit (-60.0, 10.0, 10.0 * std::log10 (so / m + 1.0e-9)) - wOut[(size_t) b]);
        }
    }
    corrIn  += 0.2f * (proc.mCorrIn.load() - corrIn);
    corrOut += 0.2f * (proc.mCorrOut.load() - corrOut);
    sideGain += 0.2f * ((proc.mSideMidOut.load() - proc.mSideMidIn.load()) - sideGain);
    repaint();
}

juce::String WidthDisplay::getTooltip()
{
    const auto p = lastMouse;
    if (scopeArea().contains (p)) return "The stereo picture: up = mono, out to the sides = width. Grey is what comes in, lit is what comes out.";
    if (meterArea().contains (p)) return "Correlation (1 = mono, 0 = very wide, below 0 = falls apart in mono) and the mono fold-down check: what AutoWidth adds cancels in mono.";
    return "Width at each frequency, in (grey) and out (lit). The shaded lows stay mono. The dashed line is the safe limit AUTO keeps under.";
}

void WidthDisplay::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawScreen (g, r, 6.0f);
    paintScope (g, scopeArea().toFloat().reduced (14.0f, 12.0f));
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.fillRect ((float) scopeArea().getRight(), 14.0f, 1.0f, r.getHeight() - 28.0f);
    g.fillRect ((float) meterArea().getX(), 14.0f, 1.0f, r.getHeight() - 28.0f);
    paintFreq (g, freqArea().toFloat().reduced (16.0f, 14.0f));
    paintMeters (g, meterArea().toFloat().reduced (16.0f, 12.0f));
}

void WidthDisplay::paintScope (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setFont (Fonts::led (11.5f, 0.14f));
    glowText (g, "STEREO PICTURE", r.removeFromTop (14.0f), juce::Justification::centredLeft, Pal::accent.withAlpha (0.75f));
    auto sq = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight()));
    const auto c = sq.getCentre();
    const float R = sq.getWidth() * 0.47f;
    g.setColour (Pal::silkLo.withAlpha (0.25f));
    g.drawEllipse (c.x - R, c.y - R, 2 * R, 2 * R, 1.0f);
    g.drawLine (c.x, c.y - R, c.x, c.y + R, 1.0f);
    g.drawLine (c.x - R, c.y, c.x + R, c.y, 0.6f);
    g.setColour (Pal::silkLo.withAlpha (0.5f));
    g.drawLine (c.x - R * 0.707f, c.y - R * 0.707f, c.x + R * 0.707f, c.y + R * 0.707f, 0.5f);
    g.drawLine (c.x + R * 0.707f, c.y - R * 0.707f, c.x - R * 0.707f, c.y + R * 0.707f, 0.5f);
    g.setFont (Fonts::led (10.0f, 0.06f));
    g.drawText ("L", juce::Rectangle<float> (c.x - R * 0.78f - 6, c.y - R * 0.78f - 10, 12, 10), juce::Justification::centred);
    g.drawText ("R", juce::Rectangle<float> (c.x + R * 0.78f - 6, c.y - R * 0.78f - 10, 12, 10), juce::Justification::centred);
    g.drawText ("MONO", juce::Rectangle<float> (c.x - 20, sq.getY() - 2, 40, 10), juce::Justification::centred);
    const float sc = R * 0.9f * scopeScale;
    auto plot = [&] (const std::array<float, pts>& x, const std::array<float, pts>& y, juce::Colour col, float size)
    {
        g.setColour (col);
        for (int i = 0; i < pts; ++i)
        {
            const float px = c.x + juce::jlimit (-R, R, x[(size_t) i] * sc), py = c.y - juce::jlimit (-R, R, y[(size_t) i] * sc);
            g.fillRect (px, py, size, size);
        }
    };
    plot (ix, iy, Pal::silkLo.withAlpha (0.35f), 1.2f);
    plot (sx, sy, Pal::accent.withAlpha (0.55f), 1.5f);
}

void WidthDisplay::paintFreq (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setFont (Fonts::led (11.5f, 0.14f));
    auto head = r.removeFromTop (14.0f);
    glowText (g, "WIDTH BY FREQUENCY", head, juce::Justification::centredLeft, Pal::accent.withAlpha (0.75f));
    if (! eff.original)
        glowText (g, "SIDE vs MID " + dbText (juce::jmax (-60.0f, proc.mSideMidOut.load())), head, juce::Justification::centredRight, Pal::accent);
    r.removeFromTop (6.0f);
    auto axis = r.removeFromBottom (14.0f);
    const float lo = -36.0f, hi = 3.0f;
    auto xOf = [&] (double f) { return r.getX() + r.getWidth() * (float) (std::log (f / 30.0) / std::log (18000.0 / 30.0)); };
    auto yOf = [&] (float db) { return r.getBottom() - r.getHeight() * (juce::jlimit (lo, hi, db) - lo) / (hi - lo); };
    // level shadow (where the sound is)
    {
        juce::Path p; p.startNewSubPath (r.getX(), r.getBottom());
        for (int b = 0; b < bands; ++b)
            p.lineTo (r.getX() + r.getWidth() * (b + 0.5f) / bands, r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, (lvl[(size_t) b] + 90.0f) / 80.0f) * 0.9f);
        p.lineTo (r.getRight(), r.getBottom()); p.closeSubPath();
        g.setColour (Pal::silk.withAlpha (0.05f)); g.fillPath (p);
    }
    // grid
    g.setFont (Fonts::led (9.5f, 0.04f));
    for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        const float x = xOf (f);
        g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRect (x, r.getY(), 1.0f, r.getHeight());
        g.setColour (Pal::silkLo);
        g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f), juce::Rectangle<float> (x - 16, axis.getY(), 32, 12), juce::Justification::centred);
    }
    for (float d : { -30.0f, -20.0f, -10.0f, 0.0f })
    {
        g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRect (r.getX(), yOf (d), r.getWidth(), 1.0f);
    }
    g.setColour (Pal::silkLo);
    g.drawText ("WIDE", juce::Rectangle<float> (r.getX() + 2, r.getY(), 40, 10), juce::Justification::centredLeft);
    g.drawText ("NARROW", juce::Rectangle<float> (r.getRight() - 60, r.getBottom() - 11, 58, 10), juce::Justification::centredRight);
    // mono bass zone
    if (eff.monoBass)
    {
        const float xs = xOf (juce::jmax (30.0f, proc.mSplit.load()));
        auto zone = juce::Rectangle<float> (r.getX(), r.getY(), xs - r.getX(), r.getHeight());
        g.setColour (Pal::accent.withAlpha (0.07f)); g.fillRect (zone);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (zone.toNearestInt());
            g.setColour (Pal::accent.withAlpha (0.18f));
            for (float y = zone.getY() - zone.getWidth(); y < zone.getBottom(); y += 9.0f)
                g.drawLine (zone.getX(), y + zone.getWidth(), zone.getRight(), y, 0.7f);
        }
        g.setColour (Pal::accent.withAlpha (0.6f)); g.fillRect (xs, r.getY(), 1.0f, r.getHeight());
        g.setFont (Fonts::led (10.5f, 0.08f));
        glowText (g, "MONO", zone.withTrimmedTop (r.getHeight() * 0.45f).withHeight (12.0f), juce::Justification::centred, Pal::accent);
    }
    // safe limit
    {
        const float lim = 10.0f * std::log10 (asw::ratioForCorr (asw::corrFloorFor (eff.amount)));
        const float y = yOf (lim);
        juce::Path dash; dash.startNewSubPath (r.getX(), y); dash.lineTo (r.getRight(), y);
        juce::Path d2; const float pat[] = { 5.0f, 4.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (d2, dash, pat, 2);
        g.setColour (Pal::warn.withAlpha (0.55f)); g.fillPath (d2);
        g.setFont (Fonts::led (9.5f, 0.08f)); g.setColour (Pal::warn.withAlpha (0.8f));
        g.drawText ("SAFE LIMIT", juce::Rectangle<float> (r.getRight() - 80, y - 12, 78, 10), juce::Justification::centredRight);
    }
    auto curve = [&] (const std::array<float, bands>& v)
    {
        juce::Path p;
        for (int b = 0; b < bands; ++b)
        {
            const float x = r.getX() + r.getWidth() * (b + 0.5f) / bands, y = yOf (v[(size_t) b]);
            if (b == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        return p;
    };
    g.setColour (Pal::silkLo.withAlpha (0.8f)); g.strokePath (curve (wIn), juce::PathStrokeType (1.3f, juce::PathStrokeType::curved));
    if (! eff.original) glowPath (g, curve (wOut), Pal::accent, 1.6f);
}

void WidthDisplay::paintMeters (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setFont (Fonts::led (11.5f, 0.14f));
    glowText (g, "CORRELATION", r.removeFromTop (14.0f), juce::Justification::centredLeft, Pal::accent.withAlpha (0.75f));
    r.removeFromTop (8.0f);
    auto bar = r.removeFromTop (30.0f);
    auto track = bar.withHeight (8.0f).withY (bar.getY() + 6.0f);
    auto xOf = [&] (float c) { return track.getX() + track.getWidth() * (juce::jlimit (-1.0f, 1.0f, c) + 1.0f) * 0.5f; };
    g.setColour (Pal::warn.withAlpha (0.35f)); g.fillRect (track.withRight (xOf (0.0f)));
    g.setColour (Pal::silkLo.withAlpha (0.25f)); g.fillRect (track.withLeft (xOf (0.0f)));
    const float lim = asw::corrFloorFor (eff.amount);
    g.setColour (Pal::warn.withAlpha (0.8f)); g.fillRect (xOf (lim) - 0.5f, track.getY() - 3.0f, 1.0f, track.getHeight() + 6.0f);
    g.setColour (Pal::silkLo); g.fillRoundedRectangle (xOf (corrIn) - 2.0f, track.getY() - 4.0f, 4.0f, track.getHeight() + 8.0f, 1.5f);
    if (! eff.original) { g.setColour (Pal::accent); g.fillRoundedRectangle (xOf (corrOut) - 2.5f, track.getY() - 5.0f, 5.0f, track.getHeight() + 10.0f, 2.0f); }
    g.setFont (Fonts::led (9.5f, 0.04f)); g.setColour (Pal::silkLo);
    g.drawText ("-1", juce::Rectangle<float> (track.getX() - 2, track.getBottom() + 5, 20, 10), juce::Justification::centredLeft);
    g.drawText ("0", juce::Rectangle<float> (xOf (0.0f) - 10, track.getBottom() + 5, 20, 10), juce::Justification::centred);
    g.drawText ("+1", juce::Rectangle<float> (track.getRight() - 18, track.getBottom() + 5, 20, 10), juce::Justification::centredRight);
    r.removeFromTop (10.0f);
    auto row = [&] (const juce::String& label, const juce::String& value, juce::Colour col)
    {
        auto line = r.removeFromTop (22.0f);
        g.setFont (Fonts::led (11.0f, 0.1f));
        glowText (g, label, line, juce::Justification::centredLeft, Pal::accent.withAlpha (0.6f));
        g.setFont (Fonts::led (15.0f, 0.04f));
        glowText (g, value, line, juce::Justification::centredRight, col);
    };
    row ("IN", juce::String (corrIn, 2), Pal::silkMid);
    row ("OUT", eff.original ? juce::String ("--") : juce::String (corrOut, 2), Pal::accent);
    r.removeFromTop (6.0f);
    const float nul = proc.mMonoNullDb.load();
    const bool same = nul < -60.0f;
    row ("MONO FOLD", proc.mLevel.load() < 1.0e-4f ? juce::String ("--") : same ? juce::String ("= DRY") : dbText (nul), same ? Pal::good : Pal::warn);
    row ("BUS DELAY", juce::String (proc.mDelay.load(), 1) + " ms", Pal::accent);
}

// ── Editor ────────────────────────────────────────────────────────────────────
static juce::RangedAudioParameter& P (AutoWidthAudioProcessor& p, const char* id) { return *p.apvts.getParameter (id); }
static constexpr int W = 1040, H = 600, padX = 44;

static LicenceHost hostFor (AutoWidthAudioProcessor& p)
{
    LicenceHost h;
    h.licence = &p.licence;
    h.info = [&p] { return p.licenceInfo; };
    h.setInfo = [&p] (const hz::LicenceInfo& i) { p.setLicenceInfo (i); };
    h.title = "AUTOWIDTH";
    h.features = { "Set where the bass goes mono yourself (40-300 Hz)",
                   "HIGH END: wider, airier top (cymbals, reverb tails)",
                   "Every future upgrade feature" };
    h.buyUrl = asw::buyUrl;
    return h;
}

AutoWidthAudioProcessorEditor::AutoWidthAudioProcessorEditor (AutoWidthAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p), display (p),
      monoBassKey (P (p, "monoBass"), "MONO BASS"), splitAutoKey (P (p, "splitAuto"), "AUTO"), highKey (P (p, "highEnd"), "HIGH END"),
      monoKey (P (p, "monoListen"), "MONO"), originalKey (P (p, "original"), "ORIGINAL"),
      proPanel (hostFor (p))
{
    laf.reset (new HardwareLookAndFeel());
    setLookAndFeel (laf.get());
    addAndMakeVisible (display);

    monoBassKey.setTooltip ("MONO BASS: below the split the sound is mono, so kick and bass hit the same on every system.");
    splitAutoKey.setTooltip ("AUTO: AutoWidth picks the split from the low end of the sound (80-160 Hz). Off = set it yourself.");
    splitAutoKey.onLockedClick = [this] { openPro ("SETTING THE SPLIT YOURSELF IS PART OF THE UPGRADE"); };
    highKey.setTooltip ("HIGH END: the top (above 5 kHz) goes wider still. Airy cymbals and reverb tails. Mono still unchanged.");
    highKey.onLockedClick = [this] { openPro ("HIGH END IS PART OF THE UPGRADE"); };
    monoKey.setTooltip ("MONO: hear it in mono, the way a phone, a club or a mono speaker plays it.");
    originalKey.setTooltip ("ORIGINAL: hear the sound without AutoWidth, at the same loudness.");
    for (auto* k : { &monoBassKey, &splitAutoKey, &highKey, &monoKey, &originalKey }) addAndMakeVisible (k);

    setupDial (amount, asw::defaultAmount, "AMOUNT: how wide. AUTO keeps it under the safe limit, and the mono fold-down never changes.");
    amount.setMouseDragSensitivity (320);
    setupDial (split, 120.0, "MONO BELOW: the split, in Hz (AUTO off).");
    split.onLockedClick = [this] { openPro ("SETTING THE SPLIT YOURSELF IS PART OF THE UPGRADE"); };
    for (auto* d : { &amount, &split }) addAndMakeVisible (d);
    amountAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "amount", amount);
    splitAtt  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "split", split);

    licenceButton.getProperties().set ("pill", true);
    licenceButton.onClick = [this] { openPro ({}); };
    licenceButton.setTooltip ("Free: AMOUNT, AUTO width, MONO BASS, MONO and ORIGINAL. The upgrade adds the manual split and HIGH END.");
    addAndMakeVisible (licenceButton);
    proPanel.onLicenceChanged = [this] { updateLocks(); repaint(); };
    addChildComponent (proPanel);
    setSize (W, H);
    updateLocks();
    timerCallback();
    startTimerHz (30);
}

AutoWidthAudioProcessorEditor::~AutoWidthAudioProcessorEditor() { setLookAndFeel (nullptr); }

void AutoWidthAudioProcessorEditor::resized()
{
    ledArea = { 330, 30, W - padX - 330, 66 };
    display.setBounds (padX, 116, W - 2 * padX, 250);
    secAmount = { padX, 384, 250, 200 };
    secBass   = { padX + 276, 384, 330, 200 };
    secTop    = { padX + 632, 384, 140, 200 };
    secListen = { padX + 798, 384, W - padX - (padX + 798), 200 };

    amount.setBounds (secAmount.getCentreX() - 66, 414, 132, 132);
    monoBassKey.setBounds (secBass.getX(), 418, 150, 46);
    splitAutoKey.setBounds (secBass.getX(), 476, 150, 46);
    split.setBounds (secBass.getX() + 190, 420, 96, 96);
    highKey.setBounds (secTop.getX(), 418, secTop.getWidth(), 46);
    monoKey.setBounds (secListen.getX(), 418, secListen.getWidth(), 46);
    originalKey.setBounds (secListen.getX(), 476, secListen.getWidth(), 46);
    proPanel.setBounds (getLocalBounds());

    const float sc = 2.0f;
    background = juce::Image (juce::Image::ARGB, (int) (W * sc), (int) (H * sc), true);
    juce::Graphics g (background);
    g.addTransform (juce::AffineTransform::scale (sc));
    paintPanel (g, W, H, padX, "WIDTH");
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    g.fillRect ((float) padX, 108.0f, (float) (W - 2 * padX), 1.0f);
    g.fillRect ((float) padX, 376.0f, (float) (W - 2 * padX), 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    for (auto x : { secBass.getX() - 13, secTop.getX() - 13, secListen.getX() - 13 })
        g.fillRect ((float) x - 0.5f, 392.0f, 1.0f, 176.0f);
    updateLocks();
}

void AutoWidthAudioProcessorEditor::updateLocks()
{
    using namespace asw::gate;
    const bool up = proc.upgraded.load();
    splitAutoKey.setLocked (upgradeManualBass && ! up);
    highKey.setLocked (upgradeHighEnd && ! up);
    split.setLockedShown (upgradeManualBass && ! up);
    const auto& li = proc.licenceInfo;
    const auto t = li.buttonText();
    const bool warnCol = li.kind == hz::LicenceInfo::trialExpired || li.kind == hz::LicenceInfo::needsActivation;
    if (licenceButton.getButtonText() != t || (bool) licenceButton.getProperties()["warn"] != warnCol || licenceButton.getWidth() == 0)
    {
        licenceButton.setButtonText (t);
        licenceButton.getProperties().set ("warn", warnCol);
        const int w = (int) std::ceil (textWidth (Fonts::led (11.5f, 0.1f), t)) + 24;
        licenceButton.setBounds (padX, 88, w, 20);
        licenceButton.repaint();
    }
}

void AutoWidthAudioProcessorEditor::timerCallback()
{
    if (const int v = proc.licenceVersion.load(); v != seenLicenceVersion)
    {
        seenLicenceVersion = v;
        proPanel.licenceChanged();
        updateLocks();
        repaint();
    }
    const auto e = proc.resolve();
    display.eff = e;
    display.tick();
    monoBassKey.showValue (e.monoBass);
    splitAutoKey.showValue (e.splitAuto);
    highKey.showValue (e.highEnd);
    monoKey.showValue (e.monoListen);
    originalKey.showValue (e.original);
    split.setEnabled (! e.splitAuto || split.locked);
    split.getProperties().set ("displayPos", (float) proc.apvts.getParameter ("split")->convertTo0to1 (proc.mSplit.load()));

    const bool playing = proc.mLevel.load() > 1.0e-4f;
    const float pct = proc.apvts.getRawParameterValue ("amount")->load();
    const float sIn = proc.mSideMidIn.load(), sOut = proc.mSideMidOut.load();
    ledWarn = false;
    ledRightLabel = "IN MONO";
    const bool same = proc.mMonoNullDb.load() < -60.0f;
    ledRightText = ! playing ? "--" : same ? "UNCHANGED" : "CHANGED";
    if (e.original)        { ledLabel = "ORIGINAL"; ledText = "THE SOUND WITHOUT AUTOWIDTH, SAME LOUDNESS"; }
    else if (! playing)    { ledLabel = "AUTO" + dot + amountWord (pct); ledText = "PRESS PLAY"; }
    else if (pct < 0.5f)   { ledLabel = "AUTO"; ledText = "AMOUNT IS AT 0: NOTHING ADDED"; }
    else
    {
        ledLabel = "AUTO" + dot + amountWord (pct) + (e.monoListen ? dot + "LISTENING IN MONO" : juce::String());
        const float corrIn = proc.mCorrIn.load();
        if (corrIn < asw::corrFloorFor (e.amount) + 0.02f && sOut - sIn < 0.3f) ledText = "ALREADY WIDE: LEFT AS IT IS";
        else if (sIn < -30.0f) ledText = "MONO SOUND MADE WIDE" + dot + "SIDE " + dbText (sOut) + " vs MID";
        else ledText = "WIDER BY " + dbText (sOut - sIn) + dot + "CORRELATION " + juce::String (proc.mCorrOut.load(), 2);
    }
    repaint (ledArea.expanded (12));
    repaint (secAmount); repaint (secBass);
}

void AutoWidthAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.drawImage (background, getLocalBounds().toFloat());
    paintLed (g, ledArea.toFloat(), ledLabel, ledText, ledRightLabel, ledRightText, ledWarn, 130.0f);
    const auto e = proc.resolve();
    const bool up = proc.upgraded.load();
    const bool playing = proc.mLevel.load() > 1.0e-4f;
    sectionTitle (g, secAmount, "WIDTH", playing && e.amount > 0.0f && ! e.original, false);
    sectionTitle (g, secBass, "BASS", e.monoBass, false);
    sectionTitle (g, secTop, "TOP", e.highEnd, ! up && asw::gate::upgradeHighEnd);
    sectionTitle (g, secListen, "LISTEN", e.monoListen || e.original, false);

    auto under = [&] (const juce::Slider& s, const juce::String& name, const juce::String& value, float size)
    {
        const auto sb = s.getBounds();
        auto cell = juce::Rectangle<float> ((float) sb.getCentreX() - 80.0f, (float) sb.getBottom() + 4.0f, 160.0f, 16.0f);
        g.setFont (Fonts::silkSemi (size, 0.16f)); g.setColour (Pal::silk);
        g.drawText (name, cell, juce::Justification::centred);
        g.setFont (Fonts::led (size, 0.04f)); g.setColour (Pal::accent);
        g.drawText (value, cell.translated (0, size + 4.0f), juce::Justification::centred);
    };
    const float pct = proc.apvts.getRawParameterValue ("amount")->load();
    under (amount, amountWord (pct), juce::String (juce::roundToInt (pct)) + " %", 14.0f);
    under (split, e.monoBass ? (e.splitAuto ? "MONO BELOW (AUTO)" : "MONO BELOW") : "BASS LEFT STEREO",
           e.monoBass ? juce::String (juce::roundToInt (proc.mSplit.load())) + " Hz" : juce::String ("--"), 12.5f);
}
