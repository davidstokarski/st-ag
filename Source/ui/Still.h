#pragma once
#include "Common.h"

// What stands still while something beside or behind it moves is drawn from pictures. On a Mac all that lies between two things
// that moved is painted again with them, so a meter at the top and a picture at the bottom of the window have everything in
// between drawn on every frame.
namespace stag
{

/** For tests: everything is painted directly, as if there were no pictures. */
inline bool paintWithoutPictures = false;
/** How often something small is painted the same before it gets a picture: handing the system a new image costs as much as
    drawing a few lines several times over. (Tests set it to 1.) */
inline int paintsBeforePicture = 8;

/** Where a component's top left falls between two pixels of the screen, at `scale` of them to a px of its own. Inside a component
    that JUCE keeps as an image: of that image. */
juce::Point<float> pixelPhase (const juce::Component&, float scale);

/** A picture of something that stands still, for contents that depend on a few numbers and a text. Like st::StillPicture: while
    they change, and in the first frames after that, it is painted directly. Unlike that one it also lies exactly on the pixels
    inside a component that JUCE keeps as an image (the miniatures on the cards), and costs nothing outside of what is drawn. */
class StillPicture
{
public:
    struct Key { std::vector<float> numbers; juce::String text; bool operator== (const Key&) const = default; };

    /** `draw` paints the content, in the owner's coordinates, inside `area`. */
    void paint (juce::Graphics&, const juce::Component& owner, juce::Rectangle<int> area, const Key&, const std::function<void (juce::Graphics&)>& draw);
    void release() { image = {}; known.reset(); }

private:
    std::optional<Key> known;
    juce::Rectangle<int> keptArea;
    juce::Point<float> phase;
    float scale = 0.0f;
    int same = 0;                              // paints since something changed
    juce::Image image;
};

/** Keeps a component and all in it as an image, like setBufferedToImage(), with two differences: the image lies exactly on the
    pixels of the screen, so at no size of the window does anything look softer than without it, and while something in the
    component changes with every frame it is painted directly (an image for one frame costs more than it saves).

    Parts of it that move with the music are left out of the image and painted over it: keepLive (part), and repaintLive (part)
    when it moved. Nothing else may lie on top of them. */
class StillImage : public juce::CachedComponentImage
{
public:
    /** The component owns it. */
    static void keep (juce::Component& c) { c.setCachedComponentImage (new StillImage (c, false)); }
    /** A part that moves inside a component that is kept. */
    static void keepLive (juce::Component& c) { c.setCachedComponentImage (new StillImage (c, true)); }
    /** Instead of repaint(), when only this part has changed: the image around it stays. */
    static void repaintLive (juce::Component&);

    void paint (juce::Graphics&) override;
    bool invalidateAll() override { valid.clear(); changed = true; return true; }
    bool invalidate (const juce::Rectangle<int>& area) override;
    void releaseResources() override { image = {}; }

private:
    StillImage (juce::Component& c, bool isLive) : owner (c), live (isLive) {}

    juce::Component& owner;
    const bool live;
    std::vector<juce::Component::SafePointer<juce::Component>> parts;      // the live ones in here, found while the image is taken
    bool within = false;                                                 // a live one that is in the image all the same
    static StillImage* taking;                                           // whose image is being taken
    static StillImage* moved;                                            // the part repaintLive() was called for
    juce::Image image;
    juce::RectangleList<int> valid;            // in pixels of the image
    float scale = 1.0f;
    juce::Point<float> phase;
    bool changed = true;                       // since it was painted last
    int same = 0;                              // paints since then

    bool leaveOut (StillImage&);
    void paintParts (juce::Graphics&);
    juce::Rectangle<int> onPixels (juce::Rectangle<int> r) const { return (r.toFloat() * scale + phase).getSmallestIntegerContainer(); }
};

/** Hands all that is repainted during a frame on as one area. A Mac paints everything between two places that changed anyway, but
    each place costs the system something on its own (a dozen of them more than all that is drawn there). Elsewhere it does
    nothing: there only the places themselves are painted. */
class OneRepaint : public juce::CachedComponentImage
{
public:
    /** `c` holds all that moves, and owns this. */
    explicit OneRepaint (juce::Component& c) : owner (c) {}
    static OneRepaint* install (juce::Component&);

    /** From here to its end repaints are collected. */
    struct Frame
    {
        explicit Frame (OneRepaint* r) : all (r) { if (all != nullptr) all->collecting = true; }
        ~Frame() { if (all != nullptr) all->handOn(); }
        OneRepaint* all;
        JUCE_DECLARE_NON_COPYABLE (Frame)
    };

    void paint (juce::Graphics& g) override { owner.paintEntireComponent (g, false); }
    bool invalidateAll() override { return invalidate (owner.getLocalBounds()); }
    bool invalidate (const juce::Rectangle<int>& area) override
    {
        if (collecting) dirty = dirty.getUnion (area);
        return ! collecting;
    }
    void releaseResources() override {}

private:
    void handOn()
    {
        collecting = false;
        if (const auto area = std::exchange (dirty, {}); ! area.isEmpty()) owner.repaint (area);
    }

    juce::Component& owner;
    juce::Rectangle<int> dirty;
    bool collecting = false;
};

} // namespace stag
