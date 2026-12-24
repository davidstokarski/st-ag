#include "Strip.h"
#include "../Guitar.h"

namespace stag
{

namespace
{
    constexpr int kMarksPerRow = 5;
    const char* shortName (ModuleId m)
    {
        static const char* const all[] = { "DN", "SQ", "BD", "EQ", "CP", "ST", "WD", "CH", "DL", "RV" };
        return m < ModuleId::count ? all[(size_t) m] : "";
    }
    /** The head of the guitar and its six pegs, in body lengths from the nut. */
    std::vector<juce::Point<float>> headOutline()
    {
        const float n = guitar::nutX;
        return { { n, -0.046f }, { n + 0.05f, -0.082f }, { n + 0.3f, -0.095f }, { n + 0.335f, -0.06f }, { n + 0.32f, 0.0f }, { n + 0.335f, 0.06f }, { n + 0.3f, 0.095f }, { n + 0.05f, 0.082f }, { n, 0.046f } };
    }
}

StripView::StripView (StAgProcessor& p) : CardView (p), proc (p), look (readLook()) {}

StripView::Look StripView::readLook() const
{
    Look l;
    l.order = proc.getModuleOrder().toNumber();
    l.shape = choice (proc, ids::shape);
    for (int i = 0; i < kNumModules; ++i) l.on[(size_t) i] = isOn (proc, moduleSwitch ((ModuleId) i));
    l.pluggedIn = proc.isPluggedIn();
    return l;
}

bool StripView::advance (double)
{
    const auto now = readLook();
    if (now == look) return false;
    look = now;
    return true;
}

//==============================================================================
float StripView::chainX (juce::Rectangle<float> r) const
{
    return r.getX() + (getMode() == Mode::open ? juce::jmin (164.0f, r.getWidth() * 0.42f + 14.0f) : juce::jmin (134.0f, r.getWidth() * 0.36f + 17.0f));
}

juce::Rectangle<float> StripView::markArea (int place, juce::Rectangle<float> r) const
{
    const bool open = getMode() == Mode::open;
    const float x0 = chainX (r), gap = open ? 4.0f : 3.0f;
    const float width = juce::jmin (open ? 36.0f : 28.0f, (r.getRight() - x0 - (open ? 34.0f : 10.0f)) / (float) kMarksPerRow - gap), height = open ? 22.0f : 17.0f;
    return { x0 + (float) (place % kMarksPerRow) * (width + gap), r.getY() + (open ? 50.0f : 42.0f) + (float) (place / kMarksPerRow) * (height + 5.0f), width, height };
}

/** The guitar as large as `room` allows, turned by `degrees`; the body has the real outline of the shape that is set. */
void StripView::paintGuitar (juce::Graphics& g, juce::Rectangle<float> room, float degrees) const
{
    const auto& t = st::Theme::get();
    const auto shape = (GuitarShape) juce::jlimit (0, (int) GuitarShape::count - 1, look.shape);
    const auto turn = juce::AffineTransform::rotation (juce::degreesToRadians (degrees));
    const auto body = guitar::outline (shape, 1.0f, 30);
    const auto head = headOutline();
    std::vector<juce::Point<float>> pegs;
    for (float x : { 0.09f, 0.17f, 0.25f }) for (float y : { -0.128f, 0.128f }) pegs.push_back ({ guitar::nutX + x, y });

    juce::Rectangle<float> size;
    bool first = true;
    for (const auto* part : { &body, &head, &std::as_const (pegs) })
        for (auto& p : *part)
        {
            const juce::Rectangle<float> at (p.transformedBy (turn), p.transformedBy (turn));
            size = first ? at : juce::Rectangle<float>::leftTopRightBottom (juce::jmin (size.getX(), at.getX()), juce::jmin (size.getY(), at.getY()), juce::jmax (size.getRight(), at.getX()), juce::jmax (size.getBottom(), at.getY()));
            first = false;
        }
    const float u = juce::jmin (room.getWidth() / size.getWidth(), room.getHeight() / size.getHeight());
    const auto place = turn.translated (-size.getCentreX(), -size.getCentreY()).scaled (u).translated (room.getCentreX(), room.getCentreY());
    auto closed = [&] (const std::vector<juce::Point<float>>& points)
    {
        juce::Path p;
        for (size_t i = 0; i < points.size(); ++i) if (i == 0) p.startNewSubPath (points[i]); else p.lineTo (points[i]);
        p.closeSubPath();
        p.applyTransform (place);
        return p;
    };
    auto line = [&] (float x0, float y0, float x1, float y1, float width)
    {
        const auto a = juce::Point<float> (x0, y0).transformedBy (place), b = juce::Point<float> (x1, y1).transformedBy (place);
        juce::Path p;
        p.startNewSubPath (a);
        p.lineTo (b);
        g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    auto dot = [&] (juce::Point<float> at, float radius) { return juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (at.transformedBy (place)); };
    const bool fine = u >= 36.0f;
    const auto ink = t.curve, live = style::liveColour();
    const juce::PathStrokeType edge (fine ? 1.7f : 1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    const auto outline = closed (body);
    g.setColour (t.bg1);
    g.fillPath (outline);
    g.setColour (live.withAlpha (0.2f));
    g.fillPath (outline);
    if (fine)
        for (int i = 0; i < 2; ++i)
        {
            g.setColour (live.withAlpha (0.5f - 0.2f * (float) i));
            g.strokePath (closed (guitar::outline (shape, i == 0 ? 0.86f : 0.72f, 30)), juce::PathStrokeType (1.0f));
        }
    g.setColour (ink);
    g.strokePath (outline, edge);
    const auto hole = dot ({ guitar::holeX, 0.0f }, 0.088f * u);
    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.fillEllipse (hole);
    g.setColour (ink.withAlpha (0.8f));
    g.drawEllipse (hole, 1.0f);

    g.setColour (ink.withAlpha (0.85f));
    for (auto& p : pegs) g.fillEllipse (dot (p, juce::jmax (0.9f, 0.024f * u)));
    const auto top = closed (head), neck = closed ({ { 0.745f, -0.054f }, { guitar::nutX, -0.043f }, { guitar::nutX, 0.043f }, { 0.745f, 0.054f } });
    const auto wood = t.bg1.interpolatedWith (ink, 0.18f);
    g.setColour (wood);
    g.fillPath (top);
    g.fillPath (neck);
    g.setColour (ink);
    g.strokePath (top, juce::PathStrokeType (1.1f, juce::PathStrokeType::curved));
    g.setColour (ink.withAlpha (0.75f));
    g.strokePath (neck, juce::PathStrokeType (0.9f));
    if (fine)
    {
        g.setColour (ink.withAlpha (0.45f));
        for (int f : { 3, 5, 7, 9, 12, 15 }) line (guitar::fretX (f), -0.04f, guitar::fretX (f), 0.04f, 0.8f);
    }
    g.setColour (ink);
    line (guitar::bridgeX, -0.13f, guitar::bridgeX, 0.13f, juce::jmax (1.8f, 0.042f * u));
    g.setColour (ink.withAlpha (0.5f));
    if (fine) for (float y : { -0.026f, 0.0f, 0.026f }) line (guitar::bridgeX, y, guitar::nutX, y, 0.6f);
    else line (guitar::bridgeX, 0.0f, guitar::nutX, 0.0f, 0.6f);
}

void StripView::paintPicture (juce::Graphics& g, juce::Rectangle<float> r, Mode mode)
{
    const auto& t = st::Theme::get();
    if (mode == Mode::small)
    {
        if (r.getHeight() > 80.0f) paintGuitar (g, r.withTrimmedTop (26.0f).reduced (6.0f, 0.0f).withTrimmedBottom (6.0f), -40.0f);
        else paintGuitar (g, r.withTrimmedTop (28.0f).reduced (8.0f, 0.0f).withTrimmedBottom (4.0f), 0.0f);
        return;
    }
    const bool open = mode == Mode::open;
    const float x0 = chainX (r);
    if (open) paintGuitar (g, { r.getX() + 14.0f, r.getY() + 26.0f, x0 - r.getX() - 32.0f, r.getHeight() - 36.0f }, -33.0f);
    else paintGuitar (g, { r.getX() + 10.0f, r.getY() + 26.0f, juce::jmin (112.0f, r.getWidth() * 0.36f), r.getHeight() - 34.0f }, -36.0f);

    const auto order = proc.getModuleOrder();
    int working = 0;
    for (int i = 0; i < kNumModules; ++i)
    {
        const auto m = order.modules[(size_t) i];
        const bool on = look.on[(size_t) m], over = open && activeHandle() == i;
        const auto mark = markArea (i, r);
        const float round = 0.5f * mark.getHeight();
        const auto c = style::controlColour();
        working += on ? 1 : 0;
        g.setColour (on ? c.interpolatedWith (t.bg1, over ? 0.55f : 0.66f) : t.silkWell.withAlpha (0.7f));
        g.fillRoundedRectangle (mark, round);
        g.setColour (on ? c.withAlpha (over ? 0.85f : 0.6f) : juce::Colours::white.withAlpha (over ? 0.3f : 0.13f));
        g.drawRoundedRectangle (mark.reduced (0.5f), round - 0.5f, 1.0f);
        if (mark.getWidth() >= 18.5f)
            st::card::text (g, shortName (m), mark.getCentreX(), mark.getCentreY() + 4.0f, open ? 11.6f : 11.0f, on ? t.text : t.textFaint, juce::Justification::horizontallyCentred);
    }
    const auto words = open ? (activeHandle() >= 0 && activeHandle() < kNumModules ? juce::String (moduleName (order.modules[(size_t) activeHandle()])) : juce::String (working) + " of 10 effects on")
                            : juce::String (look.pluggedIn ? "Plugged In" : "Mic'd Up");
    st::card::text (g, words, x0, r.getBottom() - (open ? 22.0f : 12.0f), 12.0f, t.text);
}

std::vector<st::CardView::Handle> StripView::getHandles (juce::Rectangle<float> r) const
{
    std::vector<Handle> handles;
    const auto order = proc.getModuleOrder();
    for (int i = 0; i < kNumModules; ++i)
    {
        Handle h;
        h.area = markArea (i, r);
        h.name = moduleName (order.modules[(size_t) i]);
        h.press = [this, id = moduleSwitch (order.modules[(size_t) i])] { setParams (proc, proc.param (id).getName (48), { { id, isOn (proc, id) ? 0.0f : 1.0f } }); };
        handles.push_back (std::move (h));
    }
    return handles;
}

st::CardView::Heading StripView::getHeading() const
{
    return { look.pluggedIn ? "Plugged In" : "Mic'd Up", {}, style::controlColour(), [this]
    {
        setParams (proc, "Source", { { ids::source, proc.isPluggedIn() ? 1.0f : 0.0f } });
        const_cast<StripView*> (this)->tick (0.0);
    } };
}

std::vector<st::CardView::KnobSpec> StripView::getKnobs() const
{
    return { proc.isPluggedIn() ? KnobSpec { &proc.param (ids::micsBlend), "Mics" } : KnobSpec { &proc.param (ids::bodyAmount), "Body" }, { &proc.param (ids::noiseAmount), "De-Noise" },
             { &proc.param (ids::manualScale), "EQ" }, { &proc.param (ids::compAmount), "Comp" }, { &proc.param (ids::reverbMix), "Reverb" } };
}

} // namespace stag
