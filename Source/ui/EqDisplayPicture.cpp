#include "EqDisplay.h"

// The moving picture of the EQ display: spectrum, curves and the pictures of the other effects, written column by column.
namespace stag
{

namespace
{
    float clamp01 (float v) noexcept { return juce::jlimit (0.0f, 1.0f, v); }
    juce::Colour lighter (juce::Colour c, float white) { return c.interpolatedWith (juce::Colours::white, white); }

    bool hasGainCurve (ModuleId m) { return m == ModuleId::deNoise || m == ModuleId::squeak || m == ModuleId::body; }

    /** What an effect leaves alone below and above (Hz). 0 = nothing. */
    struct Edges { float low = 0.0f, high = 0.0f; const char* lowName = ""; const char* highName = ""; };
    Edges edgesOf (const EngineSettings& s, ModuleId m)
    {
        Edges e;
        auto cuts = [&e] (float low, float high)
        {
            if (low > 20.5f)     { e.low = low;   e.lowName = "Low Cut"; }
            if (high < 19900.0f) { e.high = high; e.highName = "High Cut"; }
        };
        switch (m)
        {
            case ModuleId::squeak:   e.low = s.squeak.lowHz; e.high = s.squeak.highHz; e.lowName = "From"; e.highName = "To"; break;
            case ModuleId::saturate: cuts (s.sat.lowCutHz, 20000.0f); break;
            case ModuleId::widen:    if (s.widen.monoBelowHz > 20.5f) { e.low = s.widen.monoBelowHz; e.lowName = "Mono Below"; } break;
            case ModuleId::chorus:   cuts (s.chorus.lowCutHz, s.chorus.highCutHz); break;
            case ModuleId::delay:    cuts (s.delay.lowCutHz, s.delay.highCutHz); break;
            case ModuleId::reverb:   cuts (s.reverb.lowCutHz, s.reverb.highCutHz); break;
            case ModuleId::deNoise: case ModuleId::body: case ModuleId::eq: case ModuleId::compress: case ModuleId::count: break;
        }
        return e;
    }

    bool isOnNow (const EngineSettings& s, ModuleId m)
    {
        switch (m)
        {
            case ModuleId::deNoise:  return s.noise.on;
            case ModuleId::squeak:   return s.squeak.on;
            case ModuleId::body:     return s.body.on;
            case ModuleId::compress: return s.comp.on;
            case ModuleId::saturate: return s.sat.on;
            case ModuleId::widen:    return s.widen.on;
            case ModuleId::chorus:   return s.chorus.on;
            case ModuleId::delay:    return s.delay.on;
            case ModuleId::reverb:   return s.reverb.on;
            case ModuleId::eq: case ModuleId::count: break;
        }
        return s.eq.on;
    }
}

/** The picture of the open effect. Another one waits until the last has faded. Returns true when something in it moves. */
bool EqDisplay::updateEffect (double dt)
{
    const auto wanted = view.openCard();
    bool moves = false;
    if (effect != wanted)
    {
        effectIn.setTarget (0.0f);
        if (effect == ModuleId::eq || effectIn.current < 0.02f)
        {
            effect = wanted;
            effectIn.snap (0.0f);
            effectDb.assign (hz.size(), 0.0f);
            effectOn.snap (isOnNow (settings, effect) ? 1.0f : 0.0f);
            moves = true;
        }
    }
    if (effect == wanted) effectIn.setTarget (effect == ModuleId::eq ? 0.0f : 1.0f);
    moves = effectIn.tick (dt, effectIn.target < 0.5f ? 22.0f : 12.0f) || moves;
    if (effect == ModuleId::eq) return moves;

    effectOn.setTarget (isOnNow (settings, effect) ? 1.0f : 0.0f);
    moves = effectOn.tick (dt, 12.0f) || moves;
    const auto& engine = proc.getEngine();
    if (effect == ModuleId::compress)
    {
        history.update();
        const double was = scroll.getPosition();
        scroll.update (dt, history.end(), history.getFrameRate());
        const float threshold = Compress::thresholdDb (settings.comp);
        moves = moves || ! juce::exactlyEqual (std::exchange (effectMarks[0], threshold), threshold);
        return moves || std::abs (scroll.getPosition() - was) > 1.0e-6;
    }
    if (hasGainCurve (effect))
    {
        const float glide = 1.0f - std::exp (-(effect == ModuleId::body ? 18.0f : 26.0f) * (float) dt);
        float most = 0.0f;
        for (size_t k = 0; k < hz.size(); ++k)
        {
            const float target = effect == ModuleId::deNoise ? engine.noise.responseDb (hz[k])
                               : effect == ModuleId::squeak  ? engine.squeak.responseDb (hz[k])
                                                             : Body::responseDb (settings.body, sampleRate, hz[k]);
            const float move = (target - effectDb[k]) * glide;
            effectDb[k] += move;
            most = juce::jmax (most, std::abs (move));
        }
        moves = moves || most > 0.003f;
    }
    if (effect == ModuleId::deNoise)
    {
        const float known = engine.noise.noiseFloorDb();
        const float was = noiseFloor;
        noiseFloor = known <= -119.0f || was <= -119.0f ? known : was + (known - was) * (1.0f - std::exp (-6.0f * (float) dt));
        moves = moves || std::abs (noiseFloor - was) > 0.01f;
    }
    const auto edges = edgesOf (settings, effect);
    const bool boom = effect == ModuleId::body && settings.body.boom > 0.001f;
    const std::array<float, 4> marks { edges.low, edges.high, boom ? engine.body.boomHz.load() : 0.0f, boom ? engine.body.boomDb.load() : 0.0f };
    if (marks != effectMarks) { effectMarks = marks; moves = true; }
    return moves;
}

//==============================================================================
void EqDisplay::toColumns (const Samples& db, Columns& y) const { toColumns (db, y, 2.0f, lineBottom()); }

void EqDisplay::toColumns (const Samples& db, Columns& y, float highest, float lowest) const
{
    const auto n = (size_t) raster.size();
    y.resize (n);
    for (size_t i = 0; i < n; ++i) y[i] = juce::jlimit (highest, lowest, yForDb (sampleAt (db, raster.xAt ((int) i))));
}

void EqDisplay::render()
{
    const auto n = (size_t) raster.size();
    const float w = (float) getWidth();
    everywhere.assign (n, 1.0f);
    bottomLine.assign (n, tall() + 6.0f);
    const float levels = effect == ModuleId::compress ? smoothstep (effectIn.current) : 0.0f;
    raster.backdrop();
    renderGrid();

    // fades a little where the numbers are read
    across.resize (n);
    for (size_t i = 0; i < n; ++i) across[i] = 1.0f - 0.35f * clamp01 ((raster.xAt ((int) i) - w + 70.0f) / 40.0f);
    if (levels < 1.0f) renderSpectrum (1.0f - levels, 1.0f - levels);
    if (levels > 0.0f) renderLevels (levels * (0.4f + 0.6f * effectOn.current));
    renderProfile();
    renderEffect();
    renderListening();
    renderSum();
}

void EqDisplay::renderGrid()
{
    const auto white = juce::Colours::white;
    const float levels = effect == ModuleId::compress ? smoothstep (effectIn.current) : 0.0f;
    if (levels < 1.0f)
    {
        for (int db : { 12, 6, -6, -12 })
        {
            a.assign ((size_t) raster.size(), yForDb ((float) db));
            raster.line (a, 0.7f, white, 0.03f * (1.0f - levels), everywhere);
        }
        a.assign ((size_t) raster.size(), yForDb (0.0f));
        raster.line (a, 0.8f, white, 0.06f * (1.0f - 0.4f * levels), everywhere);
        for (int f : { 50, 100, 200, 500, 1000, 2000, 5000, 10000 })
            raster.upright (xForHz ((float) f), 24.0f, tall(), 0.04f * (1.0f - levels));
    }
    if (levels > 0.0f)
        for (int db : { 0, -12, -24, -36, -48 })
        {
            a.assign ((size_t) raster.size(), levelY ((float) db));
            raster.line (a, 0.7f, white, 0.035f * levels, everywhere);
        }
}

/** The guitar behind the EQ as a soft body under one clear line with threads that lean towards the floor, and the guitar
    before the EQ as a thin line. */
void EqDisplay::renderSpectrum (float strength, float beforeStrength)
{
    const auto grey = st::Theme::get().spectrum;
    const auto n = (size_t) raster.size();
    const float floor = (float) freeHeight + 1.0f;
    const juce::Rectangle<float> r (0.0f, 44.0f, (float) getWidth(), floor - 44.0f);
    auto read = [&] (const st::SpectrumAnalyzer& analyzer, Columns& y)
    {
        y.assign (n, floor + 4.0f);
        const auto path = analyzer.createPath (r, -84.0f, -14.0f, 20.0f, 20000.0f, false);
        for (juce::PathFlatteningIterator i (path, {}, 0.2f); i.next();)
            for (int k = juce::jmax (0, (int) (i.x1 / raster.pixel()) - 1); k < raster.size() && raster.xAt (k) <= i.x2; ++k)
                if (const float x = raster.xAt (k); x >= i.x1) y[(size_t) k] = juce::jmin (floor + 4.0f, juce::jmap (x, i.x1, i.x2, i.y1, i.y2));
    };
    read (after, a);
    raster.body (a, bottomLine, grey, 0.36f * strength, 0.0f, 0.0f, floor + 2.0f, across);
    // the lines sink into the floor instead of running along it
    auto sink = [&] (const Columns& y) { c.resize (n); for (size_t i = 0; i < n; ++i) c[i] = across[i] * clamp01 ((floor - 1.0f - y[i]) / 10.0f); };
    sink (a);
    for (int k = 1; k <= 7; ++k)
    {
        const float lean = 0.114f * (float) k;
        b.resize (n);
        for (size_t i = 0; i < n; ++i) b[i] = a[i] + (floor + 3.0f - a[i]) * lean;
        raster.line (b, 0.75f, grey, (0.165f - 0.018f * (float) k) * strength, c);
    }
    read (before, b);
    sink (b);
    raster.line (b, 0.8f, grey, 0.3f * beforeStrength, c);
    sink (a);
    raster.line (a, 1.35f, grey, 0.86f * strength, c);
}

/** The analyzed layer. It lies underneath: quiet while the manual bands are edited, strong on its own tab. */
void EqDisplay::renderProfile()
{
    const float tab = profileTab.current * front.current, in = profileIn.current * (0.4f + 0.6f * eqOn.current) * (1.0f - 0.75f * listenIn.current);
    const float there = in * (0.35f + 0.65f * front.current);
    const auto purple = style::liveColour();
    const auto n = (size_t) raster.size();
    const float raw = matchIn.current * tab * (1.0f - listenIn.current) * (0.4f + 0.6f * eqOn.current);
    if (raw > 0.01f)
    {
        toColumns (match, a);
        raster.line (a, 0.95f, purple, 0.42f * raw, everywhere);
    }
    if (there < 0.005f) return;
    Samples& shown = scratchDb;
    shown.resize (applied.size());
    for (size_t k = 0; k < shown.size(); ++k) shown[k] = applied[k] * profileIn.current;
    toColumns (shown, a);
    const float zero = yForDb (0.0f);
    b.resize (n);
    c.resize (n);
    for (size_t i = 0; i < n; ++i) { b[i] = juce::jmin (a[i], zero); c[i] = juce::jmax (a[i], zero); }
    const float fill = 0.105f + 0.1f * tab;
    raster.body (b, c, purple, fill * there, 0.0f, fill * there, 1.0f, everywhere);
    if (tab > 0.01f)
        for (float part : { 0.25f, 0.5f, 0.75f })
        {
            for (size_t i = 0; i < n; ++i) b[i] = zero + (a[i] - zero) * part;
            raster.line (b, 0.7f, purple, 0.36f * tab * there, everywhere);
        }
    if (tab > 0.01f) raster.glow (a, 4.0f, 5.0f, purple, 0.16f * tab * there, everywhere);
    raster.line (a, 1.1f + 0.8f * tab, lighter (purple, 0.18f * tab), (0.78f + 0.22f * tab) * there, everywhere);
}

/** While it listens: the average of what has been heard, laid over the spectrum. */
void EqDisplay::renderListening()
{
    const auto& prof = proc.getEngine().eq.profile;
    const float in = listenIn.current * smoothstep (prof.progress() / 0.06f);
    if (listenIn.current < 0.01f) { listenPlaced = false; return; }
    if (in < 0.01f) return;
    const auto n = (size_t) raster.size();
    const auto heardNow = prof.listening();
    constexpr float perDb = 283.0f / 70.0f;              // of the spectrum, see renderSpectrum
    // third octaves hold 3 dB per octave more than the analyser's lines, which are tilted by 3.6
    const double first = profilebands::freq (0);
    std::array<float, profilebands::count> at {};
    for (int i = 0; i < profilebands::count; ++i) at[(size_t) i] = heardNow[(size_t) i] + 0.59f * (float) std::log2 (profilebands::freq (i) / 1000.0);
    auto value = [&] (float f)
    {
        const float u = juce::jlimit (0.0f, (float) profilebands::count - 1.001f, 3.0f * (float) std::log2 ((double) f / first));
        const size_t k = (size_t) u;
        const float s = u - (float) k;
        auto v = [&at] (int i) { return at[(size_t) juce::jlimit (0, profilebands::count - 1, i)]; };
        const float p0 = v ((int) k - 1), p1 = v ((int) k), p2 = v ((int) k + 1), p3 = v ((int) k + 2);
        return p1 + 0.5f * s * (p2 - p0 + s * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + s * (3.0f * (p1 - p2) + p3 - p0)));
    };
    // its height: through the middle of the spectrum it is the average of
    const auto& levels = after.getLevelsDb();
    double sum = 0.0;
    int count = 0;
    for (int i = 0; i < after.getNumPoints(); ++i)
        if (const float f = after.getFrequencyForPoint (i); f > 90.0f && f < 6000.0f && levels[(size_t) i] > -84.0f) { sum += levels[(size_t) i] - value (f); ++count; }
    if (count > after.getNumPoints() / 4)
    {
        const float offset = (float) (sum / count) + 2.0f;
        listenOffset = listenPlaced ? listenOffset + (offset - listenOffset) * 0.04f : offset;
        listenPlaced = true;
    }
    a.resize (n);
    c.resize (n);
    const float floor = (float) freeHeight + 1.0f, slope = at[(size_t) profilebands::count - 1] - at[(size_t) profilebands::count - 2];
    for (size_t i = 0; i < n; ++i)
    {
        const float f = hzForX (raster.xAt ((int) i)), below = juce::jmax (0.0f, std::log2 (50.0f / f)), above = juce::jmax (0.0f, std::log2 (f / 16000.0f));
        a[i] = juce::jlimit (30.0f, lineBottom(), floor - (value (f) + listenOffset + 84.0f - 26.0f * below * below + (3.0f * slope - 9.0f * above) * above) * perDb);
        c[i] = clamp01 (1.0f - juce::jmax (0.0f, below - 0.35f)) * clamp01 ((lineBottom() - 1.0f - a[i]) / 14.0f);
    }
    const auto ink = lighter (style::liveColour(), 0.18f);
    raster.glow (a, 5.0f, 6.0f, style::liveColour(), 0.3f * in, c);
    raster.line (a, 1.9f, ink, in, c);
}

/** The warm white line, what is heard. Around the selected band: how far its dynamics can take it. */
void EqDisplay::renderSum()
{
    const auto ink = lighter (style::controlColour(), 0.2f);
    const auto n = (size_t) raster.size();
    const float tab = profileTab.current, in = front.current, life = 0.4f + 0.6f * eqOn.current;
    const float lit = in * (1.0f - tab);

    for (int s = 0; s < 5; ++s)
        if (sumShown[(size_t) s] && s != mainSum)
        {
            toColumns (sums[(size_t) s], a);
            raster.line (a, 1.0f, ink, (0.3f + 0.12f * lit) * life, everywhere);
        }

    toColumns (main, a);
    const float area = smoothstep (areaIn.current) * lit * life;
    if (area > 0.01f && selected >= 0)
    {
        toColumns (still, b);
        toColumns (far, c);
        Columns& top = levelIn; Columns& low = levelOut; Columns& part = levelAcross;       // not in use: this is the EQ's own picture
        top.resize (n);
        low.resize (n);
        part.resize (n);
        for (size_t i = 0; i < n; ++i)
        {
            top[i] = juce::jmin (b[i], c[i]);
            low[i] = juce::jmax (b[i], c[i]);
            part[i] = clamp01 ((low[i] - top[i] - 0.4f) / 3.0f);             // only where the band reaches
        }
        raster.body (top, low, ink, 0.135f * area, 0.0f, 0.135f * area, 1.0f, part);
        raster.line (b, 0.9f, ink, 0.6f * area, part);
        for (size_t i = 0; i < n; ++i)
        {
            const float x = raster.xAt ((int) i), phase = std::fmod (x, 4.95f);
            part[i] *= clamp01 ((1.05f - std::abs (phase - 2.475f)) / raster.pixel() + 0.5f);
        }
        raster.line (c, 1.4f, ink, 0.95f * area, part);
    }
    if (lit > 0.01f) raster.glow (a, 5.0f, 8.5f, ink, 0.2f * lit * life, everywhere);
    raster.line (a, 1.15f + 0.65f * lit, ink, (0.6f * (0.72f + 0.28f * in) + (1.0f - 0.6f) * lit) * life, everywhere);
}

//==============================================================================
/** Gain over frequency, as a layer between 0 dB and its curve. */
void EqDisplay::renderGain (const Samples& db, float strength)
{
    const auto purple = style::liveColour();
    const auto n = (size_t) raster.size();
    const float zero = yForDb (0.0f);
    toColumns (db, a);
    b.resize (n);
    c.resize (n);
    Columns& part = gainAcross;
    part.resize (n);
    for (size_t i = 0; i < n; ++i)
    {
        b[i] = juce::jmin (a[i], zero);
        c[i] = juce::jmax (a[i], zero);
        part[i] = 0.35f + 0.65f * clamp01 ((c[i] - b[i]) / 4.0f);           // where nothing happens the line rests
    }
    raster.body (b, c, purple, 0.2f * strength, 0.0f, 0.2f * strength, 1.0f, everywhere);
    for (float share : { 0.25f, 0.5f, 0.75f })
    {
        for (size_t i = 0; i < n; ++i) b[i] = zero + (a[i] - zero) * share;
        raster.line (b, 0.7f, purple, 0.34f * strength, part);
    }
    raster.glow (a, 4.0f, 5.0f, purple, 0.18f * strength, part);
    raster.line (a, 1.7f, lighter (purple, 0.18f), strength, part);
}

/** Where an effect doesn't reach: a soft shade up to a fine upright line. */
void EqDisplay::renderEdge (float lowHz, float highHz, float strength)
{
    const auto n = (size_t) raster.size();
    const float lo = lowHz > 0.0f ? xForHz (lowHz) : -50.0f, hi = highHz > 0.0f ? xForHz (highHz) : (float) getWidth() + 50.0f;
    b.assign (n, 24.0f);
    c.resize (n);
    for (size_t i = 0; i < n; ++i)
    {
        const float x = raster.xAt ((int) i);
        c[i] = x < lo ? 1.0f - 0.5f * clamp01 ((lo - x) / 130.0f) : x > hi ? 1.0f - 0.5f * clamp01 ((x - hi) / 130.0f) : 0.0f;
    }
    raster.body (b, bottomLine, st::Theme::get().silkWell, 0.2f * strength, 24.0f, 0.62f * strength, 110.0f, c);
    if (lowHz > 0.0f)  raster.upright (lo, 40.0f, tall(), 0.34f * strength);
    if (highHz > 0.0f) raster.upright (hi, 40.0f, tall(), 0.34f * strength);
}

void EqDisplay::renderEffect()
{
    const float in = smoothstep (effectIn.current), strength = in * (0.4f + 0.6f * effectOn.current);
    if (effect == ModuleId::eq || in < 0.01f) return;
    const auto edges = edgesOf (settings, effect);
    if (edges.low > 0.0f || edges.high > 0.0f) renderEdge (edges.low, edges.high, in);
    if (hasGainCurve (effect)) renderGain (effectDb, strength);
    if (effect == ModuleId::deNoise)
    {
        // the level of the learned noise, on the scale of the spectrum
        if (noiseFloor <= -119.0f) return;
        const auto n = (size_t) raster.size();
        a.assign (n, noiseY());
        raster.body (a, bottomLine, st::Theme::get().spectrum, 0.16f * strength, noiseY(), 0.0f, (float) freeHeight + 2.0f, everywhere);
        b.resize (n);
        for (size_t i = 0; i < n; ++i)
        {
            const float x = raster.xAt ((int) i), phase = std::fmod (x, 4.95f);
            b[i] = clamp01 ((1.05f - std::abs (phase - 2.475f)) / raster.pixel() + 0.5f) * clamp01 ((x - 8.0f) / 20.0f) * clamp01 (((float) getWidth() - 8.0f - x) / 20.0f);
        }
        raster.line (a, 1.2f, lighter (style::liveColour(), 0.2f), 0.9f * strength, b);
    }
}

/** Names at the borders of an effect's range, and where the body's boom is held. */
void EqDisplay::paintEffectMarks (juce::Graphics& g)
{
    const float in = smoothstep (effectIn.current);
    if (effect == ModuleId::eq || in < 0.01f) return;
    const auto& t = st::Theme::get();
    const auto edges = edgesOf (settings, effect);
    g.setFont (st::fonts::medium (10.6f));
    auto name = [&] (float f, const char* text, bool before_)
    {
        if (f <= 0.0f) return;
        const auto words = juce::String (text) + "  " + st::params::formatHz (f);
        const float x = xForHz (f), w = st::fonts::stringWidth (st::fonts::medium (10.6f), words) + 2.0f;
        // on the side that is left alone; on the other one when there is no room
        const bool left = before_ ? x > w + 16.0f : x + w + 60.0f > (float) getWidth();
        g.setColour (t.textDim.withMultipliedAlpha (in));
        g.drawText (words, juce::Rectangle<float> (left ? x - w - 7.0f : x + 8.0f, 35.0f, w, 14.0f), left ? juce::Justification::centredRight : juce::Justification::centredLeft, false);
    };
    name (edges.low, edges.lowName, true);
    name (edges.high, edges.highName, false);

    if (effect == ModuleId::deNoise && noiseFloor > -119.0f)
    {
        const auto words = "Noise  " + juce::String::charToString ((juce::juce_wchar) 0x2212) + juce::String (juce::roundToInt (-noiseFloor)) + " dB";
        g.setColour (lighter (style::liveColour(), 0.25f).withAlpha (in * (0.4f + 0.6f * effectOn.current)));
        g.drawText (words, juce::Rectangle<float> (14.0f, noiseY() - 17.0f, 120.0f, 14.0f), juce::Justification::centredLeft, false);
    }
    if (effect == ModuleId::body)
    {
        const auto& body = proc.getEngine().body;
        const float held_ = body.boomDb.load(), f = body.boomHz.load();
        const float alpha = in * effectOn.current * clamp01 (-held_ / 0.8f);
        if (settings.body.boom <= 0.001f || alpha < 0.02f || f < 20.0f) return;
        const float x = xForHz (f), top = yForDb (0.0f), y = juce::jmin (lineBottom() - 4.0f, yForDb (juce::jmax (-14.0f, held_)));
        const auto ink = lighter (style::liveColour(), 0.3f);
        g.setColour (ink.withAlpha (0.8f * alpha));
        g.fillRoundedRectangle (juce::Rectangle<float> (x - 0.8f, top, 1.6f, y - top), 0.8f);
        g.fillEllipse (juce::Rectangle<float> (5.6f, 5.6f).withCentre ({ x, y }));
        g.setFont (st::fonts::semibold (10.6f));
        g.drawText (st::params::formatHz (f), juce::Rectangle<float> (70.0f, 14.0f).withPosition (x + 8.0f, y - 7.0f), juce::Justification::centredLeft, false);
    }
}

//==============================================================================
/** Reads the history into one y per column: soft curves through the peaks of a few px each. The points sit at multiples of
    their length on the absolute time axis, so the shape never shimmers as it scrolls (from ST Vox). */
bool EqDisplay::sampleHistory()
{
    const int columns = raster.size();
    const float w = (float) getWidth(), bottom = tall() + 4.0f, span = 150.0f, most = 18.0f;
    const double position = scroll.getPosition(), framesPerPixel = 6.0 * history.getFrameRate() / (double) juce::jmax (1.0f, w);
    const float right = w + 2.0f;
    for (auto* v : { &levelIn, &levelOut, &levelGain, &levelAcross, &gainAcross }) v->resize ((size_t) columns);

    const auto per = juce::jmax ((int64_t) 1, (int64_t) std::llround (framesPerPixel * 3.0));
    const int64_t newest = juce::jmin ((int64_t) history.end() - 1, (int64_t) std::floor (position)), oldest = (int64_t) std::floor (position - (double) w * framesPerPixel);
    const int64_t b1 = newest / per, b0 = juce::jmax (((int64_t) history.begin() + per - 1) / per, juce::jmax ((int64_t) 0, oldest) / per - 2);
    auto level = [&] (float db) { return db <= -59.5f ? bottom : levelY (db); };
    moments.clear();
    if (history.size() >= 2 && newest >= (int64_t) history.begin())
        for (int64_t i = b0; i <= b1; ++i)
        {
            st::LevelHistory::Frame peak;
            for (int64_t f = i * per; f < (i + 1) * per && f <= newest; ++f)
            {
                const auto& x = history.at ((uint32_t) f);
                peak.inDb = juce::jmax (peak.inDb, x.inDb);
                peak.outDb = juce::jmax (peak.outDb, x.outDb);
                peak.grDb = st::LevelHistory::strongerGain (peak.grDb, x.grDb);
            }
            moments.push_back ({ level (peak.inDb), level (peak.outDb), span * clamp01 (std::abs (juce::jmin (0.0f, peak.grDb)) / most) });
        }
    const size_t n = moments.size();
    if (n < 2) return false;

    slopes.assign (n, {});
    for (size_t i = 1; i + 1 < n; ++i)
        for (auto m : { &Moment::in, &Moment::out, &Moment::gain })
        {
            const float d0 = moments[i].*m - moments[i - 1].*m, d1 = moments[i + 1].*m - moments[i].*m;
            slopes[i].*m = d0 * d1 > 0.0f ? 2.0f * d0 * d1 / (d0 + d1) : 0.0f;          // never overshoots
        }
    const float legible = w - 46.0f;                    // the scale stands right of this
    for (int x = 0; x < columns; ++x)
    {
        const auto i = (size_t) x;
        const float px = raster.xAt (x);
        const float u = (float) ((position - (double) (right - px) * framesPerPixel) / (double) per - 0.5 - (double) b0);
        const float at_ = juce::jlimit (0.0f, (float) (n - 1), u);
        const size_t k = juce::jmin ((size_t) at_, n - 2);
        const float s = at_ - (float) k, s2 = s * s, s3 = s2 * s;
        const float h0 = 2.0f * s3 - 3.0f * s2 + 1.0f, h1 = s3 - 2.0f * s2 + s, h2 = 1.0f - h0, h3 = s3 - s2;
        auto at = [&] (float Moment::* m) { return h0 * moments[k].*m + h1 * slopes[k].*m + h2 * moments[k + 1].*m + h3 * slopes[k + 1].*m; };
        levelIn[i] = at (&Moment::in);
        levelOut[i] = at (&Moment::out);
        levelGain[i] = at (&Moment::gain) - 1.0f;
        // history emerges from the dark on the left, and stays back where the scale is read
        levelAcross[i] = clamp01 (px / 120.0f) * clamp01 ((u + 1.0f) * 0.2f) * (1.0f - 0.72f * clamp01 ((px - legible + 30.0f) / 60.0f));
        const float there = clamp01 (levelGain[i] / 3.0f);
        gainAcross[i] = levelAcross[i] * there * there * (3.0f - 2.0f * there);         // nothing taken away: no line along the top
    }
    return true;
}

/** The compressor over time: what goes in as a thin line, what comes out as a warm body, its threshold, and what is taken away
    hanging from the top. */
void EqDisplay::renderLevels (float strength)
{
    const auto warm = style::controlColour(), purple = style::liveColour(), grey = st::Theme::get().spectrum;
    const auto n = (size_t) raster.size();
    const float floor = (float) freeHeight;
    if (sampleHistory())
    {
        raster.line (levelIn, 0.8f, grey, 0.3f * strength, levelAcross);
        raster.body (levelOut, bottomLine, warm, 0.2f * strength, 30.0f, 0.015f * strength, floor, levelAcross);
        static constexpr float lean[] = { 0.12f, 0.27f, 0.45f, 0.65f }, alpha[] = { 0.2f, 0.15f, 0.1f, 0.06f };
        for (int k = 0; k < 4; ++k)
        {
            b.resize (n);
            for (size_t i = 0; i < n; ++i) b[i] = levelOut[i] + (floor + 3.0f - levelOut[i]) * lean[k];
            raster.line (b, 0.7f, warm, alpha[k] * strength, levelAcross);
        }
        c.resize (n);
        for (size_t i = 0; i < n; ++i) c[i] = levelAcross[i] * clamp01 ((floor - levelOut[i]) / 10.0f);
        raster.line (levelOut, 1.3f, lighter (warm, 0.15f), 0.9f * strength, c);

        a.assign (n, -2.0f);
        raster.body (a, levelGain, purple, 0.34f * strength, 0.0f, 0.1f * strength, 150.0f, gainAcross);
        raster.glow (levelGain, 4.0f, 4.0f, purple, 0.28f * strength, gainAcross);
        for (float part : { 0.75f, 0.5f, 0.25f })
        {
            for (size_t i = 0; i < n; ++i) a[i] = levelGain[i] * part;
            raster.line (a, 0.7f, purple, (0.14f + 0.2f * part) * strength, gainAcross);
        }
        raster.line (levelGain, 1.5f, lighter (purple, 0.15f), strength, gainAcross);
    }
    const float threshold = Compress::thresholdDb (settings.comp);
    if (threshold <= -59.0f || threshold >= -0.05f) return;
    const float w = (float) getWidth();
    a.assign (n, levelY (threshold));
    b.resize (n);
    for (size_t i = 0; i < n; ++i)
    {
        const float x = raster.xAt ((int) i), phase = std::fmod (x, 4.95f);
        b[i] = clamp01 ((1.05f - std::abs (phase - 2.475f)) / raster.pixel() + 0.5f) * clamp01 ((x - 14.0f) / 30.0f) * clamp01 ((w - 56.0f - x) / 12.0f);
    }
    raster.line (a, 1.2f, lighter (warm, 0.2f), 0.85f * strength, b);
}

} // namespace stag
