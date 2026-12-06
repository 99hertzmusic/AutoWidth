#pragma once
// promo3d capture (tooling, not shipped): the take for the Blender 3D promo, the same approach as AutoDrumsTest promo3d.
// The real processor runs offline over a pre-arranged input; the real editor is painted at 3x every 1/30 s as clean
// faceplate frames (cursor + click rings painted on, no captions, no strip). Every change in the take is a real button
// press or a knob drag on the real editor, at the sample it happens at.
// Writes <outDir>/: frames.mp4 (silent), audio.wav (32-bit float, latency compensated, the finish script sets the
// level), layout.json (editor px at 1x: raised parts, clicks, captions; times in seconds from the take's start) and
// timeline.txt. Blender: ~/99hertz/research_notes/Plugin 3D promos/promo3d.py
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdio>
#include <map>
#include <set>

namespace promo3d
{
static constexpr int fps = 30;
static constexpr float SC = 3.0f;

struct Head : juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0, loopStart = 0.0, loopEnd = 0.0;
    bool playing = true, looping = false;
    juce::int64 samples = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing); p.setTimeInSamples (samples);
        p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        p.setIsLooping (looping);
        if (looping) p.setLoopPoints (juce::AudioPlayHead::LoopPoints { loopStart, loopEnd });
        p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        return p;
    }
};

// One step of the storyboard. target: a Button (pressed: a real click) or a Slider (dragged to `value` over `dur` s).
struct Ev
{
    double t = 0.0;
    juce::Component* target = nullptr;
    double value = 0.0, dur = 0.0;
    juce::String caption;                 // a new caption starts here
    std::function<void()> act;            // extra work at t (after the press)
    juce::Point<int> local { -1, -1 };    // optional: where on the target the click lands (its own coords; default centre)
};

struct Job
{
    juce::AudioProcessor* proc = nullptr;
    juce::Component* editor = nullptr;
    const juce::AudioBuffer<float>* input = nullptr;   // played from sample 0; ch 2-3 = sidechain; zeros past its end
    const juce::AudioBuffer<float>* post = nullptr;    // optional: added to the output after the plugin (e.g. the kick)
    double sr = 48000.0, bpm = 120.0;
    int block = 256;
    double seconds = 10.0;                // take length (the end card tail included)
    double stopAt = 8.0;                  // the last action; Blender starts the end card after it
    std::function<void (juce::int64 pos)> atBlock;      // play head / waits, before each block
    std::function<void()> tick;                          // editor timer(s) once per frame, if not reachable by tickTimers
    std::vector<Ev> events;
    juce::File outDir;
    juce::Colour accent { 0xff00d4ff };
};

// the button / slider in the editor tree whose text (or name) is `text`
static juce::Component* find (juce::Component& root, const juce::String& text)
{
    for (auto* c : root.getChildren())
    {
        if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->isVisible() && b->getButtonText() == text) return c;
        if (auto* s = dynamic_cast<juce::Slider*> (c); s != nullptr && s->isVisible() && s->getName() == text) return c;
        if (auto* r = find (*c, text)) return r;
    }
    return nullptr;
}

// the rotary slider attached to parameter `paramId` (found by nudging each visible dial and watching the parameter)
static juce::Slider* findKnob (juce::Component& root, juce::AudioProcessor& proc, const juce::String& paramId)
{
    juce::RangedAudioParameter* prm = nullptr;
    for (auto* a : proc.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (a); r != nullptr && r->getParameterID() == paramId) prm = r;
    if (prm == nullptr) return nullptr;
    juce::Array<juce::Slider*> all;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (! ch->isVisible()) continue;
            if (auto* s = dynamic_cast<juce::Slider*> (ch); s != nullptr && s->isRotary()) all.add (s); else walk (*ch);
        }
    };
    walk (root);
    for (auto* s : all)
    {
        const double v0 = s->getValue();
        const float p0 = prm->getValue();
        const double probe = s->proportionOfLengthToValue (s->valueToProportionOfLength (v0) > 0.5 ? 0.1 : 0.9);
        s->setValue (probe, juce::sendNotificationSync);
        const bool hit = std::abs (prm->getValue() - p0) > 1e-4f;
        s->setValue (v0, juce::sendNotificationSync);
        if (hit) return s;
    }
    return nullptr;
}

static void tickTimers (juce::Component& c)
{
    if (auto* t = dynamic_cast<juce::Timer*> (&c))
        if (t->isTimerRunning())
        {
            const int n = juce::jmax (1, (int) std::floor (1000.0 / fps / juce::jmax (1, t->getTimerInterval()) + 1e-6));
            for (int i = 0; i < n; ++i) t->timerCallback();
        }
    for (auto* ch : c.getChildren()) tickTimers (*ch);
}

static juce::Path arrow()
{
    juce::Path p;
    p.startNewSubPath (0, 0); p.lineTo (0, 21); p.lineTo (5, 16); p.lineTo (9, 25); p.lineTo (12.5f, 23.5f);
    p.lineTo (8.5f, 15); p.lineTo (15, 15); p.closeSubPath();
    return p;
}
static void drawCursor (juce::Graphics& g, juce::Point<float> pos, float pressAmt, juce::Colour accent, float ring)
{
    if (ring >= 0.0f && ring < 1.0f)
    {
        const float r = (10.0f + 22.0f * ring) * SC / 1.28f;
        g.setColour (accent.withAlpha (0.75f * (1.0f - ring)));
        g.drawEllipse (pos.x - r, pos.y - r, r * 2, r * 2, 3.0f * SC / 1.28f);
    }
    auto p = arrow();
    p.applyTransform (juce::AffineTransform::scale (1.45f * SC / 1.28f * (1.0f - 0.12f * pressAmt)).translated (pos));
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillPath (p, juce::AffineTransform::translation (2 * SC / 1.28f, 3 * SC / 1.28f));
    g.setColour (juce::Colours::white);
    g.fillPath (p);
    g.setColour (juce::Colours::black);
    g.strokePath (p, juce::PathStrokeType (1.6f * SC / 1.28f));
}
static float ease (float x) { x = juce::jlimit (0.0f, 1.0f, x); return x * x * (3.0f - 2.0f * x); }

static void press (juce::Button& b, juce::Point<int> local = { -1, -1 })
{   // a real click: mouse down + up on the key (keys that act on mouse-down, toggles, radio groups, onClick, listeners)
    if (local.x < 0) local = b.getLocalBounds().getCentre();
    struct Seen : juce::Button::Listener { bool hit = false; void buttonClicked (juce::Button*) override { hit = true; } } seen;
    b.addListener (&seen);
    const juce::MouseEvent me (juce::Desktop::getInstance().getMainMouseSource(), local.toFloat(), {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                               &b, &b, juce::Time::getCurrentTime(), local.toFloat(), juce::Time::getCurrentTime(), 1, false);
    auto& c = static_cast<juce::Component&> (b);
    c.mouseDown (me);
    c.mouseUp (me);
    b.removeListener (&seen);
    if (! seen.hit && dynamic_cast<juce::TextButton*> (&b) != nullptr && b.onClick)
        c.handleCommandMessage (0x2f3f4f99);   // juce::Button clickMessageId (if the offscreen mouse-up didn't count as a click)
    b.setState (juce::Button::buttonNormal);
}

// Load a WAV/AIFF/MP3 into a stereo buffer at its own rate; repeat a buffer to `len` samples.
static juce::AudioBuffer<float> load (const juce::File& f, double& rate)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    juce::AudioBuffer<float> b;
    if (! r) { std::printf ("can't read %s\n", f.getFullPathName().toRawUTF8()); return b; }
    rate = r->sampleRate;
    const int n = (int) r->lengthInSamples;
    b.setSize (2, n);
    r->read (&b, 0, n, 0, true, true);
    if (r->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, n);
    return b;
}
static juce::AudioBuffer<float> loopTo (const juce::AudioBuffer<float>& src, int len)
{
    juce::AudioBuffer<float> b (2, len);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < len; ++i) b.setSample (c, i, src.getSample (juce::jmin (c, src.getNumChannels() - 1), i % src.getNumSamples()));
    return b;
}

static bool run (Job& job)
{
    auto& ed = *job.editor;
    auto& p = *job.proc;
    job.outDir.createDirectory();
    std::sort (job.events.begin(), job.events.end(), [] (const Ev& a, const Ev& b) { return a.t < b.t; });
    for (auto& e : job.events) if (e.target == nullptr && e.caption.isEmpty() && ! e.act) { std::printf ("promo3d: event at %.2f has no target\n", e.t); return false; }

    const int latency = p.getLatencySamples();
    const int frames = (int) std::ceil (job.seconds * fps);
    const int total = (int) std::ceil (job.seconds * job.sr) + latency + job.block;
    const int nch = juce::jmax (2, job.input->getNumChannels(), p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
    juce::AudioBuffer<float> wet (2, total), blk (nch, job.block);
    wet.clear();
    juce::MidiBuffer midi;

    const int VW = juce::roundToInt (ed.getWidth() * SC), VH = juce::roundToInt (ed.getHeight() * SC);
    const auto mp4 = job.outDir.getChildFile ("frames.mp4");
    mp4.deleteFile();
    const juce::String cmd = "/opt/homebrew/bin/ffmpeg -loglevel error -y -f rawvideo -pix_fmt bgra -s " + juce::String (VW) + "x" + juce::String (VH)
                           + " -r 30 -i - -c:v libx264 -crf 10 -preset medium -pix_fmt yuv420p \"" + mp4.getFullPathName() + "\"";
    FILE* pipe = popen (cmd.toRawUTF8(), "w");
    if (pipe == nullptr) return false;

    auto centreOf = [&ed] (juce::Component& c) { return ed.getLocalArea (c.getParentComponent(), c.getBounds()).getCentre(); };
    auto clickPt = [&] (const Ev& e) { return e.local.x >= 0 ? ed.getLocalPoint (e.target, e.local) : centreOf (*e.target); };
    auto toFrame = [] (juce::Point<int> e) { return juce::Point<float> (e.x * SC, e.y * SC); };
    struct Drag { juce::Slider* s; double t0, dur, from, to; };
    std::vector<Drag> drags;
    const float dragPx = 34.0f;   // editor px the cursor travels up during a full drag
    auto dragFor = [&] (const Ev& e) -> const Drag* { for (auto& d : drags) if (d.s == e.target && std::abs (d.t0 - e.t) < 1e-9) return &d; return nullptr; };

    // where the cursor is, how pressed, the click ring
    const float glide = 0.28f;
    const juce::Point<float> rest (VW * 0.55f, VH * 0.45f);
    auto cursorAt = [&] (double t, float& pressAmt, float& ring)
    {
        pressAmt = 0.0f; ring = -1.0f;
        juce::Point<float> from = rest; double fromT = -1.0;
        for (auto& e : job.events)
        {
            if (e.target == nullptr) continue;
            const auto pt = toFrame (clickPt (e));
            if (e.t <= t)
            {
                if (e.dur > 0.0 && t < e.t + e.dur + 0.05)
                {   // dragging: the cursor goes up (or down) with the value
                    const float u = ease ((float) ((t - e.t) / e.dur));
                    pressAmt = 1.0f;
                    float dir = 1.0f;
                    if (auto* d = dragFor (e)) dir = d->to >= d->from ? 1.0f : -1.0f;
                    return juce::Point<float> (pt.x, juce::jlimit (14.0f * SC, VH - 14.0f * SC, pt.y - dir * dragPx * SC * u));
                }
                from = pt; fromT = e.t;
                if (e.dur > 0.0) { float dir = 1.0f; if (auto* d = dragFor (e)) dir = d->to >= d->from ? 1.0f : -1.0f; from = { pt.x, juce::jlimit (14.0f * SC, VH - 14.0f * SC, pt.y - dir * dragPx * SC) }; fromT = e.t + e.dur; }
                else
                {
                    if (t - e.t < 0.4) ring = (float) ((t - e.t) / 0.4);
                    if (t - e.t < 0.1) pressAmt = 1.0f;
                }
                continue;
            }
            const double start = juce::jmax (fromT + 0.08, e.t - glide);
            if (t < start) return from;
            if (e.t - t < 0.05) pressAmt = 1.0f;
            return from + (pt - from) * ease ((float) ((t - start) / juce::jmax (0.01, e.t - 0.04 - start)));
        }
        return from;
    };

    // every raised part (button, knob) and the spans it's on screen (keys that appear / go when a section changes)
    struct PartSeen { juce::String kind, name; juce::Rectangle<int> rect; double from = -1.0; juce::Array<juce::var> spans; };
    std::map<juce::String, PartSeen> partSeen;
    auto sampleParts = [&] (double t)
    {
        std::set<juce::String> now;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            for (auto* ch : c.getChildren())
            {
                if (! ch->isVisible()) continue;
                const auto r = ed.getLocalArea (ch->getParentComponent(), ch->getBounds());
                juce::String kind, name;
                if (auto* b = dynamic_cast<juce::Button*> (ch); b != nullptr && r.getWidth() >= 16 && r.getHeight() >= 16)
                { kind = b->getProperties().contains ("pill") ? "pill" : "button"; name = b->getButtonText(); }
                else if (auto* sl = dynamic_cast<juce::Slider*> (ch); sl != nullptr && sl->isRotary()) { kind = "knob"; name = sl->getName(); }
                else { walk (*ch); continue; }
                const auto key = kind + "|" + name + "|" + r.toString();
                now.insert (key);
                auto& pv = partSeen[key];
                if (pv.kind.isEmpty()) { pv.kind = kind; pv.name = name; pv.rect = r; }
                if (pv.from < 0.0) pv.from = t;
            }
        };
        walk (ed);
        for (auto& [key, pv] : partSeen)
            if (pv.from >= 0.0 && now.count (key) == 0) { pv.spans.add (juce::var (juce::Array<juce::var> { pv.from, t })); pv.from = -1.0; }
    };
    juce::Image frame (juce::Image::ARGB, VW, VH, true);
    size_t next = 0;
    juce::String timeline;
    juce::int64 pos = 0;
    for (int f = 0; f < frames; ++f)
    {
        const double t0 = (double) f / fps;
        const juce::int64 end = (juce::int64) std::llround ((double) (f + 1) / fps * job.sr);
        while (pos < end)
        {
            const double tNow = pos / job.sr;
            if (next < job.events.size() && job.events[next].t <= tNow + 1e-9)
            {
                auto& e = job.events[next++];
                if (e.target != nullptr)
                {
                    if (auto* s = dynamic_cast<juce::Slider*> (e.target); s != nullptr && e.dur > 0.0)
                        drags.push_back ({ s, e.t, e.dur, s->getValue(), e.value });
                    else if (auto* b = dynamic_cast<juce::Button*> (e.target))
                        press (*b, e.local);
                }
                if (e.act) e.act();
                timeline << juce::String (e.t, 2) << " s  " << (e.caption.isNotEmpty() ? e.caption : juce::String ("  (")
                         + (e.target != nullptr ? (dynamic_cast<juce::Button*> (e.target) ? dynamic_cast<juce::Button*> (e.target)->getButtonText() : e.target->getName()) : juce::String())
                         + (e.dur > 0 ? " drag to " + juce::String (e.value, 2) : juce::String()) + ")") << "\n";
                continue;
            }
            int n = (int) juce::jmin ((juce::int64) job.block, end - pos);
            if (next < job.events.size())
                n = (int) juce::jlimit ((juce::int64) 1, (juce::int64) n, (juce::int64) std::ceil (job.events[next].t * job.sr - (double) pos));
            for (auto& d : drags)   // knob drags move with the audio, block by block
            {
                const double u = juce::jlimit (0.0, 1.0, (tNow - d.t0) / d.dur);
                if (tNow >= d.t0 && tNow <= d.t0 + d.dur + 0.05)
                {
                    const double a = d.s->valueToProportionOfLength (d.from), b = d.s->valueToProportionOfLength (d.to);
                    d.s->setValue (d.s->proportionOfLengthToValue (a + (b - a) * ease ((float) u)), juce::sendNotificationSync);
                }
            }
            blk.setSize (nch, n, false, false, true);
            blk.clear();
            for (int c = 0; c < nch; ++c)
            {
                const int src = c < 2 ? juce::jmin (c, job.input->getNumChannels() - 1) : c;
                if (src >= job.input->getNumChannels()) continue;
                for (int i = 0; i < n; ++i)
                    blk.setSample (c, i, pos + i < job.input->getNumSamples() ? job.input->getSample (src, (int) pos + i) : 0.0f);
            }
            if (job.atBlock) job.atBlock (pos);
            p.processBlock (blk, midi);
            midi.clear();
            for (int c = 0; c < 2; ++c) wet.copyFrom (c, (int) pos, blk, c, 0, n);
            pos += n;
        }
        // buttons drawn held down around their press
        for (auto& e : job.events)
            if (auto* b = dynamic_cast<juce::Button*> (e.target))
            {
                if (t0 > e.t - 0.07 && t0 < e.t + 0.12) b->setState (juce::Button::buttonDown);
                else if (t0 >= e.t + 0.12 && t0 < e.t + 0.2) b->setState (juce::Button::buttonNormal);
            }
        tickTimers (ed);
        if (job.tick) job.tick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
        sampleParts (t0);
        {
            juce::Graphics g (frame);
            g.fillAll (juce::Colour (0xff0e0f11));
            g.drawImageAt (ed.createComponentSnapshot (ed.getLocalBounds(), true, SC), 0, 0);
            float pressAmt, ring;
            const auto cp = cursorAt (t0, pressAmt, ring);
            drawCursor (g, cp, pressAmt, job.accent, ring);
        }
        juce::Image::BitmapData bd (frame, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < VH; ++y) fwrite (bd.getLinePointer (y), 4, (size_t) VW, pipe);
    }
    // the remaining latency tail
    while (pos < (juce::int64) total - job.block)
    {
        blk.setSize (nch, job.block, false, false, true); blk.clear();
        for (int c = 0; c < nch; ++c)
        {
            const int src = c < 2 ? juce::jmin (c, job.input->getNumChannels() - 1) : c;
            if (src >= job.input->getNumChannels()) continue;
            for (int i = 0; i < job.block; ++i)
                blk.setSample (c, i, pos + i < job.input->getNumSamples() ? job.input->getSample (src, (int) pos + i) : 0.0f);
        }
        if (job.atBlock) job.atBlock (pos);
        p.processBlock (blk, midi); midi.clear();
        for (int c = 0; c < 2; ++c) wet.copyFrom (c, (int) pos, blk, c, 0, job.block);
        pos += job.block;
    }
    pclose (pipe);

    const int len = (int) std::llround (job.seconds * job.sr);
    juce::AudioBuffer<float> out (2, len);
    for (int c = 0; c < 2; ++c) out.copyFrom (c, 0, wet, c, latency, len);
    if (job.post != nullptr)
        for (int c = 0; c < 2; ++c)
            out.addFrom (c, 0, *job.post, juce::jmin (c, job.post->getNumChannels() - 1), 0, juce::jmin (len, job.post->getNumSamples()));
    {
        auto wav = job.outDir.getChildFile ("audio.wav");
        wav.deleteFile();
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (wav), job.sr, 2, 32, {}, 0));
        w->writeFromAudioSampleBuffer (out, 0, len);
    }

    // layout.json: the raised parts (buttons, knobs), clicks and captions
    auto rectVar = [] (juce::Rectangle<int> r) { juce::Array<juce::var> a { r.getX(), r.getY(), r.getWidth(), r.getHeight() }; return juce::var (a); };
    juce::Array<juce::var> parts;
    for (auto& [key, pv] : partSeen)
    {
        if (pv.from >= 0.0) pv.spans.add (juce::var (juce::Array<juce::var> { pv.from, job.seconds }));
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("kind", pv.kind); o->setProperty ("name", pv.name); o->setProperty ("rect", rectVar (pv.rect));
        o->setProperty ("vis", pv.spans);   // [t0, t1] spans it's on screen
        parts.add (juce::var (o.get()));
    }
    juce::Array<juce::var> clicks, caps;
    for (auto& e : job.events)
    {
        if (e.target != nullptr)
        {
            juce::DynamicObject::Ptr o = new juce::DynamicObject();
            const auto pt = clickPt (e);
            o->setProperty ("t", e.t); o->setProperty ("x", pt.x); o->setProperty ("y", pt.y);
            if (e.dur > 0.0) o->setProperty ("dur", e.dur);
            o->setProperty ("name", dynamic_cast<juce::Button*> (e.target) ? dynamic_cast<juce::Button*> (e.target)->getButtonText() : e.target->getName());
            clicks.add (juce::var (o.get()));
        }
        if (e.caption.isNotEmpty()) { juce::DynamicObject::Ptr o = new juce::DynamicObject(); o->setProperty ("t", e.t); o->setProperty ("text", e.caption); caps.add (juce::var (o.get())); }
    }
    juce::DynamicObject::Ptr L = new juce::DynamicObject();
    L->setProperty ("editor", juce::Array<juce::var> { ed.getWidth(), ed.getHeight() });
    L->setProperty ("scale", SC); L->setProperty ("fps", fps); L->setProperty ("seconds", job.seconds); L->setProperty ("bpm", job.bpm);
    L->setProperty ("bar", 240.0 / job.bpm); L->setProperty ("stopAt", job.stopAt); L->setProperty ("latency", latency);
    L->setProperty ("accent", job.accent.toDisplayString (false));
    L->setProperty ("parts", parts); L->setProperty ("clicks", clicks); L->setProperty ("captions", caps);
    job.outDir.getChildFile ("layout.json").replaceWithText (juce::JSON::toString (juce::var (L.get())));
    job.outDir.getChildFile ("timeline.txt").replaceWithText (timeline);
    std::printf ("%spromo3d: %d frames (%dx%d), %.2f s, latency %d, peak %.2f -> %s\n", timeline.toRawUTF8(), frames, VW, VH, job.seconds,
                 latency, out.getMagnitude (0, len), job.outDir.getFullPathName().toRawUTF8());
    return true;
}
} // namespace promo3d
