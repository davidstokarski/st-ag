#include "Style.h"

namespace stag::style
{

void applyTheme()
{
    // The same graphite as the rest of the family, in its two hues: warm white for everything you set and for what you hear,
    // purple for what the plug-in does to it.
    auto& t = st::Theme::get();
    t.style = st::Theme::Style::silk;             // smoked glass, lifted tabs, open knob outlines, sentence case
    t.displayTop  = juce::Colour (0xff242229);
    t.displayGlow = juce::Colour (0xff3b3a43);
    t.bg0 = juce::Colour (0xff111013);
    t.bg1 = juce::Colour (0xff17161a);
    t.bg2 = juce::Colour (0xff1f1e23);
    t.bg3 = juce::Colour (0xff29282e);
    t.bg4 = juce::Colour (0xff36353c);
    t.stroke = juce::Colour (0xff36353b);
    t.strokeSoft = juce::Colour (0xff201f24);
    t.highlight = juce::Colour (0x12ffffff);
    t.glassPanel = juce::Colour (0xa8292830);
    t.text = juce::Colour (0xffeeedf1);
    t.textDim = juce::Colour (0xffa9a7b1);
    t.textFaint = juce::Colour (0xff8f8d97);
    t.spectrum = juce::Colour (0xffd9d7e0);       // levels, spectrum, meters
    t.curve = juce::Colour (0xfff4f1f8);
    t.accent = juce::Colour (0xffe6dccd);         // warm white
    t.accent2 = juce::Colour (0xffe6dccd);
    t.danger = juce::Colour (0xffe9857c);         // clipping and destructive states only
    t.positive = juce::Colour (0xff5b9bf0);
    t.warning = juce::Colour (0xffd8d04f);
}

juce::Colour controlColour()   { return st::Theme::get().accent; }
juce::Colour liveColour()      { return juce::Colour (0xffa873f2); }
juce::Colour moduleColour (Module m)
{
    // what an effect's picture is about: your setting (warm white) or what is done to the guitar (purple)
    return m == Module::compress || m == Module::eq || m == Module::saturate || m == Module::deNoise ? controlColour() : liveColour();
}

//==============================================================================
void paintBackdrop (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = st::Theme::get();
    juce::ColourGradient base (t.displayTop, 0.0f, r.getY() + 41.0f, t.silkWell, 0.0f, r.getBottom() - 32.0f, false);
    base.addColour (0.4, t.bg1);
    base.addColour (0.75, t.bg0);
    g.setGradientFill (base);
    g.fillRect (r);
}

void paintHeader (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1b1a1e), 0.0f, r.getY(), juce::Colour (0xff161518), 0.0f, r.getBottom(), false));
    g.fillRect (r);
}

void paintTray (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = st::Theme::get();
    g.setColour (t.bg0.interpolatedWith (t.bg1, 0.8f));
    g.fillRect (r);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRect (r.withHeight (0.8f));
}

namespace
{
    constexpr int kCardMargin = 12;                  // room for the shadow around a card

    /** Shadow, glass and the light on the upper edge. Soft gradients are by far the costliest part of a frame, and a card's only
        change with its size: they are drawn once per size and scale (the image cache drops what is not shown for a while). */
    juce::Image cardGlass (float w, float h, float radius, float scale)
    {
        const auto key = juce::String ("ST AG card ") + juce::String (w, 2) + " " + juce::String (h, 2) + " " + juce::String (radius, 2) + " " + juce::String (scale, 3);
        const auto hash = key.hashCode64();
        if (auto ready = juce::ImageCache::getFromHashCode (hash); ready.isValid()) return ready;
        juce::Image image (juce::Image::ARGB, juce::roundToInt (std::ceil ((w + 2.0f * kCardMargin) * scale)), juce::roundToInt (std::ceil ((h + 2.0f * kCardMargin) * scale)), true);
        {
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::scale (scale));
            const juce::Rectangle<float> box ((float) kCardMargin, (float) kCardMargin, w, h);
            st::paint::softShadow (g, box, radius, 8.0f, 0.34f);
            juce::ColourGradient glass (juce::Colour (0xff34323a).withAlpha (0.55f), 0.0f, box.getY(), juce::Colour (0xff17161a).withAlpha (0.78f), 0.0f, box.getBottom(), false);
            glass.addColour (0.4, juce::Colour (0xff222127).withAlpha (0.62f));
            g.setGradientFill (glass);
            g.fillRoundedRectangle (box, radius);
            juce::ColourGradient light (juce::Colours::white.withAlpha (0.19f), 0.0f, box.getY(), juce::Colours::white.withAlpha (0.0f), 0.0f, box.getY() + box.getHeight() * 0.3f, false);
            g.setGradientFill (light);
            g.drawRoundedRectangle (box.reduced (0.4f), radius - 0.4f, 0.85f);
        }
        juce::ImageCache::addImageToCache (image, hash);
        return image;
    }
}

void paintCard (juce::Graphics& g, juce::Rectangle<float> box, float radius, juce::Colour tint, float lit)
{
    if (box.getWidth() < 1.0f || box.getHeight() < 1.0f) return;
    const float scale = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    g.setOpacity (1.0f);
    g.drawImageTransformed (cardGlass (box.getWidth(), box.getHeight(), radius, scale),
                            juce::AffineTransform::scale (1.0f / scale).translated (box.getX() - (float) kCardMargin, box.getY() - (float) kCardMargin));
    g.setColour (juce::Colours::white.withAlpha (0.112f));       // the edge itself is drawn live: sharp at every window size
    g.drawRoundedRectangle (box.reduced (0.4f), radius - 0.4f, 0.85f);
    if (lit <= 0.01f) return;
    g.setColour (tint.withAlpha (0.55f * lit));
    g.drawRoundedRectangle (box.reduced (0.4f), radius - 0.4f, 0.85f);
}

void paintMovingCard (juce::Graphics& g, juce::Rectangle<float> box, float radius, juce::Colour tint, float lit)
{
    // One large card, laid over the box four times, each time only where it fits: the upper left part from its upper left corner,
    // the lower right part from its lower right corner and so on. Between the corners a card is even from side to side, and its
    // colours down the middle change only slowly, so the parts meet without a seam. Pictures put down pixel for pixel cost a
    // fraction of stretched ones or of gradients.
    constexpr float w = 420.0f, h = 210.0f;
    const int end = kCardMargin + juce::roundToInt (std::ceil (radius)) + 4;
    if (box.getWidth() > w || box.getHeight() > h || box.getWidth() < (float) (2 * end) || box.getHeight() < (float) (2 * end)) { paintCard (g, box, radius, tint, lit); return; }
    const float scale = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto glass = cardGlass (w, h, radius, scale);
    const auto all = box.expanded ((float) kCardMargin);
    const float iw = (float) glass.getWidth() / scale, ih = (float) glass.getHeight() / scale;
    const float split = std::round (all.getCentreX()), cut = all.getBottom() - (float) end;
    g.setOpacity (1.0f);
    for (int part = 0; part < 4; ++part)
    {
        const bool right = (part & 1) != 0, low = (part & 2) != 0;
        const auto area = juce::Rectangle<float>::leftTopRightBottom (right ? split : all.getX(), low ? cut : all.getY(), right ? all.getRight() : split, low ? all.getBottom() : cut);
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area.toNearestInt());
        g.drawImageTransformed (glass, juce::AffineTransform::scale (1.0f / scale).translated (right ? all.getRight() - iw : all.getX(), low ? all.getBottom() - ih : all.getY()));
    }
    g.setColour (juce::Colours::white.withAlpha (0.112f));
    g.drawRoundedRectangle (box.reduced (0.4f), radius - 0.4f, 0.85f);
    if (lit <= 0.01f) return;
    g.setColour (tint.withAlpha (0.55f * lit));
    g.drawRoundedRectangle (box.reduced (0.4f), radius - 0.4f, 0.85f);
}

void paintWell (juce::Graphics& g, juce::Rectangle<float> box, float radius)
{
    g.setColour (juce::Colour (0xff0a090c).withAlpha (0.5f));
    g.fillRoundedRectangle (box, radius);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.drawRoundedRectangle (box.reduced (0.4f), radius - 0.4f, 0.8f);
}

void paintLabel (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Justification just, bool bright)
{
    const auto& t = st::Theme::get();
    g.setFont (st::fonts::semibold (11.2f));
    g.setColour (bright ? t.text : t.textDim);
    g.drawText (text, r, just, false);
}

void paintChevron (juce::Graphics& g, juce::Point<float> c, juce::Colour colour, float width)
{
    const float w = width * 0.5f;
    juce::Path p;
    p.startNewSubPath (c.x - w, c.y - w * 0.5f);
    p.lineTo (c.x, c.y + w * 0.5f);
    p.lineTo (c.x + w, c.y - w * 0.5f);
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void paintUnderline (juce::Graphics& g, float x, float y, float half, float step, int lines, juce::Colour colour, float thickness)
{
    static constexpr float alpha[] = { 1.0f, 0.45f, 0.2f };
    constexpr float pitch = 2.35f;
    for (int i = 0; i < juce::jmin (3, lines); ++i)
    {
        const float w = half - step * (float) i, h = i == 0 ? thickness : juce::jmin (thickness, 1.1f);
        g.setColour (colour.withMultipliedAlpha (alpha[i]));
        g.fillRoundedRectangle (juce::Rectangle<float> (2.0f * w, h).withCentre ({ x, y + pitch * (float) i }), h * 0.5f);
    }
}

void fillFace (juce::Graphics& g, const juce::Path& shape, juce::Rectangle<float> box, float lift)
{
    const auto& t = st::Theme::get();
    const auto light = juce::Colours::white.withAlpha (lift);
    g.setGradientFill (juce::ColourGradient (t.silkFaceTop.withAlpha (0.98f).overlaidWith (light), 0.0f, box.getY(),
                                             t.silkFace.withAlpha (0.98f).overlaidWith (light), 0.0f, box.getBottom(), false));
    g.fillPath (shape);
}

} // namespace stag::style
