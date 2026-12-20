#include "MicArt.h"

namespace stag
{

namespace
{
    /** Draws in the units of the originals: centred on x = 0, from y = -41 (top) to 42 (the plug), 85 units with the line.
        Outer edges and fine lines fall on whole pixels, so the drawings stay crisp at every size and window scale. */
    struct Pen
    {
        Pen (juce::Graphics& gr, juce::Rectangle<float> area, juce::Colour c)
            : g (gr), colour (c), pixel (juce::jmax (1.0f, gr.getInternalContext().getPhysicalPixelScaleFactor())), unit (area.getHeight() / 85.0f),
              weight (juce::jlimit (1.0f, 1.2f, 0.75f + area.getHeight() * 0.0145f)), origin (snap (area.getCentreX()), area.getCentreY() - 0.5f * unit)
        {
            stroke = juce::PathStrokeType (weight, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        }

        float snap (float v) const { return std::round (v * pixel) / pixel; }
        float outer (float from, float v) const { const float half = v < 0.0f ? -0.5f * weight : 0.5f * weight; return snap (from + v * unit + half) - half; }
        float x (float v) const { return juce::approximatelyEqual (v, 0.0f) ? origin.x : outer (origin.x, v); }
        float y (float v) const { return outer (origin.y, v); }

        // outlines
        void move (float a, float b)  { path.startNewSubPath (x (a), y (b)); }
        void line (float a, float b)  { path.lineTo (x (a), y (b)); }
        void curve (float a, float b, float c, float d) { path.quadraticTo (x (a), y (b), x (c), y (d)); }
        void close() { path.closeSubPath(); }
        void box (float half, float top, float bottom, float r) { path.addRoundedRectangle (x (-half), y (top), x (half) - x (-half), y (bottom) - y (top), r * unit); }
        /** The plug at the lower end. */
        void plug (float half, float top) { move (-half, top); line (-half, 42.0f); line (half, 42.0f); line (half, top); }
        void draw (float alpha = 1.0f) { g.setColour (colour.withMultipliedAlpha (alpha)); g.strokePath (path, stroke); path.clear(); }

        // lines inside: `size` in units; one pixel at least, fainter instead of thinner
        void bar (float half, float at, float size, float alpha)
        {
            const float true_ = size * unit, h = juce::jmax (1.0f, std::round (true_ * pixel)) / pixel;
            g.setColour (colour.withMultipliedAlpha (juce::jmin (1.0f, alpha * juce::jmax (0.6f, true_ / h))));
            const float left = x (-half), right = x (half);
            g.fillRect (left, snap (origin.y + at * unit - 0.5f * h), right - left, h);
        }
        /** `count` lines at even distances between two heights; fewer when they would run into each other. */
        void rows (float half, float top, float bottom, int count)
        {
            const float left = x (-half), right = x (half), middle = origin.y + 0.5f * (top + bottom) * unit;
            grid (count, 1, (bottom - top) * unit, [&] (float at, float size) { g.fillRect (left, snap (middle + at - 0.5f * size), right - left, size); });
        }
        /** The same between the two sides. `pairs` of lines: only an even number is exactly symmetric on the pixels. */
        void cols (float half, float top, float bottom, int pairs)
        {
            const float above = y (top), below = y (bottom);
            grid (2 * pairs, 2, 2.0f * half * unit, [&] (float at, float size) { g.fillRect (snap (origin.x + at - 0.5f * size), above, size, below - above); });
        }
        void dot (float a, float b, float r) { g.setColour (colour); const float d = 2.0f * juce::jmax (0.8f, r * unit); g.fillEllipse (juce::Rectangle<float> (d, d).withCentre ({ origin.x + a * unit, origin.y + b * unit })); }

        juce::Graphics& g;
        juce::Colour colour;
        const float pixel, unit, weight;
        const juce::Point<float> origin;
        juce::Path path;
        juce::PathStrokeType stroke { 1.0f };

    private:
        template <typename Draw> void grid (int count, int step, float room, Draw&& draw) const
        {
            const int size = juce::jmax (1, juce::roundToInt (unit * pixel)), space = (int) (room * pixel), least = juce::jmax (3, juce::roundToInt (1.5f * pixel));
            while (count > step && space / (count + 1) < least) count -= step;
            int pitch = juce::jmax (size + 2, space / (count + 1));
            if (step == 2 && (pitch - size) % 2 != 0) pitch += (count - 1) * (pitch + 1) + size <= space - 4 ? 1 : -1;
            g.setColour (colour.withMultipliedAlpha (juce::jlimit (0.3f, 0.5f, 0.5f * unit * pixel / (float) size)));
            for (int i = 0; i < count; ++i) draw (((float) i - 0.5f * (float) (count - 1)) * (float) pitch / pixel, (float) size / pixel);
        }
    };

    void draw (Pen& p, MicModel model)
    {
        switch (model)
        {
            case MicModel::small84:               // a slim body, slots at the top
                p.rows (8.0f, -40.0f, -24.0f, 3);
                p.bar (8.0f, -24.0f, 1.6f, 1.0f);
                p.bar (8.0f, -17.5f, 1.0f, 0.5f);
                p.box (8.0f, -41.0f, 36.0f, 2.2f);
                p.plug (4.5f, 36.0f);
                p.draw();
                break;
            case MicModel::small451:              // a wider head on a slim body
                p.cols (9.0f, -41.0f, -24.0f, 3);
                p.bar (6.5f, -8.0f, 1.0f, 0.5f);
                p.box (9.0f, -41.0f, -24.0f, 0.8f);
                p.move (-9.0f, -24.0f); p.line (-6.5f, -18.0f); p.line (-6.5f, 36.0f); p.line (6.5f, 36.0f); p.line (6.5f, -18.0f); p.line (9.0f, -24.0f);
                p.plug (4.0f, 36.0f);
                p.draw();
                break;
            case MicModel::small81:               // a small head, a neck, three slots in the body
                p.rows (7.5f, -41.0f, -33.0f, 2);
                p.box (7.5f, -41.0f, -33.0f, 0.8f);
                p.move (-7.5f, -33.0f); p.line (-7.5f, -27.0f);
                p.move (7.5f, -33.0f);  p.line (7.5f, -27.0f);
                p.box (9.0f, -27.0f, 36.0f, 2.0f);
                p.plug (5.0f, 36.0f);
                p.draw();
                if (4.0f * p.unit * p.pixel < 4.5f) { p.cols (6.0f, -22.0f, -12.0f, 1); break; }       // too small for three
                for (float at : { -4.0f, 0.0f, 4.0f })
                {
                    p.path.startNewSubPath (p.origin.x + p.snap (at * p.unit), p.origin.y - 22.0f * p.unit);
                    p.path.lineTo (p.origin.x + p.snap (at * p.unit), p.origin.y - 12.0f * p.unit);
                }
                p.stroke.setStrokeThickness (juce::jmax (0.7f, 1.3f * p.unit));
                p.draw (0.6f);
                break;
            case MicModel::large87:               // a broad basket that narrows upwards, one mark
                p.rows (17.2f, -41.0f, -8.0f, 7);
                p.cols (17.0f, -41.0f, -8.0f, 3);
                p.bar (16.4f, -1.5f, 1.0f, 0.5f);
                p.move (-14.0f, -41.0f); p.line (14.0f, -41.0f); p.curve (17.0f, -41.0f, 17.5f, -38.0f); p.line (19.0f, -8.0f);
                p.line (-19.0f, -8.0f); p.line (-17.5f, -38.0f); p.curve (-17.0f, -41.0f, -14.0f, -41.0f); p.close();
                p.move (-17.0f, -8.0f); p.line (-15.0f, 34.0f); p.curve (-15.0f, 37.0f, -12.0f, 37.0f); p.line (12.0f, 37.0f); p.curve (15.0f, 37.0f, 15.0f, 34.0f); p.line (17.0f, -8.0f);
                p.plug (5.0f, 37.0f);
                p.draw();
                p.dot (0.0f, 10.0f, 2.2f);
                break;
            case MicModel::large414:              // a broad block with bevelled corners, three marks
                p.rows (20.5f, -41.0f, -4.0f, 8);
                p.move (-17.0f, -41.0f); p.line (17.0f, -41.0f); p.line (21.0f, -36.0f); p.line (21.0f, 32.0f); p.line (17.0f, 37.0f);
                p.line (-17.0f, 37.0f); p.line (-21.0f, 32.0f); p.line (-21.0f, -36.0f); p.close();
                p.move (-21.0f, -4.0f); p.line (21.0f, -4.0f);
                p.plug (5.0f, 37.0f);
                p.draw();
                for (float at : { -9.0f, 0.0f, 9.0f }) p.dot (at, 8.0f, 1.9f);
                break;
            case MicModel::tube67:                // a domed basket, a collar, a tapered body
                p.cols (15.5f, -40.0f, -8.0f, 3);
                p.bar (16.0f, -25.0f, 1.0f, 0.5f);
                p.move (-16.0f, -8.0f); p.line (-16.0f, -28.0f); p.curve (-16.0f, -41.0f, -3.0f, -41.0f); p.line (3.0f, -41.0f); p.curve (16.0f, -41.0f, 16.0f, -28.0f); p.line (16.0f, -8.0f);
                p.box (17.5f, -8.0f, -3.0f, 2.0f);
                p.move (-16.0f, -3.0f); p.line (-10.0f, 35.0f); p.curve (-9.5f, 38.0f, -7.0f, 38.0f); p.line (7.0f, 38.0f); p.curve (9.5f, 38.0f, 10.0f, 35.0f); p.line (16.0f, -3.0f);
                p.plug (4.0f, 38.0f);
                p.draw();
                break;
            case MicModel::ribbon121:             // a plain slim block with a long window
                p.bar (11.0f, 12.0f, 1.5f, 1.0f);
                p.box (11.0f, -41.0f, 38.0f, 2.4f);
                p.plug (4.0f, 38.0f);
                p.draw();
                p.stroke.setStrokeThickness (juce::jmax (0.75f, 1.25f * p.unit));
                p.box (6.5f, -34.0f, 4.0f, 6.5f);
                p.draw (0.8f);
                p.cols (6.5f, -28.0f, -2.0f, 2);
                break;
            case MicModel::dynamic57:             // a stubby head on a tapered handle
            case MicModel::count:
                p.cols (13.0f, -41.0f, -31.0f, 3);
                p.bar (13.0f, -31.0f, 1.4f, 1.0f);
                p.bar (11.0f, -14.0f, 1.0f, 0.5f);
                p.move (-10.0f, -41.0f); p.line (10.0f, -41.0f); p.curve (13.0f, -41.0f, 13.0f, -38.0f); p.line (13.0f, -24.0f); p.line (-13.0f, -24.0f); p.line (-13.0f, -38.0f); p.curve (-13.0f, -41.0f, -10.0f, -41.0f); p.close();
                p.move (-13.0f, -24.0f); p.line (-11.0f, -14.0f); p.line (-8.0f, 34.0f); p.curve (-8.0f, 37.0f, -5.5f, 37.0f); p.line (5.5f, 37.0f); p.curve (8.0f, 37.0f, 8.0f, 34.0f); p.line (11.0f, -14.0f); p.line (13.0f, -24.0f);
                p.plug (4.0f, 37.0f);
                p.draw();
                break;
        }
    }
}

void paintMic (juce::Graphics& g, MicModel model, juce::Rectangle<float> area, juce::Colour c)
{
    if (area.getHeight() < 4.0f) return;
    Pen pen (g, area, c);
    draw (pen, model);
}

void paintMicCurve (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour c, const std::function<float (float)>& db, float rangeDb)
{
    const float zero = area.getCentreY(), scale = area.getHeight() * 0.5f / juce::jmax (0.1f, rangeDb), low = area.getBottom();
    const int steps = juce::jlimit (24, 240, juce::roundToInt (area.getWidth() * 0.9f));
    juce::Path line;
    bool running = false;
    juce::Point<float> first, last;
    float lastX = area.getX(), lastY = 0.0f;
    for (int i = 0; i <= steps; ++i)
    {
        const float u = (float) i / (float) steps, x = area.getX() + area.getWidth() * u;
        const float raw = zero - scale * juce::jlimit (-200.0f, 200.0f, db (22.0f * std::pow (900.0f, u))), y = juce::jmax (area.getY(), raw);
        if (y > low)
        {
            // it leaves the picture at the bottom: stop where it crosses the edge
            if (running) { last = { lastX + (x - lastX) * (low - lastY) / juce::jmax (0.01f, y - lastY), low }; line.lineTo (last); lastX = x; lastY = y; break; }
        }
        else
        {
            if (! running)
            {
                first = i == 0 ? juce::Point<float> (x, y) : juce::Point<float> (lastX + (x - lastX) * (lastY - low) / juce::jmax (0.01f, lastY - y), low);
                line.startNewSubPath (first);
                running = true;
            }
            line.lineTo (x, y);
            last = { x, y };
        }
        lastX = x;
        lastY = y;
    }

    st::paint::fadedLine (g, { area.getX(), zero }, { area.getRight(), zero }, juce::Colours::white.withAlpha (0.12f), 0.7f, 0.06f);
    if (! running) return;
    juce::Path fill (line);
    fill.lineTo (last.x, zero);
    fill.lineTo (first.x, zero);
    fill.closeSubPath();
    g.setColour (c.withMultipliedAlpha (0.16f));
    g.fillPath (fill);

    // the line comes up out of the dark where it starts below the picture
    const auto ink = c.interpolatedWith (juce::Colours::white, 0.12f);
    juce::ColourGradient soft (ink, 0.0f, low - 9.0f, ink.withMultipliedAlpha (0.0f), 0.0f, low + 0.5f, false);
    if (first.y > low - 6.0f || last.y > low - 6.0f) g.setGradientFill (soft); else g.setColour (ink);
    g.strokePath (line, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

} // namespace stag
