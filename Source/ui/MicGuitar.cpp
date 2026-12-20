#include "MicGuitar.h"

namespace stag
{

namespace
{
    using Pic = GuitarPicture;
    const juce::Colour pale() { return st::Theme::get().spectrum; }

    float viewX (float x) { return Pic::left + Pic::unit * x; }

    /** A closed smooth curve through (nearly) all points. */
    juce::Path smoothLoop (const std::vector<juce::Point<float>>& p)
    {
        juce::Path path;
        const size_t n = p.size();
        auto mid = [&p, n] (size_t i) { return (p[i % n] + p[(i + 1) % n]) * 0.5f; };
        path.startNewSubPath (mid (0));
        for (size_t i = 1; i <= n; ++i) path.quadraticTo (p[i % n], mid (i));
        path.closeSubPath();
        return path;
    }

    juce::Image canvas (juce::Rectangle<int> area, float scale, juce::Image::PixelFormat format)
    {
        return { format, juce::jmax (1, juce::roundToInt ((float) area.getWidth() * scale)), juce::jmax (1, juce::roundToInt ((float) area.getHeight() * scale)), format != juce::Image::RGB };
    }

    juce::AffineTransform into (juce::Rectangle<int> area, float scale) { return juce::AffineTransform::translation ((float) -area.getX(), (float) -area.getY()).scaled (scale); }
    constexpr float edgeGain = 1.1f;            // how much more the body's edge is lit than the rings inside it
    juce::AffineTransform outOf (juce::Rectangle<int> area, float scale) { return juce::AffineTransform::scale (1.0f / scale).translated ((float) area.getX(), (float) area.getY()); }
}

const juce::Rectangle<int> GuitarPicture::bodyArea (40, 0, 476, height), GuitarPicture::frontArea (150, 138, 950, 108);

float GuitarPicture::stringY (int string, float x) noexcept
{
    const float from = viewX (guitar::bridgeX), t = (x - from) / ((float) width - from);
    return middle + ((float) string - 2.5f) * (8.525f + (5.225f - 8.525f) * t);
}

juce::ColourGradient GuitarPicture::backdrop()
{
    const auto& t = st::Theme::get();
    juce::ColourGradient g (t.bg1.interpolatedWith (t.bg2, 0.5f), 0.0f, 0.0f, t.silkWell, 0.0f, (float) height, false);
    g.addColour (0.5, t.bg0.interpolatedWith (t.bg1, 0.1f));
    return g;
}

bool GuitarPicture::setGuitar (GuitarShape newShape, GuitarStrings newStrings)
{
    if (newShape == shape && newStrings == strings) return false;
    shape = newShape;
    strings = newStrings;
    return stale = true;
}

juce::Path GuitarPicture::ring (int i) const
{
    auto points = guitar::outline (shape, 1.0f - 0.07f * (float) i, 64);
    points.pop_back();                          // the end block is already there as the first point
    for (auto& p : points) p = toView (p);
    return smoothLoop (points);
}

void GuitarPicture::build()
{
    stale = false;
    const juce::PathStrokeType fine (0.76f), strong (1.44f), litFine (1.03f), litStrong (1.72f);
    const juce::Rectangle<int> all (width, height);

    back = canvas (all, scale, juce::Image::RGB);
    {
        juce::Graphics g (back);
        g.addTransform (into (all, scale));
        g.setGradientFill (backdrop());
        g.fillRect (all);
        const auto& t = st::Theme::get();
        g.setGradientFill (juce::ColourGradient (t.silkCap.withAlpha (0.32f), viewX (0.0f), 0.0f, t.bg2.withAlpha (0.2f), viewX (1.0f), 0.0f, false));
        g.fillPath (ring (0));
        for (int i = 0; i < numRings; ++i)
        {
            g.setColour (pale().withAlpha (0.16f * (i == 0 ? 1.6f : 1.0f - 0.045f * (float) i)));
            g.strokePath (ring (i), i == 0 ? strong : fine);
        }
    }
    {
        auto mask = canvas (bodyArea, scale, juce::Image::ARGB);
        {
            juce::Graphics g (mask);
            g.addTransform (into (bodyArea, scale));
            for (int i = 0; i < numRings; ++i)  // the edge takes the full light, the rings inside less and less
            {
                g.setColour (juce::Colours::white.withAlpha (i == 0 ? 1.0f : (1.0f - 0.045f * (float) i) / edgeGain));
                g.strokePath (ring (i), i == 0 ? litStrong : litFine);
            }
        }
        rings = mask.convertedToFormat (juce::Image::SingleChannel);
    }
    front = canvas (frontArea, scale, juce::Image::ARGB);
    juce::Graphics g (front);
    g.addTransform (into (frontArea, scale));
    paintFront (g);
}

void GuitarPicture::paintFront (juce::Graphics& g) const
{
    const auto& t = st::Theme::get();
    const auto white = juce::Colours::white;
    const bool classical = shape == GuitarShape::classical;

    // sound hole
    const juce::Point<float> hole (viewX (guitar::holeX), middle);
    const float r = guitar::holeRadius * unit * 0.978f;
    auto circle = [&hole] (float radius) { return juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (hole); };
    g.setColour (t.bg0.interpolatedWith (juce::Colours::black, 0.4f));
    g.fillEllipse (circle (r));
    g.setColour (pale().withAlpha (0.4f));
    g.drawEllipse (circle (r), 0.96f);
    g.setColour (pale().withAlpha (0.22f));
    g.drawEllipse (circle (r * 1.12f), 0.82f);
    g.setColour (style::controlColour().withAlpha (0.42f));
    g.drawEllipse (circle (r * 1.22f), 0.82f);
    g.setColour (pale().withAlpha (0.15f));
    g.drawEllipse (circle (r * 1.38f), 0.82f);

    // the neck: its board reaches over the body up to the sound hole
    const float start = viewX (guitar::fretX (20)) - 5.5f, end = (float) width + 4.0f, wide = classical ? 22.0f : strings == GuitarStrings::twelve ? 23.0f : 20.6f;
    auto half = [&] (float x) { return juce::jmap (x, start, (float) width, wide, wide - 4.1f); };
    juce::Path board;
    constexpr float c = 4.1f;
    board.startNewSubPath (start + c, middle - half (start));
    board.lineTo (end, middle - half (end));
    board.lineTo (end, middle + half (end));
    board.lineTo (start + c, middle + half (start));
    board.quadraticTo (start, middle + half (start), start, middle + half (start) - c);
    board.lineTo (start, middle - half (start) + c);
    board.quadraticTo (start, middle - half (start), start + c, middle - half (start));
    board.closeSubPath();
    g.setColour (t.bg1.withAlpha (0.95f));
    g.fillPath (board);
    g.setColour (white.withAlpha (0.15f));
    g.strokePath (board, juce::PathStrokeType (0.69f));
    for (int fret = 1; fret <= 20; ++fret)
    {
        const float x = viewX (guitar::fretX (fret)), h = half (x) - 0.7f;
        g.setColour (white.withAlpha (fret == 12 ? 0.3f : 0.15f));
        g.fillRect (juce::Rectangle<float> (0.9f, 2.0f * h).withCentre ({ x, middle }));
    }
    auto dot = [&] (int fret, float dy, float alpha)
    {
        const float x = 0.5f * (viewX (guitar::fretX (fret)) + viewX (guitar::fretX (fret - 1)));
        g.setColour (white.withAlpha (alpha));
        g.fillEllipse (juce::Rectangle<float> (4.95f, 4.95f).withCentre ({ x, middle + dy }));
    };
    if (! classical)
    {
        for (int fret : { 15, 9, 7, 5, 3 }) dot (fret, 0.0f, 0.2f);
        for (float dy : { -8.5f, 8.5f }) dot (12, dy, 0.28f);
    }

    // bridge
    const float bridge = viewX (guitar::bridgeX);
    const auto block = juce::Rectangle<float> (18.0f, classical ? 104.0f : 96.0f).withCentre ({ bridge, middle });
    const float round = classical ? 3.0f : 6.9f;
    g.setColour (t.bg2.withAlpha (0.98f));
    g.fillRoundedRectangle (block, round);
    g.setColour (white.withAlpha (0.18f));
    g.drawRoundedRectangle (block, round, 0.69f);
    if (classical)                              // the tie block
    {
        g.setColour (white.withAlpha (0.1f));
        g.drawRoundedRectangle (juce::Rectangle<float> (7.0f, 56.0f).withCentre ({ bridge - 2.5f, middle }), 2.0f, 0.69f);
    }
    paintStrings (g);
}

void GuitarPicture::paintStrings (juce::Graphics& g) const
{
    static constexpr float steel[] = { 1.58f, 1.38f, 1.17f, 0.96f, 0.83f, 0.69f };
    static constexpr float nylon[] = { 1.65f, 1.45f, 1.25f, 1.6f, 1.45f, 1.3f };
    const auto ink = style::controlColour().interpolatedWith (juce::Colours::white, 0.4f);
    const float from = viewX (guitar::bridgeX), to = (float) width + 2.0f;
    auto line = [&] (int s, float offset, float thickness, juce::Colour colour)
    {
        // a small round end at the bridge instead of a cut one
        const float y = stringY (s, from) + offset;
        g.setColour (colour);
        g.drawLine ({ { from, y }, { to, stringY (s, to) + offset * 0.75f } }, thickness);
        g.fillEllipse (juce::Rectangle<float> (thickness + 0.6f, thickness + 0.6f).withCentre ({ from, y }));
    };
    for (int s = 0; s < 6; ++s)
    {
        const auto i = (size_t) s;
        if (strings == GuitarStrings::twelve)
        {
            // pairs: the four low strings with a thin one an octave above, the two high ones twice
            const bool octave = s < 4;
            line (s, -1.45f, octave ? 0.6f : steel[i], ink.withAlpha (octave ? 0.62f : 0.85f));
            line (s, 1.45f, steel[i] * 0.92f, ink.withAlpha (0.85f));
        }
        else if (strings == GuitarStrings::nylon)
        {
            // wound basses as before, the trebles clear: a pale body with a lit core
            if (s < 3) { line (s, 0.0f, nylon[i], ink.withAlpha (0.8f)); continue; }
            line (s, 0.0f, nylon[i] + 0.5f, ink.withAlpha (0.2f));
            line (s, 0.0f, nylon[i] * 0.55f, ink.withAlpha (0.6f));
        }
        else line (s, 0.0f, steel[i], ink.withAlpha (0.85f));
    }
}

void GuitarPicture::compose (const Lights& lights)
{
    // The lights only ever reach the body, so after the first time only that part is put together again.
    const juce::Rectangle<int> all (width, height);
    const bool first = fresh || picture.getBounds() != back.getBounds();
    if (first) picture = canvas (all, scale, juce::Image::RGB);
    fresh = false;
    shown = lights;
    juce::Graphics g (picture);
    g.addTransform (into (all, scale));
    if (! first) g.reduceClipRegion (bodyArea);
    g.drawImageTransformed (back, outOf (all, scale));
    for (auto& light : lights)
    {
        if (light.strength < 0.004f) continue;
        const juce::Graphics::ScopedSaveState saved (g);
        if (! g.reduceClipRegion (juce::Rectangle<float> (2.0f * light.radius, 2.0f * light.radius).withCentre (light.at).getSmallestIntegerContainer())) continue;
        g.setGradientFill (juce::ColourGradient (light.colour.withAlpha (juce::jmin (1.0f, light.strength * edgeGain)), light.at,
                                                 light.colour.withAlpha (0.0f), light.at.translated (light.radius, 0.0f), true));
        g.drawImageTransformed (rings, outOf (bodyArea, scale), true);
    }
    g.setOpacity (1.0f);
    g.drawImageTransformed (front, outOf (frontArea, scale));
}

void GuitarPicture::paint (juce::Graphics& g, const Lights& lights)
{
    const float now = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const bool rebuilt = stale || back.isNull() || std::abs (now - scale) > 0.001f;
    if (rebuilt) { scale = now; build(); fresh = true; }
    if (rebuilt || ! (lights == shown)) compose (lights);
    g.setOpacity (1.0f);
    g.drawImageTransformed (picture, juce::AffineTransform::scale (1.0f / scale));
}

void GuitarPicture::paintBehindGlass (juce::Graphics& g) const
{
    g.setGradientFill (backdrop());
    g.fillRect (0, 0, width, height);
    const juce::Graphics::ScopedSaveState saved (g);
    g.reduceClipRegion (frontArea.withLeft (760));
    paintFront (g);
    g.setColour (style::controlColour().withAlpha (0.5f));           // the glass swallows most of the strings: a little more light
    for (int s = 0; s < 6; ++s) g.drawLine (760.0f, stringY (s, 760.0f), (float) width, stringY (s, (float) width), 1.9f);
}

//==============================================================================
const juce::Rectangle<int> StringMotion::area (164, 162, 700, 60);

void StringMotion::listen (const st::AnalyzerSource& source, std::array<float, 6>& heard)
{
    // The strength of each open string's range in the last 40 ms (two tones per string, so fretted notes count too).
    constexpr int window = 2048;
    const double sr = source.getSampleRate();
    const int skip = juce::jlimit (1, st::AnalyzerSource::historySize / window, juce::roundToInt (sr / 48000.0));
    samples.resize ((size_t) (window * skip));
    source.readLatest (samples.data(), window * skip);
    static constexpr float notes[] = { 82.4f, 110.0f, 146.8f, 196.0f, 246.9f, 329.6f };
    for (size_t s = 0; s < 6; ++s)
    {
        float best = 0.0f;
        for (float up : { 1.0f, 1.19f })
        {
            const double w = juce::MathConstants<double>::twoPi * notes[s] * up * skip / sr;
            const float c = 2.0f * (float) std::cos (w);
            float a = 0.0f, b = 0.0f;
            for (int i = 0; i < window; ++i)
            {
                const float shape = 1.0f - std::abs ((float) (2 * i - window) / (float) window);       // a triangle: low side lobes, no table
                const float v = shape * samples[(size_t) (i * skip)] + c * a - b;
                b = a;
                a = v;
            }
            best = juce::jmax (best, a * a + b * b - c * a * b);
        }
        const float db = 10.0f * std::log10 (best * 16.0f / ((float) window * (float) window) + 1.0e-12f);
        heard[s] = juce::jlimit (0.0f, 1.0f, (db + 64.0f) / 40.0f);
    }
}

bool StringMotion::tick (const st::AnalyzerSource& source, double dt)
{
    const auto position = source.getHistoryPosition();
    silence = position == lastPosition ? silence + dt : 0.0;                 // the host stopped: the strings come to rest
    lastPosition = position;
    std::array<float, 6> heard {};
    if (silence < 0.12 && position != 0) listen (source, heard);
    bool moving = false;
    for (size_t s = 0; s < 6; ++s)
    {
        const float speed = heard[s] > levels[s] ? 22.0f : 4.5f;
        levels[s] += (heard[s] - levels[s]) * (1.0f - std::exp (-speed * (float) dt));
        if (levels[s] < 0.004f && heard[s] < 0.004f) { moving = moving || levels[s] > 0.0f; levels[s] = 0.0f; continue; }
        phases[s] = std::fmod (phases[s] + (float) dt * (s % 2 == 0 ? 2.3f : -2.0f) * (1.0f + 0.12f * (float) s), juce::MathConstants<float>::twoPi);
        moving = true;
    }
    return moving;
}

void StringMotion::paint (juce::Graphics& g, juce::Colour colour) const
{
    // Two thin lines around each string show how far it swings. They end where the panel's glass begins.
    const float from = viewX (guitar::bridgeX), to = 868.0f;
    constexpr int steps = 46;
    juce::Path lines;
    float loudest = 0.0f;
    for (int s = 0; s < 6; ++s)
    {
        const float level = levels[(size_t) s];
        if (level <= 0.0f) continue;
        loudest = juce::jmax (loudest, level);
        const float swing = 4.1f * level;
        for (float side : { -1.0f, 1.0f })
        {
            juce::Point<float> before;
            for (int i = 0; i <= steps; ++i)
            {
                const float u = (float) i / (float) steps, x = from + (to - from) * u;
                const juce::Point<float> p (x, GuitarPicture::stringY (s, x)
                                                   + side * swing * std::sin (juce::MathConstants<float>::pi * u) * std::cos (u * 12.8f + phases[(size_t) s]));
                if (i == 0) lines.startNewSubPath (p);
                else lines.quadraticTo (before, (before + p) * 0.5f);
                if (i == steps) lines.lineTo (p);
                before = p;
            }
        }
    }
    if (loudest <= 0.0f) return;
    g.setColour (colour.withMultipliedAlpha (0.34f * juce::jmin (1.0f, loudest * 2.5f)));
    g.strokePath (lines, juce::PathStrokeType (0.72f));
}

} // namespace stag
