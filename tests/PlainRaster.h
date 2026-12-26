#pragma once
#include "ui/ColumnRaster.h"
#include "ui/Style.h"

/** The plain way to write the picture of the display: every pixel of the whole image, each time. stag::ColumnRaster leaves out
    what doesn't move and what nothing is drawn on, and has to end up with the same picture (DisplayTests.cpp). */
namespace plain
{

inline float clamp01 (float v) noexcept { return juce::jmin (1.0f, juce::jmax (0.0f, v)); }

/** Where a component's top left falls between two device pixels, at `scale` device pixels to a px of its own. */
inline juce::Point<float> pixelPhase (const juce::Component& c, float scale)
{
    auto* top = c.getTopLevelComponent();
    const float own = juce::Component::getApproximateScaleFactorForComponent (&c);
    if (top == nullptr || own <= 0.0f) return {};
    const auto p = top->getLocalPoint (&c, juce::Point<float>()) * (scale / own);
    auto part = [] (float v) { const float f = std::round ((v - std::floor (v)) * 16.0f) / 16.0f; return f >= 1.0f ? 0.0f : f; };
    return { part (p.x), part (p.y) };
}

/** An opaque colour laid over an opaque pixel with opacity `a` (0..256); two channels at a time. */
inline juce::uint32 blended (juce::uint32 p, juce::uint32 colour, juce::uint32 a) noexcept
{
    constexpr juce::uint32 odd = 0x00ff00ffu, half = 0x00800080u;
    const juce::uint32 keep = 256u - a;
    return ((((colour & odd) * a + (p & odd) * keep + half) >> 8) & odd)
         | (((((colour >> 8) & odd) * a + ((p >> 8) & odd) * keep + half)) & ~odd);
}

class ColumnRaster
{
public:
    using Columns = std::vector<float>;

    /** The picture has changed: the next begin() asks for a new one. */
    void invalidate() noexcept { dirty = true; }
    /** Returns true if the picture has to be written (backdrop() first). */
    bool begin (juce::Graphics&, const juce::Component& owner, float tall);
    /** Shows the picture. */
    void draw (juce::Graphics&);

    int size() const noexcept { return width; }
    float xAt (int column) const noexcept { return ((float) column + 0.5f - phase.x) / scale; }
    float pixel() const noexcept { return 1.0f / scale; }

    /** The window's backdrop behind the component. */
    void backdrop();
    /** Fills between two lines; the opacity goes from a0 at y0 to a1 at y1. `across` = opacity per column, 0 = a gap. */
    void body (const Columns& top, const Columns& bottom, juce::Colour, float a0, float y0, float a1, float y1, const Columns& across);
    void line (const Columns& y, float thickness, juce::Colour, float alpha, const Columns& across);
    /** A soft light along a line. */
    void glow (const Columns& y, float thickness, float blur, juce::Colour, float alpha, const Columns& across);
    /** An upright hairline that fades towards both ends. */
    void upright (float x, float y0, float y1, float alpha);

private:
    juce::Image image;
    std::unique_ptr<juce::Image::BitmapData> data;
    int width = 0, height = 0;
    float scale = 0.0f;
    juce::Point<float> phase;                      // where the component starts between two device pixels
    bool dirty = true;
    std::vector<juce::uint32> rows;                // the backdrop
    Columns a, b, softA, softB;                    // scratch
    std::vector<float> cells, cellScratch;
    std::vector<int> spanFrom, spanTo;

    void readBackdrop (const juce::Component&);
    float toY (float y) const noexcept { return y * scale + phase.y; }
    void place (const Columns& from, Columns& to, Columns& soft, const Columns& across) const;
};

inline bool ColumnRaster::begin (juce::Graphics& g, const juce::Component& owner, float tall)
{
    const float wanted = juce::jlimit (1.0f, 2.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto where = pixelPhase (owner, wanted);
    const auto device = (owner.getLocalBounds().toFloat().withHeight (tall) * wanted + where).getSmallestIntegerContainer();
    const int w = juce::jmax (1, device.getRight()), h = juce::jmax (1, device.getBottom());
    if (image.isNull() || w != width || h != height || std::abs (wanted - scale) > 0.001f || where != phase)
    {
        if (image.isNull() || w != width || h != height) image = juce::Image (juce::Image::ARGB, w, h, false);
        width = w;
        height = h;
        scale = wanted;
        phase = where;
        rows.clear();
        dirty = true;
    }
    if (rows.empty()) readBackdrop (owner);
    if (! dirty) return false;
    dirty = false;
    data = std::make_unique<juce::Image::BitmapData> (image, juce::Image::BitmapData::writeOnly);
    return true;
}

/** The picture starts from the window's own backdrop, so that it has no edges: one colour per row, read off a narrow strip. */
inline void ColumnRaster::readBackdrop (const juce::Component& owner)
{
    auto* parent = owner.getParentComponent();
    const auto whole = parent != nullptr ? parent->getLocalBounds().toFloat() : owner.getLocalBounds().toFloat();
    const float top = parent != nullptr ? (float) owner.getY() : 0.0f;
    juce::Image strip (juce::Image::ARGB, 4, height, true);
    {
        juce::Graphics g (strip);
        g.addTransform (juce::AffineTransform::translation (0.0f, -top).scaled (scale).translated (0.0f, phase.y));
        stag::style::paintBackdrop (g, whole);
    }
    const juce::Image::BitmapData pixels (strip, juce::Image::BitmapData::readOnly);
    rows.resize ((size_t) height);
    for (int y = 0; y < height; ++y) rows[(size_t) y] = pixels.getPixelColour (1, y).getARGB() | 0xff000000u;
}

inline void ColumnRaster::backdrop()
{
    for (int row = 0; row < height; ++row)
    {
        auto* px = reinterpret_cast<juce::uint32*> (data->getLinePointer (row));      // 0xAARRGGBB, JUCE's layout on macOS and Windows
        std::fill (px, px + width, rows[(size_t) row]);
    }
}

inline void ColumnRaster::draw (juce::Graphics& g)
{
    data.reset();
    juce::Graphics::ScopedSaveState state (g);
    g.addTransform (juce::AffineTransform::translation (st::paint::pastThePixel - phase.x, st::paint::pastThePixel - phase.y).scaled (1.0f / scale));
    g.setOpacity (1.0f);
    g.drawImageAt (image, 0, 0);
}

/** A line in pixels, and how gently it may be cut off in each column: a steep stretch is spread over as many rows as it
    crosses. Lines don't reach over gaps. */
inline void ColumnRaster::place (const Columns& from, Columns& to, Columns& soft, const Columns& across) const
{
    const auto n = (size_t) width;
    to.resize (n);
    soft.resize (n);
    for (size_t i = 0; i < n; ++i) to[i] = toY (from[i]);
    for (size_t i = 0; i < n; ++i)
    {
        const size_t l = i > 0 && across[i - 1] > 0.0f ? i - 1 : i, r = i + 1 < n && across[i + 1] > 0.0f ? i + 1 : i;
        soft[i] = 1.0f / juce::jmax (1.0f, std::abs (to[r] - to[l]) / (float) juce::jmax ((size_t) 1, r - l));
    }
}

inline void ColumnRaster::body (const Columns& top, const Columns& bottom, juce::Colour colour, float a0, float y0, float a1, float y1, const Columns& across)
{
    place (top, a, softA, across);
    place (bottom, b, softB, across);
    int x0 = width, x1 = 0;
    float first = (float) height, last = 0.0f;
    for (int x = 0; x < width; ++x)
    {
        const auto i = (size_t) x;
        if (across[i] < 0.003f || b[i] <= a[i]) continue;
        x0 = juce::jmin (x0, x);
        x1 = x + 1;
        first = juce::jmin (first, a[i] - 1.0f / softA[i]);
        last = juce::jmax (last, b[i] + 1.0f / softB[i]);
    }
    const juce::uint32 ink = colour.getARGB();
    const int r0 = juce::jmax (0, (int) std::floor (first)), r1 = juce::jmin (height, (int) std::ceil (last) + 1);
    const float* ta = a.data(); const float* tb = b.data(); const float* sa = softA.data(); const float* sb = softB.data(); const float* al = across.data();
    for (int row = r0; row < r1; ++row)
    {
        const float yy = (float) row + 0.5f;
        const float strength = 256.0f * clamp01 (juce::jmap (clamp01 (((yy - phase.y) / scale - y0) / (y1 - y0)), a0, a1));
        if (strength < 0.5f) continue;
        auto* __restrict px = reinterpret_cast<juce::uint32*> (data->getLinePointer (row));
        // branch-free, so that it runs four pixels at a time
        for (int x = x0; x < x1; ++x)
        {
            const float cover = std::min (1.0f, std::max (0.0f, (yy - ta[x]) * sa[x] + 0.5f)) * std::min (1.0f, std::max (0.0f, (tb[x] - yy) * sb[x] + 0.5f));
            px[x] = blended (px[x], ink, (juce::uint32) (strength * cover * al[x] + 0.5f));
        }
    }
}

inline void ColumnRaster::line (const Columns& y, float thickness, juce::Colour colour, float alpha, const Columns& across)
{
    const float half = 0.5f * thickness * scale, full = juce::jmin (1.0f, 2.0f * half), beside = juce::jlimit (0.0f, 1.0f, half - 0.5f);
    const juce::uint32 ink = colour.getARGB() | 0xff000000u;
    const int rowStep = data->lineStride / 4;
    a.resize ((size_t) width);
    for (size_t i = 0; i < a.size(); ++i) a[i] = toY (y[i]);

    // how far the line runs up or down within a column
    struct Span
    {
        float centre = 0.0f, reach = 0.0f, weight = 0.0f;         // weight: 0 = level, 1 = steep
        float cover (float yy) const noexcept { return weight * clamp01 (reach + 0.5f - std::abs (yy - centre)); }
    };
    auto span = [&] (int x) -> Span
    {
        if (x < 0 || x >= width || across[(size_t) x] <= 0.0f) return {};
        const float here = a[(size_t) x];
        const float before = x > 0 && across[(size_t) x - 1] > 0.0f ? 0.5f * (a[(size_t) x - 1] + here) : here;      // halfway to its neighbours
        const float after = x + 1 < width && across[(size_t) x + 1] > 0.0f ? 0.5f * (a[(size_t) x + 1] + here) : here;
        const float lo = juce::jmin (before, here, after), hi = juce::jmax (before, here, after);
        return { 0.5f * (lo + hi), 0.5f * (hi - lo), clamp01 (0.5f * (hi - lo) - 0.5f) };
    };

    Span left, here = span (0);
    for (int x = 0; x < width; ++x)
    {
        const auto right = span (x + 1);
        const float opacity = juce::jmin (1.0f, alpha * across[(size_t) x]);
        if (opacity >= 0.003f)
        {
            const float yc = here.centre, stretch = std::sqrt (1.0f + 4.0f * here.reach * here.reach);
            const float reach = juce::jmin ((half + 0.5f) * stretch, half + 0.5f + here.reach);
            float top = yc - reach, bottom = yc + reach;
            // a steep stretch in the next column is wider than that column: it covers part of this one
            const bool steep = beside > 0.0f && (left.weight > 0.0f || right.weight > 0.0f);
            if (steep)
                for (const auto& n : { left, right })
                    if (n.weight > 0.0f) { top = juce::jmin (top, n.centre - n.reach - 0.5f); bottom = juce::jmax (bottom, n.centre + n.reach + 0.5f); }

            const int y0 = juce::jmax (0, (int) std::floor (top - 0.5f)), y1 = juce::jmin (height - 1, (int) std::ceil (bottom - 0.5f));
            const float perRow = 1.0f / stretch, strength = 256.0f * opacity;
            if (y0 <= y1)
            {
                auto* px = reinterpret_cast<juce::uint32*> (data->getPixelPointer (x, y0));
                for (int row = y0; row <= y1; ++row, px += rowStep)
                {
                    const float yy = (float) row + 0.5f, off = std::abs (yy - yc);
                    float cover = juce::jmin (full, half + 0.5f - off * perRow, reach - off);
                    if (steep) cover = juce::jmax (cover, beside * juce::jmax (left.cover (yy), right.cover (yy)));
                    if (cover > 0.0f) *px = blended (*px, ink, (juce::uint32) (strength * cover + 0.5f));
                }
            }
        }
        left = here;
        here = right;
    }
}

inline void ColumnRaster::glow (const Columns& y, float thickness, float blur, juce::Colour colour, float alpha, const Columns& across)
{
    // a wide stroke at low resolution, blurred with two boxes, laid over the picture
    const float cell = juce::jmax (1.0f, 0.5f * blur * scale);
    const int w = (int) std::ceil ((float) width / cell) + 1, h = (int) std::ceil ((float) height / cell) + 1;
    constexpr int r = 2;
    cells.assign ((size_t) w * (size_t) h, 0.0f);
    cellScratch.assign ((size_t) w * (size_t) h, 0.0f);
    const float half = 0.5f * thickness * scale / cell;
    int r0 = h, r1 = 0;
    for (int c = 0; c < w; ++c)
    {
        // the stretch of the line in this column of cells
        float lo = 1.0e9f, hi = -1.0e9f, strength = 0.0f;
        int n = 0;
        for (int x = (int) ((float) c * cell); x < juce::jmin (width, (int) ((float) (c + 1) * cell)); ++x, ++n)
        {
            if (across[(size_t) x] <= 0.0f) continue;
            const float v = toY (y[(size_t) x]) / cell;
            lo = juce::jmin (lo, v);
            hi = juce::jmax (hi, v);
            strength += across[(size_t) x];
        }
        if (strength <= 0.0f) continue;
        strength /= (float) n;
        const float steep = juce::jmin (1.0f, 2.5f / juce::jmax (1.0f, hi - lo + 1.0f));      // a steep stretch glows no stronger than a level one
        const int from = juce::jmax (0, (int) std::floor (lo - half)), to = juce::jmin (h - 1, (int) std::ceil (hi + half));
        for (int row = from; row <= to; ++row)
        {
            const float at = (float) row + 0.5f;
            cells[(size_t) row * (size_t) w + (size_t) c] = strength * juce::jmax (steep, 0.4f) * clamp01 (juce::jmin (at - lo, hi - at) + half + 0.5f);
        }
        r0 = juce::jmin (r0, from);
        r1 = juce::jmax (r1, to + 1);
    }
    if (r1 <= r0) return;
    r0 = juce::jmax (0, r0 - 2 * r);
    r1 = juce::jmin (h, r1 + 2 * r);
    constexpr float share = 1.0f / (float) (2 * r + 1);
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int row = r0; row < r1; ++row)
        {
            const float* s = &cells[(size_t) row * (size_t) w];
            float* d = &cellScratch[(size_t) row * (size_t) w];
            for (int x = 0; x < w; ++x)
            {
                float sum = 0.0f;
                for (int k = -r; k <= r; ++k) sum += s[juce::jlimit (0, w - 1, x + k)];
                d[x] = sum * share;
            }
        }
        for (int row = r0; row < r1; ++row)
        {
            float* d = &cells[(size_t) row * (size_t) w];
            std::fill (d, d + w, 0.0f);
            for (int k = juce::jmax (r0, row - r); k <= juce::jmin (r1 - 1, row + r); ++k)
            {
                const float* s = &cellScratch[(size_t) k * (size_t) w];
                for (int x = 0; x < w; ++x) d[x] += s[x] * share;
            }
        }
    }

    // where each row of cells has any light at all: most of the picture has none
    spanFrom.assign ((size_t) h + 1, w);
    spanTo.assign ((size_t) h + 1, 0);
    for (int row = r0; row < r1; ++row)
    {
        const float* s = &cells[(size_t) row * (size_t) w];
        int first = 0, last = w - 1;
        while (first < w && s[first] < 1.0e-4f) ++first;
        while (last >= first && s[last] < 1.0e-4f) --last;
        spanFrom[(size_t) row] = first;
        spanTo[(size_t) row] = last + 1;
    }

    const juce::uint32 ink = colour.getARGB() | 0xff000000u;
    const int top = juce::jmax (0, (int) ((float) r0 * cell)), bottom = juce::jmin (height, (int) ((float) r1 * cell));
    a.resize ((size_t) width);
    b.resize ((size_t) width);
    int held = -1;
    auto stretch = [&] (int row, Columns& out)
    {
        const float* s = &cells[(size_t) juce::jlimit (0, h - 1, row) * (size_t) w];
        const float step = 1.0f / cell;
        for (int x = 0; x < width; ++x)
        {
            const float c = juce::jmax (0.0f, ((float) x + 0.5f) * step - 0.5f);
            const int i = juce::jmin (w - 2, (int) c);
            out[(size_t) x] = s[i] + (s[i + 1] - s[i]) * (c - (float) i);
        }
    };
    for (int row = top; row < bottom; ++row)
    {
        const float at = juce::jmax (0.0f, ((float) row + 0.5f) / cell - 0.5f), mix = at - std::floor (at);
        if ((int) at != held)
        {
            if ((int) at == held + 1 && held >= 0) std::swap (a, b); else stretch ((int) at, a);
            stretch ((int) at + 1, b);
            held = (int) at;
        }
        const auto k = (size_t) juce::jlimit (0, h - 1, (int) at);
        const int c0 = juce::jmin (spanFrom[k], spanFrom[k + 1]), c1 = juce::jmax (spanTo[k], spanTo[k + 1]);
        if (c1 <= c0) continue;
        auto* px = reinterpret_cast<juce::uint32*> (data->getLinePointer (row));
        const float *g0 = a.data(), *g1 = b.data();
        const float strength = 256.0f * clamp01 (alpha);
        for (int x = juce::jmax (0, (int) ((float) (c0 - 1) * cell)); x < juce::jmin (width, (int) ((float) (c1 + 1) * cell) + 1); ++x)
            if (const auto v = (juce::uint32) (strength * (g0[x] + (g1[x] - g0[x]) * mix) + 0.5f); v > 0)
                px[x] = blended (px[x], ink, v);
    }
}

inline void ColumnRaster::upright (float x, float y0, float y1, float alpha)
{
    const float at = x * scale + phase.x, half = juce::jmax (0.5f, 0.35f * scale);
    for (int column = juce::jmax (0, (int) std::floor (at - half)); column < juce::jmin (width, (int) std::ceil (at + half) + 1); ++column)
    {
        const float cover = clamp01 (half + 0.5f - std::abs ((float) column + 0.5f - at));
        if (cover <= 0.0f) continue;
        for (int row = juce::jmax (0, (int) toY (y0)); row < juce::jmin (height, (int) toY (y1)); ++row)
        {
            const float part = (((float) row + 0.5f - phase.y) / scale - y0) / (y1 - y0);
            auto& px = *reinterpret_cast<juce::uint32*> (data->getPixelPointer (column, row));
            px = blended (px, 0xffffffffu, (juce::uint32) (256.0f * alpha * cover * clamp01 (3.3f * juce::jmin (part, 1.0f - part)) + 0.5f));
        }
    }
}

} // namespace plain
