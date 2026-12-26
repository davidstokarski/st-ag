#include "Still.h"

namespace stag
{

juce::Point<float> pixelPhase (const juce::Component& c, float scale)
{
    // up to the window, or to the component whose image this is painted into
    auto* top = &c;
    auto isImage = [] (juce::CachedComponentImage* i) { return i != nullptr && dynamic_cast<StillImage*> (i) == nullptr && dynamic_cast<OneRepaint*> (i) == nullptr; };
    while (top->getParentComponent() != nullptr && ! isImage (top->getCachedComponentImage())) top = top->getParentComponent();
    const float own = juce::Component::getApproximateScaleFactorForComponent (&c);
    if (top == &c || own <= 0.0f) return {};
    const auto p = top->getLocalPoint (&c, juce::Point<float>()) * (scale * juce::Component::getApproximateScaleFactorForComponent (top) / own);
    auto part = [] (float v) { const float f = v - std::floor (v); return f < 0.002f || f > 0.998f ? 0.0f : f; };
    return { part (p.x), part (p.y) };
}

OneRepaint* OneRepaint::install (juce::Component& c)
{
   #if JUCE_MAC
    auto* r = new OneRepaint (c);
    c.setCachedComponentImage (r);
    return r;
   #else
    juce::ignoreUnused (c);
    return nullptr;
   #endif
}

void StillPicture::paint (juce::Graphics& g, const juce::Component& owner, juce::Rectangle<int> area, const Key& key, const std::function<void (juce::Graphics&)>& draw)
{
    if (area.isEmpty() || ! g.clipRegionIntersects (area)) return;
    const juce::Graphics::ScopedSaveState state (g);
    if (paintWithoutPictures) { draw (g); return; }
    const float wanted = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto where = pixelPhase (owner, wanted);
    if (! known.has_value() || ! (*known == key) || area != keptArea || std::abs (wanted - scale) > 0.001f || where.getDistanceFrom (phase) > 0.01f)
    {
        image = {};
        known = key;
        keptArea = area;
        scale = wanted;
        phase = where;
        same = 0;
        draw (g);
        return;
    }
    if (image.isNull() && ++same < paintsBeforePicture) { draw (g); return; }
    const auto pixels = (area.toFloat() * scale + phase).getSmallestIntegerContainer();
    const auto place = juce::AffineTransform::scale (scale).translated (phase - pixels.getPosition().toFloat());
    if (image.isNull())
    {
        image = juce::Image (juce::Image::ARGB, pixels.getWidth(), pixels.getHeight(), true);
        juce::Graphics into (image);
        into.addTransform (place);
        draw (into);
    }
    g.setOpacity (1.0f);
    g.drawImageTransformed (image, juce::AffineTransform::translation (st::paint::pastThePixel, st::paint::pastThePixel).followedBy (place.inverted()));
}

StillImage* StillImage::taking = nullptr;
StillImage* StillImage::moved = nullptr;

void StillImage::repaintLive (juce::Component& c)
{
    const juce::ScopedValueSetter<StillImage*> only (moved, dynamic_cast<StillImage*> (c.getCachedComponentImage()));
    c.repaint();
}

/** A live part asks whether it stays out of the image that is being taken. Not if it lies in something half transparent. */
bool StillImage::leaveOut (StillImage& part)
{
    part.within = false;
    for (auto* c = &part.owner; c != &owner && c != nullptr; c = c->getParentComponent()) part.within = part.within || c->getAlpha() < 1.0f;
    if (std::find (parts.begin(), parts.end(), &part.owner) == parts.end()) parts.emplace_back (&part.owner);
    return ! part.within;
}

void StillImage::paintParts (juce::Graphics& g)
{
    for (auto& part : parts)
    {
        if (part == nullptr || ! owner.isParentOf (part)) continue;
        if (auto* own = dynamic_cast<StillImage*> (part->getCachedComponentImage()); own == nullptr || own->within) continue;
        auto area = owner.getLocalArea (part, part->getLocalBounds());
        const auto place = area.getPosition();
        bool there = true;
        for (juce::Component* c = part; c != &owner; c = c->getParentComponent())
        {
            there = there && c->isVisible();
            area = area.getIntersection (owner.getLocalArea (c, c->getLocalBounds()));
        }
        if (! there || area.isEmpty() || ! g.clipRegionIntersects (area)) continue;
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area);
        g.setOrigin (place);
        part->getCachedComponentImage()->paint (g);
    }
}

bool StillImage::invalidate (const juce::Rectangle<int>& area)
{
    if (moved != nullptr && ! moved->within && ! live) return true;
    valid.subtract (onPixels (area));
    changed = true;
    return true;
}

void StillImage::paint (juce::Graphics& g)
{
    if (paintWithoutPictures) { owner.paintEntireComponent (g, false); return; }
    if (live && taking != nullptr && taking->leaveOut (*this)) return;
    const float wanted = juce::jmax (0.1f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto where = pixelPhase (owner, wanted);
    if (std::abs (wanted - scale) > 0.001f || where.getDistanceFrom (phase) > 0.01f)
    {
        scale = wanted;
        phase = where;
        valid.clear();
        changed = true;
    }
    const auto all = onPixels (owner.getLocalBounds());
    if (image.isValid() && image.getBounds() != all) { image = {}; changed = true; }
    if (changed) same = 0;
    if (changed || (live && ++same < paintsBeforePicture) || (! live && owner.getAlpha() < 1.0f))      // (half transparent: with its parts, in one layer)
    {
        changed = false;
        owner.paintEntireComponent (g, false);
        return;
    }
    if (all.isEmpty()) return;
    if (image.isNull())
    {
        image = juce::Image (juce::Image::ARGB, all.getWidth(), all.getHeight(), true, *g.getInternalContext().getPreferredImageTypeForTemporaryImages());
        image.setBackupEnabled (false);
        valid.clear();
    }
    // the graphics device that held the image has gone (Windows)
    if (auto data = image.getPixelData())
        if (auto* backup = data->getBackupExtensions(); backup != nullptr && backup->needsBackup() && ! backup->canBackup()) valid.clear();
    if (! valid.containsRectangle (all))
    {
        juce::Graphics into (image);
        auto& context = into.getInternalContext();
        for (const auto& r : valid) context.excludeClipRectangle (r);
        context.setFill (juce::Colours::transparentBlack);
        context.fillRect (all, true);
        context.setFill (juce::Colours::black);
        into.addTransform (juce::AffineTransform::scale (scale).translated (phase));
        {
            const juce::ScopedValueSetter<StillImage*> mine (taking, live ? taking : this);
            owner.paintEntireComponent (into, true);
        }
        valid = all;
        std::erase_if (parts, [] (const auto& part) { return part == nullptr; });
    }
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.setColour (juce::Colours::black.withAlpha (owner.getAlpha()));
        g.addTransform (juce::AffineTransform::translation (st::paint::pastThePixel - phase.x, st::paint::pastThePixel - phase.y).scaled (1.0f / scale));
        g.drawImageAt (image, 0, 0);
    }
    paintParts (g);
}

} // namespace stag
