#pragma once
// 99Hertz hardware look shared by AutoWidth, AutoDeEss and AutoCheck (keep this file identical across them).
// Include it from the plugin's editor .cpp only (it defines the widgets in Widgets.h), after defining
// HZ_ACCENT (the plugin's accent colour, 0xAARRGGBB). Brushed panel, knurled dials, lit keys, LED screens,
// and the family menus (the AutoDrums Look.h menu block: every PopupMenu must call
// m.setLookAndFeel (&editor.getLookAndFeel())).

#include "Widgets.h"
#include "BinaryData.h"
#include <cmath>
#include <map>

#ifndef HZ_ACCENT
 #error "Define HZ_ACCENT before including Look.h"
#endif

namespace Pal
{
    static const juce::Colour panelTop  { 0xff202124 };
    static const juce::Colour panelBot  { 0xff141517 };
    static const juce::Colour screen    { 0xff060707 };
    static const juce::Colour silk      { 0xffe4e5e7 };
    static const juce::Colour silkMid   { 0xffb4b7bc };
    static const juce::Colour silkLo    { 0xff7d8086 };
    static const juce::Colour lampOff   { 0xff3a3b3f };
    static const juce::Colour accent    { (juce::uint32) HZ_ACCENT };
    static const juce::Colour warn      { 0xffff5a3c };   // trial ended / errors / unsafe
    static const juce::Colour level     { 0xfff4f1e6 };
    static const juce::Colour good      { 0xff7fe07a };
}

// ── Fonts (embedded, OFL: Barlow Condensed + Share Tech Mono) ────────────────
namespace Fonts
{
    static juce::Typeface::Ptr load (const char* data, int size) { return juce::Typeface::createSystemTypefaceFor (data, (size_t) size); }
    static juce::Typeface::Ptr bold()  { static auto t = load (BinaryData::BarlowCondensedBold_ttf,     BinaryData::BarlowCondensedBold_ttfSize);     return t; }
    static juce::Typeface::Ptr semi()  { static auto t = load (BinaryData::BarlowCondensedSemiBold_ttf, BinaryData::BarlowCondensedSemiBold_ttfSize); return t; }
    static juce::Typeface::Ptr med()   { static auto t = load (BinaryData::BarlowCondensedMedium_ttf,   BinaryData::BarlowCondensedMedium_ttfSize);   return t; }
    static juce::Typeface::Ptr mono()  { static auto t = load (BinaryData::ShareTechMonoRegular_ttf,    BinaryData::ShareTechMonoRegular_ttfSize);    return t; }
    static juce::Font make (juce::Typeface::Ptr t, float size, float spacing = 0.0f)
    {
        return juce::Font (juce::FontOptions (t).withPointHeight (size).withKerningFactor (spacing));
    }
    static juce::Font silkBold (float s, float sp = 0.2f)  { return make (bold(), s, sp); }
    static juce::Font silkSemi (float s, float sp = 0.16f) { return make (semi(), s, sp); }
    static juce::Font silkMed  (float s, float sp = 0.14f) { return make (med(), s, sp); }
    static juce::Font led      (float s, float sp = 0.06f) { return make (mono(), s, sp); }
}

namespace hzui
{
static float textWidth (const juce::Font& f, const juce::String& t)
{
    juce::GlyphArrangement ga; ga.addLineOfText (f, t, 0, 0);
    return ga.getBoundingBox (0, -1, true).getWidth();
}

static void glowText (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, juce::Justification j, juce::Colour c)
{
    g.setColour (c.withAlpha (0.18f));
    for (auto d : { juce::Point<float> (-1.0f, 0.0f), { 1.0f, 0.0f }, { 0.0f, -1.0f }, { 0.0f, 1.0f } })
        g.drawText (t, r.translated (d.x, d.y), j, false);
    g.setColour (c);
    g.drawText (t, r, j, false);
}

static void glowPath (juce::Graphics& g, const juce::Path& p, juce::Colour c, float w)
{
    g.setColour (c.withAlpha (0.12f)); g.strokePath (p, juce::PathStrokeType (w * 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c.withAlpha (0.25f)); g.strokePath (p, juce::PathStrokeType (w * 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c);                   g.strokePath (p, juce::PathStrokeType (w,        juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

static void drawScreen (juce::Graphics& g, juce::Rectangle<float> r, float rad = 5.0f)
{
    g.setColour (juce::Colours::white.withAlpha (0.09f));
    g.fillRoundedRectangle (r.translated (0, 1.0f), rad);
    g.setColour (Pal::screen);
    g.fillRoundedRectangle (r, rad);
    g.setGradientFill (juce::ColourGradient (juce::Colours::black, 0, r.getY(), juce::Colours::transparentBlack, 0, r.getY() + 10.0f, false));
    g.fillRoundedRectangle (r, rad);
    g.setColour (juce::Colours::black);
    g.drawRoundedRectangle (r, rad, 1.0f);
}

static void drawScrew (juce::Graphics& g, juce::Point<float> c, float angle)
{
    const float R = 7.0f;
    juce::ColourGradient gr (juce::Colour (0xff7a7c81), c.x - 1.5f, c.y - 2.5f, juce::Colour (0xff1c1d1f), c.x + R, c.y + R, true);
    gr.addColour (0.6, juce::Colour (0xff3b3c40));
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.fillEllipse (c.x - R, c.y - R + 1.0f, 2 * R, 2 * R);
    g.setGradientFill (gr);
    g.fillEllipse (c.x - R, c.y - R, 2 * R, 2 * R);
    juce::Path slot;
    slot.addRoundedRectangle (-5.0f, -1.0f, 10.0f, 2.0f, 1.0f);
    g.setColour (juce::Colour (0xff101012));
    g.fillPath (slot, juce::AffineTransform::rotation (angle).translated (c));
}

static void padlock (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
{
    auto body = r.removeFromBottom (r.getHeight() * 0.58f);
    juce::Path shackle;
    shackle.addCentredArc (body.getCentreX(), body.getY(), body.getWidth() * 0.3f, r.getHeight() * 0.85f, 0,
                           -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    g.setColour (c);
    g.strokePath (shackle, juce::PathStrokeType (1.4f));
    g.fillRoundedRectangle (body, 1.5f);
}

// The panel behind everything: brushed metal, screws, 99HERTZ + AUTO<NAME> logo.
static void paintPanel (juce::Graphics& g, int W, int H, int padX, const juce::String& logoRest)
{
    auto panel = juce::Rectangle<float> (0, 0, (float) W, (float) H);
    g.setColour (juce::Colour (0xff0a0a0b)); g.fillAll();
    g.setGradientFill (juce::ColourGradient (Pal::panelTop, 0, 0, Pal::panelBot, 0, (float) H, false));
    g.fillRoundedRectangle (panel, 10.0f);
    g.setColour (juce::Colours::white.withAlpha (0.022f));
    for (int x = 0; x < W; x += 3) g.fillRect ((float) x, 0.0f, 1.0f, (float) H);
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawLine (10.0f, 0.5f, W - 10.0f, 0.5f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.drawLine (10.0f, H - 1.0f, W - 10.0f, H - 1.0f, 2.0f);
    drawScrew (g, { 19.0f, 19.0f }, 0.49f);
    drawScrew (g, { W - 19.0f, 19.0f }, -0.91f);
    drawScrew (g, { 19.0f, H - 19.0f }, 1.29f);
    drawScrew (g, { W - 19.0f, H - 19.0f }, -0.21f);
    g.setFont (Fonts::silkSemi (12.0f, 0.34f));
    g.setColour (juce::Colour (0xffa9adb3));
    g.drawText ("99HERTZ", padX, 34, 240, 16, juce::Justification::centredLeft);
    const auto logo = Fonts::silkBold (31.0f, 0.06f);
    g.setFont (logo);
    g.setColour (Pal::silk);
    g.drawText ("AUTO", padX, 50, 240, 36, juce::Justification::centredLeft);
    g.setColour (Pal::accent);
    g.drawText (logoRest, padX + (int) textWidth (logo, "AUTO") + 2, 50, 300, 36, juce::Justification::centredLeft);
}

// LED screen: small label + big text on the left, label + value on the right, optional progress bar.
static void paintLed (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& label, const juce::String& text,
                      const juce::String& rightLabel, const juce::String& rightText, bool warnCol, float rightW = 120.0f)
{
    drawScreen (g, r);
    auto in = r.reduced (20.0f, 11.0f);
    auto right = in.removeFromRight (rightW);
    const auto col = warnCol ? Pal::warn : Pal::accent;
    g.setFont (Fonts::led (12.0f, 0.14f));
    glowText (g, label, in.removeFromTop (16.0f), juce::Justification::centredLeft, Pal::accent.withAlpha (0.75f));
    float fs = 21.0f;
    while (fs > 11.0f && textWidth (Fonts::led (fs, 0.04f), text) > in.getWidth() - 6.0f) fs -= 1.0f;
    g.setFont (Fonts::led (fs, 0.04f));
    glowText (g, text, in, juce::Justification::centredLeft, col);
    g.setFont (Fonts::led (12.0f, 0.14f));
    glowText (g, rightLabel, right.removeFromTop (16.0f), juce::Justification::centredRight, Pal::accent.withAlpha (0.75f));
    g.setFont (Fonts::led (18.0f, 0.04f));
    glowText (g, rightText, right, juce::Justification::centredRight, col);
}

// Section title with its lamp (and a padlock if the whole section is part of the upgrade).
static void sectionTitle (juce::Graphics& g, juce::Rectangle<int> s, const juce::String& t, bool on, bool lockedSection)
{
    auto r = s.toFloat().withHeight (20.0f).translated (0.0f, 6.0f);
    if (on) { g.setColour (Pal::accent.withAlpha (0.3f)); g.fillEllipse (r.getX() - 2.5f, r.getCentreY() - 6.0f, 12.0f, 12.0f); }
    g.setColour (on ? Pal::accent : Pal::lampOff);
    g.fillEllipse (r.getX() + 1.0f, r.getCentreY() - 3.5f, 7.0f, 7.0f);
    const auto f = Fonts::silkBold (16.0f, 0.22f);
    g.setFont (f);
    g.setColour (Pal::silk);
    g.drawText (t, r.withTrimmedLeft (17.0f), juce::Justification::centredLeft);
    if (lockedSection)
        padlock (g, { r.getX() + 17.0f + textWidth (f, t) + 8.0f, r.getY() + 3.0f, 10.0f, 13.0f }, Pal::silkLo);
}

static juce::String dbText (float v, int decimals = 1)
{
    if (std::abs (v) < 0.05f) v = 0.0f;
    return (v > 0.0f ? "+" : v < 0.0f ? juce::String::fromUTF8 ("\xe2\x88\x92") : juce::String()) + juce::String (std::abs (v), decimals) + " dB";
}
static const juce::String dot = juce::String::fromUTF8 (" \xc2\xb7 ");

static constexpr float dialStart = juce::MathConstants<float>::pi * 1.25f, dialEnd = juce::MathConstants<float>::pi * 2.75f;

static void setupDial (Dial& d, double dflt, const juce::String& tip)
{
    d.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    d.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    d.setRotaryParameters (dialStart, dialEnd, true);
    d.setDoubleClickReturnValue (true, dflt);
    d.setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    d.setMouseDragSensitivity (260);
    d.setTooltip (tip);
}

// ── LookAndFeel: knurled dials + hardware keys + the family menus ───────────
class HardwareLookAndFeel : public juce::LookAndFeel_V4
{
public:
    HardwareLookAndFeel()
    {
        setColourScheme (juce::LookAndFeel_V4::getDarkColourScheme());
        setColour (juce::PopupMenu::backgroundColourId, Pal::panelBot);
        setColour (juce::PopupMenu::textColourId, Pal::silk);
        setColour (juce::PopupMenu::headerTextColourId, Pal::silkLo);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Pal::accent.withAlpha (0.13f));
        setColour (juce::PopupMenu::highlightedTextColourId, Pal::silk);
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xf0101113));
        setColour (juce::TooltipWindow::textColourId, Pal::silk);
        setColour (juce::TooltipWindow::outlineColourId, Pal::accent.withAlpha (0.5f));
    }
    juce::Rectangle<int> getTooltipBounds (const juce::String& text, juce::Point<int> pos, juce::Rectangle<int> parent) override
    {
        const auto f = Fonts::silkMed (14.0f, 0.02f);
        const int w = juce::jmin (360, (int) textWidth (f, text) + 22);
        const int lines = (int) std::ceil ((textWidth (f, text) + 22) / 360.0f);
        const int h = 10 + 17 * juce::jmax (1, lines);
        return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 24,
                                     pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 6, w, h).constrainedWithin (parent);
    }
    void drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h) override
    {
        g.setColour (findColour (juce::TooltipWindow::backgroundColourId)); g.fillRoundedRectangle (0, 0, (float) w, (float) h, 5.0f);
        g.setColour (findColour (juce::TooltipWindow::outlineColourId)); g.drawRoundedRectangle (0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f, 1.0f);
        g.setColour (Pal::silk); g.setFont (Fonts::silkMed (14.0f, 0.02f));
        g.drawFittedText (text, juce::Rectangle<int> (11, 5, w - 22, h - 10), juce::Justification::centredLeft, 4);
    }

    // ── menus: the family look (AutoDrums Look.h): dark panel, condensed type, the plugin's accent ──
    juce::Font getPopupMenuFont() override { return Fonts::silkSemi (16.0f, 0.06f); }
    int getPopupMenuBorderSize() override { return 6; }
    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (Pal::panelBot);
        g.setColour (Pal::lampOff);
        g.drawRect (0, 0, w, h, 1);
    }
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int, int& idealW, int& idealH) override
    {
        if (isSeparator) { idealW = 50; idealH = 9; return; }
        idealH = 28;
        idealW = (int) std::ceil (juce::GlyphArrangement::getStringWidth (getPopupMenuFont(), text)) + 60;
    }
    void drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name) override
    {
        g.setFont (Fonts::silkBold (12.5f, 0.22f));
        g.setColour (Pal::silkLo);
        g.drawFittedText (name.toUpperCase(), area.withTrimmedLeft (14).withTrimmedBottom (3), juce::Justification::bottomLeft, 1);
    }
    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                            bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcut,
                            const juce::Drawable*, const juce::Colour* textColour) override
    {
        if (isSeparator)
        {
            g.setColour (Pal::lampOff);
            g.fillRect (area.reduced (10, 0).withHeight (1).withCentre (area.getCentre()));
            return;
        }
        auto r = area.toFloat().reduced (4.0f, 1.0f);
        const bool hot = isHighlighted && isActive;
        if (hot)
        {
            g.setColour (Pal::accent.withAlpha (0.13f));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (Pal::accent.withAlpha (0.8f));
            g.fillRoundedRectangle (r.withWidth (3.0f), 1.5f);
        }
        if (isTicked)   // the current one: a lit lamp
        {
            const auto c = juce::Point<float> (r.getX() + 13.0f, r.getCentreY());
            g.setColour (Pal::accent.withAlpha (0.3f)); g.fillEllipse (c.x - 5.0f, c.y - 5.0f, 10.0f, 10.0f);
            g.setColour (Pal::accent);                  g.fillEllipse (c.x - 3.0f, c.y - 3.0f, 6.0f, 6.0f);
        }
        juce::Colour col = ! isActive ? Pal::silkLo.withAlpha (0.55f)
                         : hot ? Pal::silk
                         : isTicked ? Pal::accent
                         : (textColour != nullptr ? *textColour : Pal::silkMid);
        g.setColour (col);
        g.setFont (getPopupMenuFont());
        auto t = r.withTrimmedLeft (26.0f).withTrimmedRight (hasSubMenu ? 22.0f : 10.0f);
        g.drawFittedText (text, t.toNearestInt(), juce::Justification::centredLeft, 1, 0.85f);
        if (shortcut.isNotEmpty())
        {
            g.setColour (Pal::silkLo);
            g.drawText (shortcut, t, juce::Justification::centredRight);
        }
        if (hasSubMenu)
        {
            const float x = r.getRight() - 14.0f, y = r.getCentreY();
            juce::Path chev;
            chev.startNewSubPath (x - 2.5f, y - 4.5f); chev.lineTo (x + 2.0f, y); chev.lineTo (x - 2.5f, y + 4.5f);
            g.setColour (hot ? Pal::accent : Pal::silkLo);
            g.strokePath (chev, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    const juce::Image& knobBody (int D)
    {
        auto& img = bodies[D];
        if (img.isValid()) return img;
        const float sc = 2.0f;
        img = juce::Image (juce::Image::ARGB, (int) (D * sc), (int) (D * sc) + (int) (D * 0.2f * sc), true);
        juce::Graphics g (img);
        g.addTransform (juce::AffineTransform::scale (sc));
        const float R = D * 0.5f;
        const juce::Point<float> c (R, R);
        const float rs = R * 0.705f, rc = R * 0.564f;
        for (int i = 0; i < 6; ++i)
        {
            g.setColour (juce::Colours::black.withAlpha (0.10f));
            const float e = rs + i * 1.2f;
            g.fillEllipse (c.x - e, c.y - e + R * 0.14f, 2 * e, 2 * e);
        }
        juce::Path skirt; skirt.addEllipse (c.x - rs, c.y - rs, 2 * rs, 2 * rs);
        g.setColour (juce::Colour (0xff0d0d0f)); g.fillPath (skirt);
        g.setColour (juce::Colour (0xff303135));
        for (int k = 0; k < 60; ++k)
        {
            juce::Path w;
            const float a0 = k * juce::MathConstants<float>::twoPi / 60.0f, a1 = a0 + juce::MathConstants<float>::twoPi / 120.0f;
            w.addPieSegment (c.x - rs, c.y - rs, 2 * rs, 2 * rs, a0, a1, 0.0f);
            g.fillPath (w);
        }
        g.setColour (juce::Colour (0xff050506)); g.drawEllipse (c.x - rs, c.y - rs, 2 * rs, 2 * rs, 1.0f);
        juce::ColourGradient sh (juce::Colours::white.withAlpha (0.16f), 0, c.y - rs, juce::Colours::black.withAlpha (0.42f), 0, c.y + rs, false);
        sh.addColour (0.38, juce::Colours::transparentWhite);
        g.setGradientFill (sh); g.fillPath (skirt);
        juce::ColourGradient cg (juce::Colour (0xff404145), c.x, c.y - rc * 0.48f, juce::Colour (0xff17181a), c.x, c.y + rc * 1.1f, true);
        cg.addColour (0.52, juce::Colour (0xff26272a));
        g.setGradientFill (cg);
        g.fillEllipse (c.x - rc, c.y - rc, 2 * rc, 2 * rc);
        g.setColour (juce::Colours::white.withAlpha (0.2f));
        g.drawEllipse (c.x - rc + 0.5f, c.y - rc + 0.5f, 2 * rc - 1.0f, 2 * rc - 1.0f, 0.6f);
        g.setColour (juce::Colour (0xff08080a));
        g.drawEllipse (c.x - rc, c.y - rc, 2 * rc, 2 * rc, 1.0f);
        return img;
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        const int D = juce::jmin (w, h);
        const float R = D * 0.5f;
        const juce::Point<float> c ((float) x + w * 0.5f, (float) y + R);
        const auto& props = s.getProperties();
        if (props.contains ("displayPos")) pos = (float) props["displayPos"];
        const bool locked = (bool) props.getWithDefault ("locked", false);
        const float angle = startAngle + juce::jlimit (0.0f, 1.0f, pos) * (endAngle - startAngle);
        if (locked || ! s.isEnabled()) g.beginTransparencyLayer (0.55f);
        const int ticks = 10;
        for (int k = 0; k <= ticks; ++k)
        {
            const float a = startAngle + k * (endAngle - startAngle) / ticks;
            const float sx = std::sin (a), sy = -std::cos (a);
            const bool strong = k == 0 || k == ticks;
            g.setColour (juce::Colour (0xffd4d6da).withAlpha (strong ? 0.9f : 0.55f));
            g.drawLine (c.x + sx * R * 0.86f, c.y + sy * R * 0.86f, c.x + sx * R * 0.99f, c.y + sy * R * 0.99f, 1.3f);
        }
        {
            juce::Path arc;
            arc.addCentredArc (c.x, c.y, R * 0.79f, R * 0.79f, 0, startAngle, angle, true);
            g.setColour (Pal::accent.withAlpha (0.25f));
            g.strokePath (arc, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (Pal::accent);
            g.strokePath (arc, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        const auto& body = knobBody (D);
        g.drawImage (body, juce::Rectangle<float> (c.x - R, c.y - R, (float) D, (float) body.getHeight() / 2.0f));
        const float rc = R * 0.564f;
        const float sx = std::sin (angle), sy = -std::cos (angle);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawLine (c.x + sx * rc * 0.2f, c.y + sy * rc * 0.2f + 1.0f, c.x + sx * rc * 0.88f, c.y + sy * rc * 0.88f + 1.0f, D * 0.045f);
        g.setColour (juce::Colour (0xfff4f4f1));
        g.drawLine (c.x + sx * rc * 0.2f, c.y + sy * rc * 0.2f, c.x + sx * rc * 0.88f, c.y + sy * rc * 0.88f, D * 0.045f);
        if (locked || ! s.isEnabled()) g.endTransparencyLayer();
        if (locked)
        {
            auto badge = juce::Rectangle<float> (c.x - 9.0f, c.y - 10.0f, 18.0f, 20.0f);
            g.setColour (juce::Colour (0xff17181a).withAlpha (0.85f));
            g.fillEllipse (c.x - 11.0f, c.y - 11.0f, 22.0f, 22.0f);
            padlock (g, badge.reduced (3.5f, 3.0f), Pal::silk);
        }
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        if (b.getProperties().contains ("pill"))
        {
            auto r = b.getLocalBounds().toFloat().reduced (0.5f);
            const bool warnCol = (bool) b.getProperties()["warn"];
            const auto c = warnCol ? Pal::warn : Pal::accent;
            g.setColour (c.withAlpha (over ? 0.22f : 0.12f));
            g.fillRoundedRectangle (r, r.getHeight() / 2);
            g.setColour (c.withAlpha (0.7f));
            g.drawRoundedRectangle (r, r.getHeight() / 2, 1.0f);
            return;
        }
        auto r = b.getLocalBounds().toFloat().reduced (1.0f).withTrimmedBottom (3.0f);
        const bool on = b.getToggleState() || down;
        if (on) r.translate (0.0f, 2.0f);
        const float rad = 6.0f;
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (r.translated (0.0f, on ? 1.0f : 3.0f), rad);
        g.setGradientFill (juce::ColourGradient (juce::Colour (over ? 0xff34353a : 0xff2e2f33), 0, r.getY(),
                                                 juce::Colour (0xff1c1d20), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, rad);
        g.setColour (juce::Colours::white.withAlpha (0.13f));
        g.drawLine (r.getX() + rad, r.getY() + 1.0f, r.getRight() - rad, r.getY() + 1.0f, 1.0f);
        g.setColour (juce::Colour (0xff050506));
        g.drawRoundedRectangle (r, rad, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        if (b.getProperties().contains ("pill"))
        {
            const bool warnCol = (bool) b.getProperties()["warn"];
            g.setFont (Fonts::led (11.5f, 0.1f));
            g.setColour (warnCol ? Pal::warn : Pal::accent);
            g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
            return;
        }
        const bool locked = (bool) b.getProperties().getWithDefault ("locked", false);
        const bool on  = b.getToggleState() && ! locked;
        const bool lockedOn = locked && (bool) b.getProperties().getWithDefault ("lockedOn", false);
        const bool lit = on || ((bool) b.getProperties().getWithDefault ("lit", false) && ! locked) || lockedOn;
        auto r = b.getLocalBounds().toFloat().reduced (1.0f).withTrimmedBottom (3.0f);
        if (on || down) r.translate (0.0f, 2.0f);
        const bool small = r.getHeight() < 34.0f;
        const float lw = small ? 20.0f : 30.0f, lh = small ? 3.0f : 4.0f;
        auto lamp = juce::Rectangle<float> (r.getCentreX() - lw / 2, r.getY() + (small ? 6.0f : 9.0f), lw, lh);
        // an optional meter under the lamp: "meter" 0..1 (e.g. how well the mix translates on that system)
        if (lit)
        {
            g.setColour (Pal::accent.withAlpha (lockedOn ? 0.12f : 0.25f));
            g.fillRoundedRectangle (lamp.expanded (3.0f, 2.5f), 3.0f);
            g.setColour (Pal::accent.withAlpha (lockedOn ? 0.6f : 1.0f));
        }
        else g.setColour (Pal::lampOff);
        g.fillRoundedRectangle (lamp, lh / 2);
        if (locked)
            padlock (g, { r.getRight() - 17.0f, r.getY() + 6.0f, 9.0f, 11.0f }, Pal::silkLo);
        const bool big = b.getProperties().contains ("bigText");
        g.setFont (big ? Fonts::silkBold (17.0f, 0.14f) : Fonts::silkSemi (small ? 12.0f : 14.5f, 0.14f));
        g.setColour (on ? juce::Colour (0xfff2f2ef) : Pal::silkMid.withAlpha (b.isEnabled() ? 1.0f : 0.5f));
        auto tr = r.withTrimmedTop (lamp.getBottom() - r.getY());
        const juce::String sub = b.getProperties().getWithDefault ("sub", juce::String()).toString();
        if (sub.isNotEmpty())
        {
            g.drawText (b.getButtonText(), tr.withTrimmedBottom (tr.getHeight() * 0.42f), juce::Justification::centredBottom);
            g.setFont (Fonts::led (11.0f, 0.06f));
            g.setColour ((on ? Pal::accent : Pal::silkLo).withAlpha (b.isEnabled() ? 1.0f : 0.5f));
            g.drawText (sub, tr.withTrimmedTop (tr.getHeight() * 0.6f), juce::Justification::centredTop);
        }
        else
            g.drawText (b.getButtonText(), tr, juce::Justification::centred);
    }

private:
    std::map<int, juce::Image> bodies;
};

// ── ParamKey ──────────────────────────────────────────────────────────────────
ParamKey::ParamKey (juce::RangedAudioParameter& p, const juce::String& label)
    : juce::TextButton (label), attachment (p, [this] (float v) { value = v > 0.5f; })
{
    attachment.sendInitialUpdate();
}

void ParamKey::clicked()
{
    if (locked) { if (onLockedClick) onLockedClick(); return; }
    attachment.setValueAsCompleteGesture (value ? 0.0f : 1.0f);
    value = ! value;
    showValue (value);
}

void ParamKey::showValue (bool on)
{
    if (getToggleState() != on) setToggleState (on, juce::dontSendNotification);
    if ((bool) getProperties().getWithDefault ("lockedOn", false) != (locked && on))
    {
        getProperties().set ("lockedOn", locked && on);
        repaint();
    }
}

void ParamKey::setLocked (bool l)
{
    if (locked == l) return;
    locked = l;
    getProperties().set ("locked", l);
    setMouseCursor (l ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

// ── ProPanel ──────────────────────────────────────────────────────────────────
static void styleBox (juce::TextEditor& t, const juce::String& placeholder)
{
    t.setColour (juce::TextEditor::backgroundColourId, Pal::screen);
    t.setColour (juce::TextEditor::textColourId, Pal::accent);
    t.setColour (juce::TextEditor::outlineColourId, Pal::lampOff);
    t.setColour (juce::TextEditor::focusedOutlineColourId, Pal::accent);
    t.setColour (juce::CaretComponent::caretColourId, Pal::accent);
    t.setFont (Fonts::led (15.0f, 0.02f));
    t.setTextToShowWhenEmpty (placeholder, Pal::silkLo);
    t.setIndents (10, 10);
    t.setSelectAllWhenFocused (true);
}

ProPanel::ProPanel (LicenceHost h) : host (std::move (h))
{
    styleBox (emailBox, "you@email.com");
    styleBox (keyBox, "99HZ-...");
    subscribe.setColour (juce::ToggleButton::textColourId, Pal::silkMid);
    subscribe.setColour (juce::ToggleButton::tickColourId, Pal::accent);
    subscribe.setColour (juce::ToggleButton::tickDisabledColourId, Pal::silkLo);
    for (auto* c : std::initializer_list<juce::Component*> { &emailBox, &keyBox, &subscribe, &trialButton, &unlockButton, &buyButton, &closeButton,
                                                             &activateButton, &moveButton })
        addAndMakeVisible (c);
    activateButton.getProperties().set ("lit", true);
    buyButton.getProperties().set ("lit", true);
    trialButton.getProperties().set ("lit", true);

    closeButton.onClick = [this] { setVisible (false); };
    buyButton.onClick = [this] { juce::URL (host.buyUrl).launchInDefaultBrowser(); };
    unlockButton.onClick = [this]
    {
        busy = true; message = "ACTIVATING..."; messageIsError = false; refresh();
        juce::Component::SafePointer<ProPanel> safe (this);
        host.licence->unlock (keyBox.getText(), [safe] (hz::LicenceInfo info, juce::String error)
        {
            if (safe == nullptr) return;
            if (error.isEmpty() && info.unlocked()) safe->keyBox.clear();
            safe->licenceResult (error, info.kind == hz::LicenceInfo::pro ? "UPGRADE UNLOCKED. THANK YOU!" : "UPGRADE TRIAL UNLOCKED");
        });
    };
    activateButton.onClick = [this]
    {
        busy = true; message = "ACTIVATING..."; messageIsError = false; refresh();
        juce::Component::SafePointer<ProPanel> safe (this);
        host.licence->activate ([safe] (hz::LicenceInfo, juce::String error)
        {
            if (safe != nullptr) safe->licenceResult (error, "ACTIVATED. THANK YOU!");
        });
    };
    moveButton.onClick = [this]
    {
        busy = true; message = "MOVING..."; messageIsError = false; refresh();
        juce::Component::SafePointer<ProPanel> safe (this);
        host.licence->deactivate ([safe] (hz::LicenceInfo, juce::String error)
        {
            if (safe != nullptr) safe->licenceResult (error, "DONE. PASTE YOUR KEY ON THE OTHER COMPUTER");
        });
    };
    trialButton.onClick = [this]
    {
        const auto email = emailBox.getText().trim();
        if (! email.containsChar ('@') || ! email.fromFirstOccurrenceOf ("@", false, false).containsChar ('.'))
        {
            message = "ENTER YOUR EMAIL TO START THE TRIAL"; messageIsError = true; refresh(); return;
        }
        busy = true; message = "STARTING YOUR TRIAL..."; messageIsError = false; refresh();
        juce::Component::SafePointer<ProPanel> safe (this);
        host.licence->requestTrial (email, subscribe.getToggleState(), [safe] (hz::LicenceInfo info, juce::String error)
        {
            if (safe == nullptr) return;
            safe->busy = false;
            if (info.unlocked())
            {
                safe->host.setInfo (info);
                safe->message = "UPGRADE UNLOCKED FOR 7 DAYS. YOUR KEY IS ON ITS WAY BY EMAIL.";
                safe->messageIsError = false;
                if (safe->onLicenceChanged) safe->onLicenceChanged();
            }
            else { safe->message = error.toUpperCase(); safe->messageIsError = true; }
            safe->refresh();
        });
    };
}

void ProPanel::licenceResult (const juce::String& error, const juce::String& okMessage)
{
    busy = false;
    host.setInfo (host.licence->check());
    message = error.isNotEmpty() ? error.toUpperCase() : okMessage;
    messageIsError = error.isNotEmpty();
    if (onLicenceChanged) onLicenceChanged();
    refresh();
}

void ProPanel::setMessage (const juce::String& text, bool isError) { message = text; messageIsError = isError; refresh(); }
void ProPanel::licenceChanged() { if (isVisible()) refresh(); }

void ProPanel::show (const juce::String& why)
{
    reason = why; message = {}; messageIsError = false;
    refresh();
    setVisible (true);
    toFront (true);
}

juce::Rectangle<int> ProPanel::card() const { return getLocalBounds().withSizeKeepingCentre (600, 456); }

void ProPanel::refresh()
{
    const auto k = host.info().kind;
    const bool canTrial = k == hz::LicenceInfo::none || k == hz::LicenceInfo::invalid;
    const bool isPro = k == hz::LicenceInfo::pro;
    const bool needsAct = k == hz::LicenceInfo::needsActivation;
    emailBox.setVisible (canTrial); subscribe.setVisible (canTrial); trialButton.setVisible (canTrial);
    keyBox.setVisible (! isPro && ! needsAct); unlockButton.setVisible (! isPro && ! needsAct); buyButton.setVisible (! isPro && ! needsAct);
    activateButton.setVisible (needsAct); moveButton.setVisible (isPro);
    for (auto* b : { &trialButton, &unlockButton, &activateButton, &moveButton }) b->setEnabled (! busy);
    getProperties().set ("hzMessage", message);
    trialButton.setButtonText (busy ? "STARTING..." : "START 7-DAY FREE TRIAL");
    resized();
    repaint();
}

void ProPanel::resized()
{
    const auto c = card();
    const int x = c.getX() + 36, w = c.getWidth() - 72;
    emailBox.setBounds (x, c.getY() + 222, w - 232, 38);
    trialButton.setBounds (x + w - 220, c.getY() + 218, 220, 46);
    subscribe.setBounds (x - 4, c.getY() + 264, 260, 24);
    keyBox.setBounds (x, c.getY() + 320, w - 232, 38);
    unlockButton.setBounds (x + w - 220, c.getY() + 316, 220, 46);
    buyButton.setBounds (x, c.getBottom() - 62, 220, 46);
    closeButton.setBounds (x + w - 120, c.getBottom() - 62, 120, 46);
    activateButton.setBounds (x, c.getY() + 218, 280, 46);
    moveButton.setBounds (x, c.getBottom() - 62, 270, 46);
}

void ProPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! card().contains (e.getPosition())) setVisible (false);
}

void ProPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.62f));
    const auto c = card().toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (c.translated (0, 8.0f).expanded (4.0f), 12.0f);
    g.setGradientFill (juce::ColourGradient (Pal::panelTop.brighter (0.04f), 0, c.getY(), Pal::panelBot, 0, c.getBottom(), false));
    g.fillRoundedRectangle (c, 10.0f);
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawRoundedRectangle (c.reduced (0.5f), 10.0f, 1.0f);

    const auto info = host.info();
    const float x = c.getX() + 36.0f, w = c.getWidth() - 72.0f;
    g.setFont (Fonts::silkSemi (12.0f, 0.34f));
    g.setColour (juce::Colour (0xffa9adb3));
    g.drawText ("99HERTZ", juce::Rectangle<float> (x, c.getY() + 24.0f, w, 14.0f), juce::Justification::centredLeft);
    const auto titleFont = Fonts::silkBold (28.0f, 0.06f);
    g.setFont (titleFont);
    g.setColour (Pal::silk);
    g.drawText (host.title, juce::Rectangle<float> (x, c.getY() + 38.0f, w, 34.0f), juce::Justification::centredLeft);
    if (! info.isProKey())
    {
        g.setColour (Pal::accent);
        g.drawText ("UPGRADE", juce::Rectangle<float> (x + textWidth (titleFont, host.title) + 9.0f, c.getY() + 38.0f, 160.0f, 34.0f), juce::Justification::centredLeft);
    }
    const auto k = info.kind;
    juce::String sub = reason;
    if (k == hz::LicenceInfo::trial)             sub = "TRIAL: " + info.daysLeftText();
    else if (k == hz::LicenceInfo::trialExpired) sub = "YOUR FREE TRIAL HAS ENDED";
    else if (info.isProKey())                    sub = info.licensedText();
    else if (sub.isEmpty())                      sub = "TRY EVERY UPGRADE FEATURE FREE FOR 7 DAYS";
    g.setFont (Fonts::led (14.0f, 0.08f));
    glowText (g, sub, { x, c.getY() + 78.0f, w, 18.0f }, juce::Justification::centredLeft, k == hz::LicenceInfo::trialExpired ? Pal::warn : Pal::accent);

    g.setFont (Fonts::silkMed (16.0f, 0.03f));
    for (int i = 0; i < juce::jmin (4, host.features.size()); ++i)
    {
        const float y = c.getY() + 106.0f + i * 22.0f;
        g.setColour (Pal::accent);
        g.fillEllipse (x + 1.0f, y + 7.0f, 6.0f, 6.0f);
        g.setColour (Pal::silk);
        g.drawText (host.features[i], juce::Rectangle<float> (x + 16.0f, y, w - 16.0f, 20.0f), juce::Justification::centredLeft);
    }
    g.setFont (Fonts::silkSemi (12.5f, 0.16f));
    g.setColour (Pal::silkMid);
    if (k == hz::LicenceInfo::none || k == hz::LicenceInfo::invalid)
        g.drawText ("NO CARD NEEDED. AFTER 7 DAYS IT GOES BACK TO FREE.", juce::Rectangle<float> (x, c.getY() + 200.0f, w, 14.0f), juce::Justification::centredLeft);
    if (k == hz::LicenceInfo::needsActivation)
        g.drawText ("YOUR KEY IS SAVED. ONE CLICK TO ACTIVATE THIS COMPUTER.", juce::Rectangle<float> (x, c.getY() + 200.0f, w, 14.0f), juce::Justification::centredLeft);
    if (! info.isProKey())
        g.drawText ("ALREADY BOUGHT IT? PASTE YOUR KEY", juce::Rectangle<float> (x, c.getY() + 302.0f, w, 14.0f), juce::Justification::centredLeft);
    if (message.isNotEmpty())
    {
        const bool longMsg = message.length() > 70;
        g.setFont (Fonts::led (longMsg ? 11.5f : 13.0f, 0.04f));
        g.setColour (messageIsError ? Pal::warn : Pal::accent);
        g.drawFittedText (message, juce::Rectangle<int> ((int) x, (int) c.getBottom() - (longMsg ? 93 : 86), (int) w, longMsg ? 30 : 18),
                          juce::Justification::centredLeft, longMsg ? 2 : 1);
    }
}
} // namespace hzui
