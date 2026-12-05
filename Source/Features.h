#pragma once
// AutoWidth: how wide AUTO goes at each AMOUNT, the safety limits, and THE FREE / UPGRADE SPLIT.
// Everything about what is free and what needs the upgrade lives in this file. To move a feature, flip its flag
// below: the processor (audio), the editor (padlocks) and the tests all read it.
//
// Parameter order is saved in sessions and automation: never reorder or insert, only append.
//
// The core (Sam's own width-bus trick, done automatically): a copy of the mid, delayed a little, added to the left
// and polarity-flipped on the right. In mono (L + R) the copy cancels exactly, so the mono fold-down is the dry
// mono, bit for bit. The mid is never touched: AutoWidth only ever adds to / scales the side.

#include <juce_core/juce_core.h>
#include <cmath>

namespace asw
{
inline float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g)  { return 20.0f * std::log10 (std::max (g, 1.0e-12f)); }

inline constexpr float defaultAmount = 35.0f;   // %

// ── What AMOUNT means (a = 0..1) ────────────────────────────────────────────────
// Rule (Sam, 2 Dec): AUTO modes default subtle. At the default the image opens up so you hear it on an A/B, the
// correlation stays high (~0.75 on a mono sound) and nothing sounds phasey. Heavy is only at the top of AMOUNT.
//
// boostDb: the most AUTO may raise a sound's own side (above the mono-bass split). ~2.5 dB at 35 %, 9 dB at 100 %.
inline float boostDbFor (float a)  { a = juce::jlimit (0.0f, 1.0f, a); return 9.0f * std::pow (a, 1.2f); }
// busTargetDb: the side / mid ratio the width bus aims for (on a mono sound): -12.3 dB at 35 %, -3 dB at the top.
inline float busTargetDbFor (float a) { a = juce::jlimit (0.0f, 1.0f, a); return a <= 0.0f ? -100.0f : -17.3f + 14.3f * a; }
// corrFloor: the safety limit. AUTO never pushes the correlation (above the split) below this: 0.61 at the default,
// 0.25 at the top. A sound that is already wider than that is left as it is (never narrowed above the split).
inline float corrFloorFor (float a) { a = juce::jlimit (0.0f, 1.0f, a); return 0.80f - 0.55f * a; }
// For any M, S: corr(L, R) = (M^2 - S^2) / (M^2 + S^2), so a correlation is a side / mid energy ratio.
inline float ratioForCorr (float c) { return (1.0f - c) / (1.0f + c); }
inline float corrForRatio (float r) { return (1.0f - r) / (1.0f + r); }
inline constexpr float maxBusGain = 0.75f;        // the bus copy is never louder than this x the mid

// The bus delay: AUTO picks it (every second, from the sound's spectrum) between these, so that the strongest
// partials land where left and right come out equally loud (no comb peaks / notches on the notes, no notes pulled
// to one side). Short delays (under ~0.6 ms) only tilt the image; long ones (over ~22 ms) start to sound like an echo.
inline constexpr float minDelayMs = 0.6f, maxDelayMs = 22.0f;
inline constexpr int   delayCandidates = 96;

// HIGH END (upgrade): the side above ~5 kHz gets this much more of the boost (wide, airy cymbals and tails).
inline constexpr float highEndExtra = 0.6f;

// Mono bass: AUTO picks the split from the low end of the sound (80-160 Hz), or you set it (upgrade, 40-300 Hz).
inline constexpr float autoSplitMin = 80.0f, autoSplitMax = 160.0f;

// ── THE FREE / UPGRADE SPLIT ──────────────────────────────────────────────────
// true = needs the upgrade (licence key or 7-day trial). false = free.
// Always free: AMOUNT with AUTO (width bus + safe limit + delay picking), MONO BASS (auto split), MONO (listen),
// ORIGINAL (level-matched A/B), the meters.
namespace gate
{
    inline constexpr bool upgradeManualBass = true;   // free: the split is AUTO
    inline constexpr bool upgradeHighEnd    = true;   // free: off
}

inline constexpr const char* licenceProduct = "autowidth";   // NOT on the server's product allowlist yet
inline constexpr const char* buyUrl = "https://99hertz.com/autowidth?utm_source=plugin&utm_medium=autowidth&utm_campaign=upgrade";
} // namespace asw
