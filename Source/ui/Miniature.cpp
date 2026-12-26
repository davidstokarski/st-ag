#include "Miniature.h"

namespace stag
{

namespace
{
    juce::Colour lighter (juce::Colour c, float white) { return c.interpolatedWith (juce::Colours::white, white); }
    juce::Colour warm()    { return lighter (style::controlColour(), 0.14f); }
    juce::Colour purple()  { return lighter (style::liveColour(), 0.12f); }
    const juce::Colour resting (0xff5a5862), grey (0xff8f8d98), dry (0xffb1afb8);

    juce::PathStrokeType stroke (float w) { return juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); }

    /** An upright mark with round ends; y0 and y1 are its very ends. */
    void mark (juce::Graphics& g, float x, float y0, float y1, float w, juce::Colour c)
    {
        const float top = juce::jmin (y0, y1), h = juce::jmax (w, std::abs (y1 - y0));
        g.setColour (c);
        g.fillRoundedRectangle (x - 0.5f * w, top, w, h, 0.5f * w);
    }

    /** The same, collected: marks of one colour are filled together, at a fraction of the cost. */
    void mark (juce::Path& into, float x, float y0, float y1, float w)
    {
        const float top = juce::jmin (y0, y1), h = juce::jmax (w, std::abs (y1 - y0));
        into.addRoundedRectangle (x - 0.5f * w, top, w, h, 0.5f * w);
    }

    /** Irregular, but always the same: what keeps rows of marks from looking like a ruler. */
    float vary (int i) { static constexpr float v[] = { 0.36f, 0.1f, 0.74f, 0.28f, 0.6f, 0.18f, 0.06f, 0.92f, 1.0f, 0.44f, 0.66f, 0.02f, 0.5f }; return v[i % 13]; }

    float norm (float gain, float lowDb, float highDb) { return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (gain, -100.0f) - lowDb) / (highDb - lowDb)); }

    st::SpectrumAnalyzerOptions spectrumOptions()
    {
        st::SpectrumAnalyzerOptions o;
        o.fftOrder = 11;
        o.hopSize = 512;
        o.numDisplayPoints = 64;
        o.minHz = 60.0f;
        o.maxHz = 14000.0f;
        o.slopeDbPerOct = 0.6f;
        o.releaseDbPerSec = 26.0f;         // calm: marks, not a measuring tool
        o.attack = 0.3f;
        o.smoothingPasses = 0;
        o.nonConsuming = true;             // the big display reads the same source
        return o;
    }
}

//==============================================================================
CardFeed::CardFeed (StAgProcessor& p) : proc (p), spectrum (p.preAnalyzer, spectrumOptions()), compressor (p.getEngine().comp.history) {}

float CardFeed::levelAt (float hz) const noexcept
{
    const auto& db = spectrum.getLevelsDb();
    if (db.empty()) return -120.0f;
    const auto o = spectrumOptions();
    const float at = std::log (juce::jlimit (o.minHz, o.maxHz, hz) / o.minHz) / std::log (o.maxHz / o.minHz) * (float) (db.size() - 1);
    const auto i = (size_t) at, j = juce::jmin (i + 1, db.size() - 1);
    return db[i] + (at - (float) i) * (db[j] - db[i]);
}

void CardFeed::tick (double dt)
{
    auto& e = proc.getEngine();
    auto ease = [dt] (float& v, float to, float up, float down) { v += (to - v) * (1.0f - std::exp (-(to > v ? up : down) * (float) dt)); };
    spectrum.update (dt);
    compressor.update (dt);
    float sum = 0.0f;
    for (float hz : { 98.0f, 123.0f, 155.0f, 196.0f, 247.0f }) sum += 0.2f * juce::jlimit (0.0f, 1.0f, (levelAt (hz) + 58.0f) / 40.0f);
    ease (resonance, sum, 12.0f, 2.6f);
    ease (mid, norm (e.widen.mid.read(), -48.0f, -6.0f), 18.0f, 3.5f);
    ease (side, norm (e.widen.side.read(), -54.0f, -12.0f), 18.0f, 3.5f);
    ease (chorus, norm (e.chorus.wet.read(), -60.0f, -12.0f), 18.0f, 3.0f);
    ease (delay, norm (e.delay.wet.read(), -60.0f, -12.0f), 18.0f, 2.0f);
    ease (reverb, norm (e.reverb.wet.read(), -60.0f, -12.0f), 18.0f, 1.6f);
    ease (compressorIn, juce::jmax (-100.0f, compressor.inDb), 30.0f, 7.0f);
    ease (reduction, e.comp.reductionDb.load(), 9.0f, 26.0f);
    ease (loudness, juce::jlimit (0.0f, 1.0f, (compressor.inDb + 54.0f) / 46.0f), 14.0f, 3.0f);
    const bool sounds = compressor.inDb > -66.0f || resonance > 0.05f;
    if (sounds) phase = std::fmod (phase + (float) dt * 0.11f, 1.0f);                   // the waves rest with the guitar
    // and so does the chorus; when the sound comes back its picture catches up with it
    auto shortest = [] (float turn) { return turn - std::round (turn); };
    const float swing = e.chorus.phase.load();
    if (! sounds && chorus < 0.01f) behind = shortest (sway - swing);
    else
    {
        behind *= std::exp (-6.0f * (float) dt);
        if (std::abs (behind) < 0.001f) behind = 0.0f;
        sway = swing + behind;
    }
}

//==============================================================================
Miniature::Miniature (StAgProcessor& p, const CardFeed& f, ModuleId m) : proc (p), feed (f), module (m)
{
    setInterceptsMouseClicks (false, false);
    StillImage::keepLive (*this);
}

int Miniature::numBars() const
{
    const float w = (float) getWidth();
    if (module == ModuleId::deNoise) return juce::jmax (4, juce::roundToInt ((w - 15.2f) / (4.87f * weight()))) + 1;
    return juce::jmax (4, juce::roundToInt ((w - 16.6f) / (7.1f * weight()))) + 1;
}

float Miniature::barHz (int i) const
{
    const float at = (float) i / (float) juce::jmax (1, numBars() - 1);
    if (module == ModuleId::deNoise) return 85.0f * std::pow (110.0f, at);
    const auto s = proc.readSettings().squeak;
    return s.lowHz * 0.55f * std::pow (s.highHz * 1.3f / (s.lowHz * 0.55f), at);
}

float Miniature::barHeight (int i) const
{
    const bool noise = module == ModuleId::deNoise;
    // single notes stand out a little more than they measure: the bars are a picture, not a scale
    const float hz = barHz (i), here = feed.levelAt (hz), around = 0.5f * (feed.levelAt (hz * 0.8f) + feed.levelAt (hz * 1.25f));
    return juce::jlimit (0.0f, 1.0f, (here + 0.7f * (here - around) + (noise ? 68.0f : 72.0f)) / 44.0f);
}

void Miniature::describe (std::vector<float>& s) const
{
    auto round = [] (float v, float steps) { return std::round (v * steps); };
    const auto p = proc.readSettings();
    s.clear();
    s.push_back (lit ? 1.0f : 0.0f);
    const float live = lit ? 1.0f : 0.0f;
    switch (module)
    {
        case ModuleId::deNoise:
            s.insert (s.end(), { p.noise.amount, p.noise.thresholdDb });
            for (int i = 0; i < numBars(); ++i) s.push_back (live * round (barHeight (i), 90.0f));
            break;
        case ModuleId::squeak:
            s.insert (s.end(), { p.squeak.amount, p.squeak.lowHz, p.squeak.highHz });
            for (int i = 0; i < numBars(); ++i)
            {
                s.push_back (live * round (barHeight (i), 90.0f));
                s.push_back (live * round (proc.getEngine().squeak.responseDb (barHz (i)), 3.0f));
            }
            break;
        case ModuleId::body:
            s.insert (s.end(), { (float) p.body.guitar.shape, p.body.amount, p.body.size, p.body.warmth, live * round (feed.resonance, 60.0f), live * round (proc.getEngine().body.boomDb.load(), 4.0f) });
            break;
        case ModuleId::eq:
        {
            const auto& profile = proc.getEngine().eq.profile;
            for (float v : profile.measured()) s.push_back (v);
            s.insert (s.end(), { profile.hasMeasured() ? 1.0f : 0.0f, p.eq.profile.on ? 1.0f : 0.0f, (float) p.eq.profile.target, p.eq.profile.blend, p.eq.profile.smooth, p.eq.manualOn ? 1.0f : 0.0f, p.eq.scale });
            for (int b = 0; b < limits::numBands; ++b)
                if (const auto& q = p.eq.bands[(size_t) b]; q.isActive())
                    s.insert (s.end(), { (float) b, (float) q.shape, q.freq, q.gain, q.q, (float) q.slope, live * round (proc.getEngine().eq.dynamicDb (b), 5.0f) });
            break;
        }
        case ModuleId::compress:
            s.insert (s.end(), { (float) p.comp.type, p.comp.amount, live * round (juce::jmax (-60.0f, feed.compressorIn), 4.0f) });
            break;
        case ModuleId::saturate:
            s.insert (s.end(), { (float) p.sat.type, p.sat.drive, p.sat.mix, live * round (feed.phase, 400.0f) });
            break;
        case ModuleId::widen:
            s.insert (s.end(), { (float) p.widen.type, p.widen.width, live * round (feed.mid, 60.0f), live * round (feed.side, 60.0f) });
            break;
        case ModuleId::chorus:
            s.insert (s.end(), { p.chorus.mix, p.chorus.depth, p.chorus.width, live * round (feed.sway, 120.0f), live * round (feed.phase, 240.0f) });
            break;
        case ModuleId::delay:
            s.insert (s.end(), { p.delay.mix, p.delay.feedback, p.delay.width, p.delay.seconds, p.delay.pingPong ? 1.0f : 0.0f, live * round (feed.delay, 30.0f) });
            break;
        case ModuleId::reverb:
            s.insert (s.end(), { p.reverb.mix, p.reverb.decay, p.reverb.preDelayMs, p.reverb.size, (float) p.reverb.type, live * round (feed.reverb, 40.0f) });
            break;
        case ModuleId::count:
        default: break;
    }
}

void Miniature::tick (double dt, bool isLit)
{
    lit = isLit;
    if ((clock += dt) < 1.0 / 45.0) return;
    clock = 0.0;
    describe (now);
    if (now == shown) return;
    shown = now;
    StillImage::repaintLive (*this);
}

void Miniature::paint (juce::Graphics& g)
{
    ++paints;
    const auto r = area();
    if (! lit) g.beginTransparencyLayer (0.5f);
    switch (module)
    {
        case ModuleId::deNoise:  paintNoise (g, r); break;
        case ModuleId::squeak:   paintSqueak (g, r); break;
        case ModuleId::body:     paintBody (g, r); break;
        case ModuleId::eq:       paintEq (g, r); break;
        case ModuleId::compress: paintCompress (g, r); break;
        case ModuleId::saturate: paintSaturate (g, r); break;
        case ModuleId::widen:    paintWiden (g, r); break;
        case ModuleId::chorus:   paintChorus (g, r); break;
        case ModuleId::delay:    paintDelay (g, r); break;
        case ModuleId::reverb:   paintReverb (g, r); break;
        case ModuleId::count:
        default: break;
    }
    if (! lit) g.endTransparencyLayer();
}

void Miniature::paintGround (juce::Graphics& g, std::vector<float> key, const std::function<void (juce::Graphics&)>& more) const
{
    ground.paint (g, *this, getLocalBounds(), { std::move (key), {} }, [&] (juce::Graphics& into)
    {
        style::paintWell (into, area(), 7.6f);
        if (more) more (into);
    });
}

void Miniature::paintFront (juce::Graphics& g, std::vector<float> key, const std::function<void (juce::Graphics&)>& draw) const
{
    front.paint (g, *this, getLocalBounds(), { std::move (key), {} }, draw);
}

//==============================================================================
/** The guitar as bars over a dashed line: what stays below the line is noise and goes. */
void Miniature::paintNoise (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto p = proc.readSettings().noise;
    const int n = numBars();
    const float k = weight(), x0 = r.getX() + 7.6f, pitch = (r.getWidth() - 15.2f) / (float) (n - 1), ground = r.getBottom() - 6.4f * k;
    const float high = juce::jlimit (0.0f, 1.0f, (p.thresholdDb + 90.0f) / 70.0f);
    const float line = ground - (6.0f + 14.0f * high) * k, room = line - (r.getY() + 9.0f);
    juce::Path noise, tones, dashes;
    for (int i = 0; i < n; ++i)
    {
        const float x = x0 + pitch * (float) i, hiss = ground - (ground - line) * (0.56f + 0.28f * vary (i));
        mark (noise, x, ground, hiss, 1.9f * k);
        const float tone = lit ? barHeight (i) : 0.28f + 0.5f * vary (i + 4);
        if (tone > 0.03f) mark (tones, x, hiss - 1.9f * k, line - 2.0f - tone * room, 1.9f * k);
    }
    paintGround (g, { p.amount, high }, [&] (juce::Graphics& into)
    {
        into.setColour (resting.withAlpha (1.0f - 0.55f * p.amount * p.amount));
        into.fillPath (noise);
    });
    g.setColour (warm());
    g.fillPath (tones);
    paintFront (g, { p.amount, high }, [&] (juce::Graphics& into)
    {
        for (float x = x0 - 2.0f; x < r.getRight() - 6.8f; x += 4.45f) dashes.addRoundedRectangle (x, line - 0.55f, 2.2f, 1.1f, 0.55f);
        into.setColour (purple().withAlpha (0.35f + 0.5f * juce::jmin (1.0f, p.amount * 4.0f)));
        into.fillPath (dashes);
    });
}

/** Bars of the range squeaks live in. What is caught lights up, the part that is taken away stays as a shadow above it. */
void Miniature::paintSqueak (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto p = proc.readSettings().squeak;
    const int n = numBars();
    const float k = weight(), x0 = r.getX() + 8.3f, pitch = (r.getWidth() - 16.6f) / (float) (n - 1), ground = r.getBottom() - 6.4f * k, room = ground - r.getY() - 9.0f;
    paintGround (g, {});
    juce::Path in, out;                         // bars that caught nothing, in the range and outside it
    for (int i = 0; i < n; ++i)
    {
        const float x = x0 + pitch * (float) i, hz = barHz (i);
        const float taken = lit ? -proc.getEngine().squeak.responseDb (hz) : 0.0f;
        const bool inside = hz >= p.lowHz && hz <= p.highHz;
        const float height = juce::jmax (0.05f, lit ? barHeight (i) : 0.75f - 0.55f * (float) i / (float) n + 0.12f * vary (i));
        const float top = ground - room * height, caught = juce::jlimit (0.0f, 1.0f, taken / 3.0f);
        if (taken > 0.3f) mark (g, x, ground, juce::jmax (r.getY() + 5.0f, top - room * taken / 34.0f), 2.4f * k, purple().withAlpha (0.36f * caught));
        if (caught > 0.0f) mark (g, x, ground, top, 2.4f * k, grey.withMultipliedAlpha (inside ? 1.0f : 0.5f).interpolatedWith (purple(), caught));
        else mark (inside ? in : out, x, ground, top, 2.4f * k);
    }
    g.setColour (grey);
    g.fillPath (in);
    g.setColour (grey.withMultipliedAlpha (0.5f));
    g.fillPath (out);
}

/** The guitar from above. Its rings open with the notes the body answers to. */
void Miniature::paintBody (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto p = proc.readSettings().body;
    const float k = weight(), breath = lit ? feed.resonance * (0.25f + 0.75f * p.amount) : 0.0f, boom = lit ? juce::jlimit (0.0f, 1.0f, -proc.getEngine().body.boomDb.load() / 9.0f) : 0.0f;
    const float unit = juce::jmin (0.81f * r.getWidth(), r.getHeight() * 1.0f) * (0.94f + 0.12f * p.size);
    const juce::Point<float> middle (r.getCentreX(), r.getCentreY());
    auto ring = [&] (float inset)
    {
        juce::Path path;
        const auto points = guitar::outline (p.guitar.shape, inset, 48);
        for (size_t i = 0; i < points.size(); ++i)
        {
            const juce::Point<float> at (middle.x + (points[i].x - 0.5f) * unit, middle.y + points[i].y * unit);
            if (i == 0) path.startNewSubPath (at); else path.lineTo (at);
        }
        path.closeSubPath();
        return path;
    };
    const auto edge = ring (1.0f);
    const std::vector<float> looks { (float) p.guitar.shape, unit };
    paintGround (g, { looks[0], looks[1], boom }, [&] (juce::Graphics& into)
    {
        into.setColour (juce::Colours::white.withAlpha (0.05f).overlaidWith (style::liveColour().withAlpha (0.28f * boom)));
        into.fillPath (edge);
    });
    const int rings = k > 1.0f ? 6 : 4;
    for (int i = 0; i < rings; ++i)
    {
        const float at = (float) (i + 1) / (float) (rings + 1);
        const float inset = 1.0f - 0.685f * at + 0.07f * breath * at * (1.0f + std::sin (at * 5.0f));
        g.setColour (purple().withAlpha ((0.16f + 0.34f * juce::jmin (1.0f, p.amount * 1.8f) + 0.32f * breath) * (1.15f - 0.7f * at)));
        g.strokePath (ring (juce::jmin (0.95f, inset)), juce::PathStrokeType (0.95f * k, juce::PathStrokeType::curved));
    }
    paintFront (g, looks, [&] (juce::Graphics& into)
    {
        into.setColour (warm());
        into.strokePath (edge, juce::PathStrokeType (1.5f * k, juce::PathStrokeType::curved));
        const auto hole = juce::Rectangle<float> (2.0f * guitar::holeRadius * unit, 2.0f * guitar::holeRadius * unit).withCentre ({ middle.x + (0.63f - 0.5f) * unit, middle.y });
        into.setColour (juce::Colour (0xff0d0c0f));
        into.fillEllipse (hole);
        into.setColour (warm());
        into.drawEllipse (hole, 1.35f * k);
    });
}

/** The curve that is heard: the profile as a purple layer, the sum of both layers as a line. */
void Miniature::paintEq (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto p = proc.readSettings().eq;
    const auto& eq = proc.getEngine().eq;
    const auto measured = eq.profile.measured();
    const bool known = eq.profile.hasMeasured();
    const double fs = proc.getSampleRateOrDefault();
    const float k = weight(), x0 = r.getX() + 5.5f, x1 = r.getRight() - 5.5f, mid = r.getCentreY(), half = r.getHeight() * 0.5f - 7.0f;
    constexpr int steps = Curve::steps;
    auto hzAt = [] (int i) { return 30.0f * std::pow (16000.0f / 30.0f, (float) i / steps); };
    auto movesNow = [&] (int b) { return lit && p.bands[(size_t) b].isDynamic(); };
    // worked out when something was set; only bands that move with the music are added every time
    if (! curve.ready || ! (curve.params.profile == p.profile) || curve.params.bands != p.bands || curve.params.manualOn != p.manualOn || ! juce::exactlyEqual (curve.params.scale, p.scale)
        || curve.known != known || curve.measured != measured || ! juce::exactlyEqual (curve.sampleRate, fs) || curve.lit != lit)
    {
        curve.ready = true;
        curve.params = p;
        curve.known = known;
        curve.measured = measured;
        curve.sampleRate = fs;
        curve.lit = lit;
        for (int i = 0; i <= steps; ++i)
        {
            curve.profile[(size_t) i] = curve.sum[(size_t) i] = Profile::appliedDb (measured, known, p.profile, hzAt (i));
            if (p.manualOn)
                for (int b = 0; b < limits::numBands; ++b)
                    if (p.bands[(size_t) b].isActive() && ! movesNow (b)) curve.sum[(size_t) i] += Eq::bandDb (p.bands[(size_t) b], p.scale, 0.0f, fs, hzAt (i));
        }
    }
    const auto& profile = curve.profile;
    auto sum = curve.sum;
    if (p.manualOn)
        for (int b = 0; b < limits::numBands; ++b)
            if (p.bands[(size_t) b].isActive() && movesNow (b))
                for (int i = 0; i <= steps; ++i) sum[(size_t) i] += Eq::bandDb (p.bands[(size_t) b], p.scale, eq.dynamicDb (b), fs, hzAt (i));
    auto line = [&] (const std::array<float, steps + 1>& db)
    {
        juce::Path path;
        for (int i = 0; i <= steps; ++i)
        {
            const juce::Point<float> at (x0 + (x1 - x0) * (float) i / steps, mid - half * juce::jlimit (-1.0f, 1.0f, db[(size_t) i] / 15.0f));
            if (i == 0) path.startNewSubPath (at); else path.lineTo (at);
        }
        return path;
    };
    auto area = [&] (juce::Path path) { path.lineTo (x1, mid); path.lineTo (x0, mid); path.closeSubPath(); return path; };
    const bool layer = known && p.profile.on && p.profile.blend > 0.005f;
    std::vector<float> key { layer ? 1.0f : 0.0f };
    if (layer) key.insert (key.end(), profile.begin(), profile.end());
    paintGround (g, std::move (key), [&] (juce::Graphics& into)
    {
        into.setColour (juce::Colours::white.withAlpha (0.1f));
        into.fillRect (x0, mid - 0.35f, x1 - x0, 0.7f);
        if (! layer) return;
        into.setColour (purple().withAlpha (0.2f));
        into.fillPath (area (line (profile)));
        into.setColour (purple().withAlpha (0.6f));
        into.strokePath (line (profile), stroke (0.95f * k));
    });
    g.setColour (warm().withAlpha (0.08f));
    g.fillPath (area (line (sum)));
    g.setColour (warm());
    g.strokePath (line (sum), stroke (1.6f * k));
}

/** In against out, with the guitar as a point on it. Purple is what is taken away. */
void Miniature::paintCompress (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto p = proc.readSettings().comp;
    const float k = weight(), x0 = r.getX() + 0.131f * r.getWidth(), x1 = r.getX() + 0.876f * r.getWidth(), y0 = r.getBottom() - 5.4f * k, y1 = r.getY() + 5.4f * k;
    constexpr float lo = -48.0f;
    constexpr int steps = 48;
    auto px = [&] (float db) { return juce::jmap (db, lo, 0.0f, x0, x1); };
    auto py = [&] (float db) { return juce::jmap (juce::jmax (lo, db), lo, 0.0f, y0, y1); };
    auto held = [&] (float db) { return juce::jmin (0.0f, Compress::staticGainDb (p, db)); };
    auto line = [&] (float part, int from)
    {
        juce::Path path;
        for (int i = from; i <= steps; ++i)
        {
            const float in = lo * (1.0f - (float) i / steps);
            const juce::Point<float> at (px (in), py (in + part * held (in)));
            if (i == from) path.startNewSubPath (at); else path.lineTo (at);
        }
        return path;
    };
    paintGround (g, { (float) p.type, p.amount }, [&] (juce::Graphics& into)
    {
        int knee = 0;
        while (knee < steps && held (lo * (1.0f - (float) knee / steps)) > -0.25f) ++knee;
        if (knee < steps)
        {
            auto taken = line (1.0f, knee);
            taken.lineTo (px (0.0f), py (0.0f));
            taken.closeSubPath();
            into.setColour (style::liveColour().withAlpha (0.22f));
            into.fillPath (taken);
            into.setColour (purple().withAlpha (0.48f));
            for (float part : { 0.34f, 0.67f }) into.strokePath (line (part, knee), juce::PathStrokeType (0.9f * k));
            juce::Path dashes;
            const float pattern[] = { 2.0f, 2.6f };
            juce::Path straight;
            straight.startNewSubPath (px (lo * (1.0f - (float) knee / steps)), py (lo * (1.0f - (float) knee / steps)));
            straight.lineTo (px (0.0f), py (0.0f));
            juce::PathStrokeType (0.85f).createDashedStroke (dashes, straight, pattern, 2);
            into.setColour (grey.withAlpha (0.8f));
            into.fillPath (dashes);
        }
        into.setColour (warm());
        into.strokePath (line (1.0f, 0), stroke (1.6f * k));
    });
    const float in = lit ? juce::jlimit (lo, 0.0f, feed.compressorIn) : lo;
    if (const float there = juce::jlimit (0.0f, 1.0f, (in - lo) / 6.0f); there > 0.01f)
    {
        g.setColour (st::Theme::get().silkMark.withAlpha (there));
        g.fillEllipse (juce::Rectangle<float> (5.7f * k, 5.7f * k).withCentre ({ px (in), py (in + held (in)) }));
    }
}

/** A wave, and what becomes of it. */
void Miniature::paintSaturate (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto p = proc.readSettings().sat;
    const float k = weight(), x0 = r.getX() + 0.104f * r.getWidth(), x1 = r.getRight() - 0.104f * r.getWidth(), mid = r.getCentreY(), half = 0.36f * r.getHeight();
    const float periods = 1.31f * (r.getWidth() > 80.0f ? 1.15f : 1.0f);
    constexpr int steps = 72;
    juce::Path clean, driven;
    std::array<float, steps + 1> a, b;
    for (int i = 0; i <= steps; ++i)
    {
        const float in = std::sin (juce::MathConstants<float>::twoPi * (periods * (float) i / steps + feed.phase));
        a[(size_t) i] = mid - half * in;
        b[(size_t) i] = mid - half * juce::jlimit (-1.1f, 1.1f, in + p.mix * (Saturate::shape (p.type, p.drive, in) - in));
        const float x = x0 + (x1 - x0) * (float) i / steps;
        if (i == 0) { clean.startNewSubPath (x, a[0]); driven.startNewSubPath (x, b[0]); } else { clean.lineTo (x, a[(size_t) i]); driven.lineTo (x, b[(size_t) i]); }
    }
    auto between = driven;
    for (int i = steps; i >= 0; --i) between.lineTo (x0 + (x1 - x0) * (float) i / steps, a[(size_t) i]);
    between.closeSubPath();
    paintGround (g, {}, [&] (juce::Graphics& into)
    {
        into.setColour (juce::Colours::white.withAlpha (0.1f));
        into.fillRect (x0, mid - 0.35f, x1 - x0, 0.7f);
    });
    g.setColour (style::liveColour().withAlpha (0.32f));
    g.fillPath (between);
    g.setColour (purple().withAlpha (0.62f));
    g.strokePath (clean, stroke (1.05f * k));
    g.setColour (warm());
    g.strokePath (driven, stroke (1.6f * k));
}

/** The room between the speakers: the middle in grey, the sides in purple. */
void Miniature::paintWiden (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto p = proc.readSettings().widen;
    const float pi = juce::MathConstants<float>::pi;
    const float radius = juce::jmin (0.42f * r.getWidth(), r.getHeight() - 19.0f);
    const bool big = radius > 40.0f;
    const float inner = (big ? 0.3f : 0.25f) * radius;
    const juce::Point<float> c (r.getCentreX(), r.getBottom() - 7.5f * (big ? 1.35f : 1.0f));
    paintGround (g, {}, [&] (juce::Graphics& into)
    {
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, radius, radius, 0.0f, -0.472f * pi, 0.472f * pi, true);
        into.setColour (juce::Colours::white.withAlpha (0.1f));
        into.strokePath (arc, juce::PathStrokeType (0.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    });
    const int rays = big ? 23 : 17;                                                    // on each side
    const float mid = lit ? 0.25f + 0.75f * feed.mid : 0.75f, side = juce::jmin (1.0f, p.width * 1.9f) * (lit ? 0.3f + 0.7f * juce::jmax (feed.side, 0.6f * feed.mid) : 0.8f);
    for (int i = -rays; i <= rays; ++i)
    {
        const float a = (float) i / (float) rays, off = std::abs (a);
        const float centre = std::exp (-std::pow (off / 0.2f, 2.0f)), wing = std::exp (-std::pow ((off - 0.6f) / 0.28f, 2.0f));
        const float rough = 0.8f + 0.2f * vary (std::abs (i) * 5 + (i < 0 ? 3 : 0));
        const float length = (0.05f + 0.52f * rough * juce::jmax (mid * centre, side * wing)) * radius;
        const bool sides = off > 0.24f;
        juce::Path ray;
        ray.startNewSubPath (c.getPointOnCircumference (inner, a * 0.472f * pi));
        ray.lineTo (c.getPointOnCircumference (inner + length, a * 0.472f * pi));
        g.setColour (sides ? purple().withAlpha (0.35f + 0.6f * juce::jmin (1.0f, p.width * 4.0f)) : grey);
        g.strokePath (ray, stroke (big ? 1.7f : 1.35f));
    }
}

/** The guitar and its copy, drifting apart and together. */
void Miniature::paintChorus (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto p = proc.readSettings().chorus;
    const float k = weight(), x0 = r.getX() + 0.108f * r.getWidth(), x1 = r.getRight() - 0.1f * r.getWidth(), mid = r.getCentreY(), half = 0.2785f * r.getHeight(), twoPi = juce::MathConstants<float>::twoPi;
    const float sway = lit ? std::sin (twoPi * feed.sway) : 0.0f;
    const float apart = 0.1f + 0.2f * juce::jmin (1.0f, 0.5f + p.depth) * (1.0f + 0.45f * sway * p.depth), on = lit ? feed.phase : 0.0f;
    constexpr int steps = 64;
    auto wave = [&] (float shift, float size)
    {
        juce::Path path;
        for (int i = 0; i <= steps; ++i)
        {
            const float at = (float) i / steps;
            const juce::Point<float> point (x0 + (x1 - x0) * at, mid - half * size * std::sin (twoPi * (1.05f * at + shift + on)));
            if (i == 0) path.startNewSubPath (point); else path.lineTo (point);
        }
        return path;
    };
    const float strength = 0.45f + 0.55f * juce::jmin (1.0f, p.mix * 5.0f);
    paintGround (g, {});
    for (auto [colour, shift, strong] : { std::tuple<juce::Colour, float, float> { purple(), 0.0f, strength }, { warm(), apart, 1.0f } })
    {
        int thread = 0;
        for (float size : { 0.6f, 0.8f }) { g.setColour (colour.withAlpha ((0.2f + 0.12f * (float) thread++) * strong)); g.strokePath (wave (shift, size), juce::PathStrokeType (0.8f, juce::PathStrokeType::curved)); }
        g.setColour (colour.withAlpha (strong));
        g.strokePath (wave (shift, 1.0f), stroke (1.5f * k));
    }
}

/** The note and its echoes, left above and right below the line. */
void Miniature::paintDelay (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto p = proc.readSettings().delay;
    const float k = weight(), mid = r.getCentreY(), half = 0.4125f * r.getHeight(), gap = 1.9f * k, w = 2.9f * k, x0 = r.getX() + 7.3f * k, last = r.getRight() - 6.0f * k;
    const float pitch = 11.2f * k * juce::jlimit (0.62f, 1.6f, std::pow (p.seconds / 0.375f, 0.4f));
    paintGround (g, {}, [&] (juce::Graphics& into)
    {
        into.setColour (juce::Colours::white.withAlpha (0.1f));
        into.fillRect (x0 + 0.5f, mid - 0.35f, last - x0 - 2.0f, 0.7f);
        mark (into, x0, mid - gap, mid - gap - half, w, dry);
        mark (into, x0, mid + gap, mid + gap + half, w, dry);
    });
    const float first = 0.55f + 0.45f * juce::jmin (1.0f, 2.0f * p.mix), ratio = std::pow (juce::jmax (0.0f, p.feedback), 0.35f);
    const int most = juce::jmax (1, (int) ((last - x0) / pitch));
    float size = p.mix > 0.001f ? first : 0.0f;
    for (int i = 1; i <= most && size > 0.03f; ++i, size *= ratio)
    {
        const bool left = i % 2 == 1;
        const float far = p.pingPong ? 1.0f - 0.92f * juce::jmin (1.0f, 0.25f + p.width) : 1.0f - 0.45f * p.width, near = p.pingPong ? 1.0f : 1.0f + 0.2f * p.width;
        const float up = half * juce::jmin (1.0f, size * (left ? near : far)), down = half * juce::jmin (1.0f, size * (left ? far : near));
        const auto c = purple().withAlpha (juce::jmax (0.3f, 1.06f - 0.18f * (float) i) * (lit ? 0.8f + 0.2f * feed.delay : 1.0f));
        const float x = x0 + pitch * (float) i;
        mark (g, x, mid - gap, mid - gap - up, w, c);
        mark (g, x, mid + gap, mid + gap + down, w, c);
    }
}

/** The note and the room that answers. */
void Miniature::paintReverb (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto p = proc.readSettings().reverb;
    const float k = weight(), mid = r.getCentreY(), x0 = r.getX() + 8.9f * k, pitch = 4.29f * k, w = 2.1f * k;
    const float full = 0.795f * r.getHeight() * (0.75f + 0.25f * juce::jmin (1.0f, p.mix / 0.28f)) * (p.mix > 0.001f ? 1.0f : 0.0f);
    paintGround (g, {}, [&] (juce::Graphics& into) { mark (into, x0, mid - 0.39f * r.getHeight(), mid + 0.39f * r.getHeight(), 3.6f * k, dry); });
    const float start = x0 + 8.2f * k + pitch * juce::jlimit (0.0f, 2.0f, (p.preDelayMs - 15.0f) / 60.0f), fall = 0.75f * std::pow (1.6f / juce::jmax (0.1f, p.decay), 0.75f);
    const int n = juce::jmax (1, (int) ((r.getRight() - 6.0f * k - start) / pitch) + 1);
    static constexpr float uneven[] = { 1.0f, 1.0f, 1.0f, 0.96f, 0.98f, 1.03f, 0.82f, 1.04f, 0.82f, 0.98f, 0.9f };
    for (int i = 0; i < n; ++i)
    {
        const float breath = lit ? 0.9f + 0.1f * feed.reverb : 1.0f;
        const float h = full * uneven[i % 11] * (i == 0 ? 1.0f : breath) / (1.0f + fall * (float) i);
        if (h < 1.0f) break;
        mark (g, start + pitch * (float) i, mid - 0.5f * h, mid + 0.5f * h, w, purple().withAlpha (1.0f - 0.64f * (float) i / (float) juce::jmax (8, n - 1)));
    }
}

} // namespace stag
