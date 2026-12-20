#include "Strip.h"
#include "TopStrip.h"

namespace stag
{

namespace
{
    constexpr int kChainWidth = 154, kShownKnobs = 5, kMarksPerRow = 5, kMarkWidth = 25, kMarkHeight = 17, kMarkGap = 3;
    const char* shortName (ModuleId m)
    {
        static const char* const all[] = { "DN", "SQ", "BD", "EQ", "CP", "ST", "WD", "CH", "DL", "RV" };
        return m < ModuleId::count ? all[(size_t) m] : "";
    }
}

StripView::StripView (StAgProcessor& p) : proc (p), reader (p.getEngine().comp.history, 1024, 200.0f)
{
    auto make = [&] (const juce::String& id, const char* label)
    {
        auto k = std::make_unique<st::Knob> (proc.param (id), &proc.undoManager, label);
        k->setSize (st::Knob::Size::small);
        k->setColour (style::controlColour());
        addAndMakeVisible (*k);
        knobs.push_back (std::move (k));
    };
    make (ids::micsBlend, "Mics");
    make (ids::noiseAmount, "De-Noise");
    make (ids::manualScale, "EQ");
    make (ids::compAmount, "Comp");
    make (ids::reverbMix, "Reverb");
    make (ids::bodyAmount, "Body");
    look = readLook();
    showKnobs();
    startTimerHz (30);
}

StripView::~StripView() { stopTimer(); }

int StripView::knobWidth (int h) { return juce::jlimit (52, 64, juce::roundToInt ((float) h * 0.38f)); }
int StripView::historyWidth (int h) { return juce::jlimit (90, 200, h); }
int StripView::widthFor (int h) { return kChainWidth + historyWidth (h) + 12 + kShownKnobs * knobWidth (h) + 14; }

StripView::Look StripView::readLook() const
{
    Look l;
    l.order = proc.getModuleOrder().toNumber();
    for (int i = 0; i < kNumModules; ++i) l.on[(size_t) i] = isOn (proc, moduleSwitch ((ModuleId) i));
    l.pluggedIn = proc.isPluggedIn();
    l.bypassed = isOn (proc, ids::bypass);
    return l;
}

void StripView::showKnobs()
{
    knobs[0]->setVisible (look.pluggedIn);
    knobs[5]->setVisible (! look.pluggedIn);
}

juce::Rectangle<int> StripView::getMark (ModuleId m) const
{
    const int place = proc.getModuleOrder().placeOf (m), rows = kNumModules / kMarksPerRow;
    const int left = chainArea.getX() + 8, top = chainArea.getBottom() - 8 - rows * kMarkHeight - (rows - 1) * kMarkGap;
    return { left + (place % kMarksPerRow) * (kMarkWidth + kMarkGap), top + (place / kMarksPerRow) * (kMarkHeight + kMarkGap), kMarkWidth, kMarkHeight };
}

ModuleId StripView::markAt (juce::Point<int> p) const
{
    for (int i = 0; i < kNumModules; ++i) if (getMark ((ModuleId) i).contains (p)) return (ModuleId) i;
    return ModuleId::count;
}

void StripView::resized()
{
    auto r = getLocalBounds();
    chainArea = r.removeFromLeft (kChainWidth);
    powerArea = juce::Rectangle<int> (chainArea.getX() + 5, chainArea.getY() + 5, 20, 20);
    historyArea = r.removeFromLeft (historyWidth (getHeight())).reduced (0, 6);
    r.removeFromLeft (12);
    const int kw = knobWidth (getHeight()), kh = juce::jmin (r.getHeight() - 8, kw + 18);
    auto row = r.withSizeKeepingCentre (kw * kShownKnobs, kh).withX (r.getX());
    for (int i = 0; i < kShownKnobs; ++i) knobs[(size_t) i]->setBounds (row.removeFromLeft (kw));
    knobs[5]->setBounds (knobs[0]->getBounds());
}

void StripView::timerCallback()
{
    reader.update();
    scroll.update (1.0 / 30.0, reader.end(), reader.getFrameRate());
    repaint (historyArea.expanded (2));
    if (const auto now = readLook(); ! (now == look))
    {
        look = now;
        showKnobs();
        repaint();
    }
}

void StripView::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    g.setColour (t.bg1);
    g.fillRect (getLocalBounds());
    const auto clip = g.getClipBounds();
    if (clip.intersects (historyArea)) paintHistory (g);
    if (! clip.intersects (chainArea)) return;

    const auto area = chainArea.toFloat();
    const float there = look.bypassed ? 0.5f : 1.0f;
    g.setGradientFill (juce::ColourGradient (t.displayGlow.withAlpha (0.4f), area.getCentreX(), area.getY() + area.getHeight() * 0.3f, t.displayGlow.withAlpha (0.0f), area.getRight() + 10.0f, area.getBottom(), true));
    g.fillRect (area);
    st::paint::fadedLine (g, { area.getRight() - 4.5f, 6.0f }, { area.getRight() - 4.5f, (float) getHeight() - 6.0f }, juce::Colours::white.withAlpha (0.1f), 0.8f, 0.3f);
    // lit while it works, like every power symbol
    st::icons::draw (g, st::icons::Icon::power, powerArea.toFloat().reduced (3.0f), look.bypassed ? t.textFaint.withAlpha (0.6f) : style::controlColour(), 1.4f);

    // how the guitar comes in; under the pointer the name of an effect
    const float top = (float) powerArea.getY(), room = (float) getMark (proc.getModuleOrder().modules[0]).getY() - 4.0f - top;
    const auto line = juce::Rectangle<float> (area.getX() + 8.0f, top, area.getWidth() - 18.0f, juce::jmax (20.0f, room)).withTrimmedLeft (25.0f);
    const bool names = hover != ModuleId::count;
    const auto words = names ? juce::String (moduleName (hover)) : juce::String (look.pluggedIn ? "Plugged In" : "Mic'd Up");
    const float y = (float) powerArea.getCentreY();
    float x = line.getX();
    if (! names)
    {
        const auto ink = t.silkMark.withMultipliedAlpha (there);
        if (look.pluggedIn) { paintPlug (g, { x, y - 4.0f, 20.2f, 8.0f }, ink); x += 26.0f; }
        else { paintMicSymbol (g, { x, y - 7.2f, 9.6f, 14.4f }, ink); x += 15.0f; }
    }
    g.setFont (st::fonts::semibold (12.4f));
    g.setColour (t.text.withMultipliedAlpha (there));
    g.drawText (words, juce::Rectangle<float> (x, y - 9.0f, area.getRight() - 8.0f - x, 18.0f), juce::Justification::centredLeft, false);

    for (int i = 0; i < kNumModules; ++i)
    {
        const auto m = (ModuleId) i;
        const auto r = getMark (m).toFloat();
        const bool on = look.on[(size_t) i], over = m == hover;
        const float round = r.getHeight() * 0.5f;
        const auto c = style::controlColour();
        g.setColour ((on ? c.interpolatedWith (t.bg1, over ? 0.6f : 0.7f) : juce::Colour (0xff0a090c).withAlpha (0.55f)).withMultipliedAlpha (there));
        g.fillRoundedRectangle (r, round);
        g.setColour ((on ? c.withAlpha (over ? 0.85f : 0.6f) : juce::Colours::white.withAlpha (over ? 0.22f : 0.1f)).withMultipliedAlpha (there));
        g.drawRoundedRectangle (r.reduced (0.4f), round - 0.4f, 0.8f);
        g.setColour ((on ? t.text : t.textFaint).withMultipliedAlpha (there));
        g.setFont (st::fonts::semibold (10.4f));
        g.drawText (shortName (m), r, juce::Justification::centred, false);
    }
}

/** Three seconds of level with threads below it, and what Compress takes away in purple from above. */
void StripView::paintHistory (juce::Graphics& g) const
{
    const auto& t = st::Theme::get();
    const auto h = historyArea.toFloat();
    const float there = look.bypassed ? 0.5f : 1.0f;
    style::paintWell (g, h, 7.6f);
    constexpr float range = 48.0f;
    auto yOf = [&] (float db) { return juce::jmap (juce::jlimit (-range, 0.0f, db), -range, 0.0f, h.getBottom() - 3.0f, h.getY() + 3.0f); };
    const double fpp = 3.0 * reader.getFrameRate() / (double) juce::jmax (1.0f, h.getWidth());
    st::HistoryPaths paths;
    paths.build (reader, scroll.getPosition(), h.getX() - 2.0f, h.getRight(), fpp, yOf,
                 [&] (float gr) { return juce::jmap (juce::jlimit (0.0f, 24.0f, std::abs (gr)), 0.0f, 24.0f, h.getY() + 3.0f, h.getCentreY() + 8.0f); }, h.getBottom(), h.getY());
    const juce::Graphics::ScopedSaveState state (g);
    juce::Path shape;
    shape.addRoundedRectangle (h, 7.6f);
    g.reduceClipRegion (shape);
    const auto level = t.spectrum.withMultipliedAlpha (there), live = style::liveColour().interpolatedWith (juce::Colours::white, 0.12f).withMultipliedAlpha (there);
    auto faded = [&] (juce::Colour c, float alpha)
    {
        juce::ColourGradient f (c.withMultipliedAlpha (0.0f), h.getX(), 0.0f, c.withMultipliedAlpha (alpha), h.getRight(), 0.0f, false);
        f.addColour (0.14, c.withMultipliedAlpha (alpha));
        return f;
    };
    g.setGradientFill (faded (level, 0.12f));
    g.fillPath (paths.outFill);
    for (int i = 1; i <= 3; ++i)
    {
        const float k = 1.0f - 0.25f * (float) i;
        g.setGradientFill (faded (level, 0.34f - 0.08f * (float) i));
        g.strokePath (paths.outLine, juce::PathStrokeType (0.7f), juce::AffineTransform::scale (1.0f, k).translated (0.0f, h.getBottom() * (1.0f - k)));
    }
    g.setGradientFill (faded (level, 0.8f));
    g.strokePath (paths.outLine, juce::PathStrokeType (1.1f, juce::PathStrokeType::curved));
    if (! look.on[(size_t) ModuleId::compress]) return;
    g.setGradientFill (faded (live, 0.22f));
    g.fillPath (paths.grFill);
    g.setGradientFill (faded (live, 1.0f));
    g.strokePath (paths.grLine, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void StripView::mouseMove (const juce::MouseEvent& e)
{
    const auto now = markAt (e.getPosition());
    setMouseCursor (now != ModuleId::count || powerArea.expanded (2).contains (e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    if (now != hover) { hover = now; repaint (chainArea); }
}

void StripView::mouseExit (const juce::MouseEvent&) { if (hover != ModuleId::count) { hover = ModuleId::count; repaint (chainArea); } }

void StripView::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    juce::String id;
    if (powerArea.expanded (2).contains (e.getPosition())) id = ids::bypass;
    else if (const auto m = markAt (e.getPosition()); m != ModuleId::count) id = moduleSwitch (m);
    if (id.isEmpty()) return;
    setParams (proc, proc.param (id).getName (48), { { id, isOn (proc, id) ? 0.0f : 1.0f } });
    look = readLook();
    repaint();
}

} // namespace stag
