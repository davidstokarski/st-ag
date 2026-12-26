#pragma once
#include "Still.h"

namespace stag
{

/** The picture of a display, written straight into opaque images at the screen's resolution. Every line, fill and glow in it is
    a function of x (one y per pixel column), so a dozen soft threads cost a fraction of what stroking paths would. All
    coordinates are those of the component.

    It has two layers. The ground stands still: it is written once. What moves lies over it in an image just as high as it has to
    be, because an image that is new on every frame costs its size again and again (the system takes a copy of it).

        if (raster.begin (g, *this, tall))
        {
            if (raster.ground ({ what it depends on })) { raster.backdrop(); raster.line (...); }
            raster.moving (top, bottom);
            raster.body (...); raster.line (...);
            raster.inFront ({ what it depends on }, [&] { raster.glow (...); raster.line (...); });
            raster.end();
        }
        raster.draw (g);

    What is still of one colour is kept as such, in tiles of 32 columns by one row, and only filled in at the end: laying a body
    over a tile that is all body or all ground takes one pixel's work, not 32. The result is the same to the bit.

    What stands still in front of the moving part (a curve with its glow) is remembered tile by tile: over a tile of one colour, or
    over plain ground, it looks as it did the last time. Only where something uneven lies behind it, it is laid over it again. */
class ColumnRaster
{
public:
    using Columns = std::vector<float>;

    /** The picture has changed: the next begin() asks for a new one. */
    void invalidate() noexcept { dirty = true; }
    /** Returns true if the picture has to be written. It covers the component's whole width, down to `tall`. */
    bool begin (juce::Graphics&, const juce::Component& owner, float tall);
    /** True if there is a picture, and nobody has asked for a new one: the next can then be written ahead of being drawn. */
    bool isReady() const noexcept { return ! dirty && scale > 0.0f; }
    /** True if the last picture has been drawn. */
    bool wasShown() const noexcept { return shown; }
    /** Shows the picture. */
    void draw (juce::Graphics&);
    /** Lets go of the images (while the display is hidden). */
    void release();

    /** Returns true if the ground has to be drawn, because something in `key` (or the size) is not what it was. */
    bool ground (std::initializer_list<float> key);
    /** Everything drawn after this moves, and lies between these heights (and columns). */
    void moving (float top, float bottom, float left = -1.0e5f, float right = 1.0e5f);
    void moving (juce::Range<float> rows, float left = -1.0e5f, float right = 1.0e5f) { moving (rows.getStart(), rows.getEnd(), left, right); }
    /** Draws what stands still in front of what moves. `key`: all it depends on. The last thing before end(). */
    void inFront (std::vector<float> key, const std::function<void()>& draw);
    /** The picture is complete. */
    void end();
    /** The part of the component that is not ground. */
    juce::Rectangle<int> movingArea() const;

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

    /** Takes the heights of a line (or the edge of a body) into `rows`, with `room` around it. */
    static void include (juce::Range<float>& rows, const Columns& y, const Columns& across, float room);
    /** The room a glow takes on both sides of its line. */
    static float glowRoom (float thickness, float blur) noexcept { return 0.5f * thickness + 3.5f * blur + 2.0f; }

    /** For tests: everything moves, so nothing depends on the heights given to moving(), and nothing is remembered. */
    bool wholePicture = false;

private:
    static constexpr int tile = 32;
    enum : juce::uint32 { asGround = 0, written = 1, asKept = 2 };      // a tile's state; anything else is the one colour it has (opaque)

    struct Layer
    {
        juce::Image image;
        std::unique_ptr<juce::Image::BitmapData> data;
        juce::uint32* pixels = nullptr;
        int stride = 0;                                     // pixels from row to row
        int r0 = 0, r1 = 0, c0 = 0, c1 = 0, across = 0;     // the rows and columns it covers, and its tiles per row
        std::vector<juce::uint32> tiles, held;              // held: what the image has in it from the last time, tile by tile

        void open (juce::Image::BitmapData::ReadWriteMode);
        void close() { data.reset(); pixels = nullptr; }
        juce::uint32* row (int r) const noexcept { return pixels + (std::ptrdiff_t) (r - r0) * stride - c0; }     // indexed by column
        juce::uint32* tileRow (int r) noexcept { return tiles.data() + (std::ptrdiff_t) (r - r0) * across - c0 / tile; }   // by column / 32
    };
    Layer base, front;
    int heldFrom = 0;                              // the first column of what front.held is about
    Layer* on = &front;                            // the one being written
    std::vector<float> groundKey, frontKey;
    std::vector<juce::uint32> kept, keptOver, behind;      // tiles with what stands in front; the state each was drawn over; scratch
    bool groundReady = false;                      // `base` holds the ground
    bool dirty = true, shown = false;
    bool inOnePiece = false;                       // everything moves
    int roomy = 0;                                 // for how many pictures the front image has been much too high

    int width = 0, height = 0;
    float scale = 0.0f;
    juce::Point<float> phase;                      // where the component starts between two device pixels

    Columns a, b, softA, softB, strengths;         // scratch
    Columns padded, there, centre, reach, extent, weight, opacity, perRow;
    std::vector<float> cells, cellScratch, cellPart;
    std::vector<int> cellOf;
    std::vector<juce::Range<int>> lit;
    std::vector<juce::uint32> rows;                // the backdrop

    void readBackdrop (const juce::Component&);
    float toY (float y) const noexcept { return y * scale + phase.y; }
    void place (const Columns& from, Columns& to, Columns& soft, const Columns& across);
    int tilesAcross() const noexcept { return (width + tile - 1) / tile; }
    const juce::uint32* keptRow (int r) const noexcept { return kept.data() + (std::ptrdiff_t) r * tilesAcross() * tile; }     // by column
    /** Fills in the pixels of a stack of tiles, before something uneven is drawn on them. Returns false if there is nothing to draw
        on, because all of them are taken from what is remembered. */
    bool fillIn (int column, int from, int to);
    /** Those among them that are taken from what is remembered may be drawn on all the same: they are put right at the end. */
    void allowDrawing (int column, int from, int to);
    /** Fills in all that is left. */
    void finish (Layer&);
};

} // namespace stag
