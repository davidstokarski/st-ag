#pragma once
#include "Common.h"

namespace stag
{

/** The moving part of the EQ display, written straight into one opaque image at the screen's resolution (as in ST Vox). Every
    line, fill and glow in it is a function of x (one y per pixel column), so a dozen soft threads cost a fraction of what
    stroking paths would. All coordinates are those of the component; the image covers its whole width down to `tall`. */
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

} // namespace stag
