#include "EqControls.h"

namespace stag
{

namespace
{
    juce::Colour bright (juce::Colour c, float white) { return c.interpolatedWith (juce::Colours::white, white); }
    juce::Colour purple (float white = 0.18f) { return bright (style::liveColour(), white); }

    /** Signed, with one decimal, and plain zero: "+3.4", "−5.0", "0.0". */
    juce::String signedValue (float v)
    {
        const auto digits = juce::String (std::abs (v), 1);
        if (! digits.containsAnyOf ("123456789")) return digits;
        return (v < 0.0f ? juce::String::charToString ((juce::juce_wchar) 0x2212) : juce::String ("+")) + digits;
    }

    /** A value with its unit in grey behind it, centred. */
    void drawCentred (juce::Graphics& g, const juce::String& text, juce::Point<float> c, float height, juce::Colour colour, float widest)
    {
        const int gap = text.indexOfChar (' ');
        const auto number = gap < 0 ? text : text.substring (0, gap), unit = gap < 0 ? juce::String() : text.substring (gap + 1);
        auto big = st::fonts::semibold (height), small = st::fonts::medium (height * 0.84f);
        const float space = unit.isEmpty() ? 0.0f : height * 0.27f;
        float w = st::fonts::stringWidth (big, number), u = unit.isEmpty() ? 0.0f : st::fonts::stringWidth (small, unit);
        if (w + u + space > widest)
        {
            const float k = widest / (w + u + space);
            big = st::fonts::semibold (height * k);
            small = st::fonts::medium (height * 0.84f * k);
            w *= k;
            u *= k;
        }
        const float x = c.x - 0.5f * (w + u + space);
        g.setFont (big);
        g.setColour (colour);
        g.drawText (number, juce::Rectangle<float> (x, c.y - 10.0f, w + 2.0f, 20.0f), juce::Justification::centredLeft, false);
        if (unit.isEmpty()) return;
        g.setFont (small);
        g.setColour (st::Theme::get().textFaint.withMultipliedAlpha (colour.getFloatAlpha()));
        g.drawText (unit, juce::Rectangle<float> (x + w + space, c.y - 10.0f, u + 2.0f, 20.0f), juce::Justification::centredLeft, false);
    }
}

void paintEqField (juce::Graphics& g, juce::Rectangle<float> r, bool active, float radius)
{
    g.setColour (juce::Colour (0xff0a090c).withAlpha (0.55f));
    g.fillRoundedRectangle (r, radius);
    g.setColour (juce::Colours::white.withAlpha (active ? 0.16f : 0.07f));
    g.drawRoundedRectangle (r.reduced (0.35f), radius - 0.35f, 0.7f);
}

//==============================================================================
namespace
{
    // the bar lies at (0.1, 0.6) in its component
    constexpr float barX = 0.1f, barY = 0.6f, barW = 133.9f, barH = 20.9f;
    const juce::Rectangle<float> pills[] = { { 2.0f, 2.75f, 62.2f, 16.9f }, { 69.4f, 2.75f, 62.2f, 16.9f } };
    constexpr float lightX[] = { 9.9f, 77.1f }, wordX[] = { 21.5f, 87.1f };
}

EqTabs::EqTabs (StAgProcessor& p, ViewState& v) : proc (p), view (v)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    read();
    tab.snap (view.profileTab() ? 0.0f : 1.0f);
    profileLit.snap (analyzed && profileOn ? 1.0f : 0.0f);
    manualLit.snap (manualOn ? 1.0f : 0.0f);
}

void EqTabs::read()
{
    analyzed = proc.getEngine().eq.profile.hasMeasured();
    profileOn = isOn (proc, ids::profileOn);
    manualOn = isOn (proc, ids::manualOn);
}

void EqTabs::tick (double dt)
{
    read();
    tab.setTarget (view.profileTab() ? 0.0f : 1.0f);
    profileLit.setTarget (analyzed && profileOn ? 1.0f : 0.0f);
    manualLit.setTarget (manualOn ? 1.0f : 0.0f);
    bool moves = tab.tick (dt, 18.0f);
    moves = profileLit.tick (dt, 18.0f) || moves;
    moves = manualLit.tick (dt, 18.0f) || moves;
    if (moves) repaint();
}

juce::Rectangle<float> EqTabs::areaOf (Part p)
{
    switch (p)
    {
        case Part::profileLight: return { 0.0f, 0.0f, 19.0f, 22.0f };
        case Part::profile:      return { 19.0f, 0.0f, 48.0f, 22.0f };
        case Part::manualLight:  return { 67.0f, 0.0f, 18.5f, 22.0f };
        case Part::manual:       return { 85.5f, 0.0f, 48.5f, 22.0f };
        case Part::none: break;
    }
    return {};
}

EqTabs::Part EqTabs::partAt (juce::Point<float> p)
{
    for (auto part : { Part::profileLight, Part::profile, Part::manualLight, Part::manual }) if (areaOf (part).contains (p)) return part;
    return Part::none;
}

juce::String EqTabs::getTooltip()
{
    switch (over)
    {
        case Part::profileLight:
            return ! analyzed ? "The profile does nothing yet: analyze your guitar first"
                 : profileOn ? "The profile EQ is on. Click to switch it off, Manual stays as it is" : "The profile EQ is off. Click to switch it on";
        case Part::manualLight: return manualOn ? "The manual EQ is on. Click to switch it off, Profile stays as it is" : "The manual EQ is off. Click to switch it on";
        case Part::profile:     return "Shows the profile: an EQ worked out from the sound of your guitar. It lies underneath the manual bands, both are heard";
        case Part::manual:      return "Shows the manual bands. They lie on top of the profile, both are heard";
        case Part::none: break;
    }
    return {};
}

void EqTabs::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto bar = juce::Rectangle<float> (barX, barY, barW, barH);
    g.setColour (juce::Colour (0xff0a090c).withAlpha (0.62f));
    g.fillRoundedRectangle (bar, barH * 0.5f);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawRoundedRectangle (bar.reduced (0.35f), barH * 0.5f - 0.35f, 0.7f);

    const float at = smoothstep (tab.current);
    const auto pill = pills[0].withX (pills[0].getX() + (pills[1].getX() - pills[0].getX()) * at);
    g.setColour (style::liveColour().withAlpha (0.33f));
    g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
    g.setColour (style::liveColour().withAlpha (0.62f));
    g.drawRoundedRectangle (pill.reduced (0.4f), pill.getHeight() * 0.5f - 0.4f, 0.8f);

    const float y = bar.getCentreY();
    for (int i = 0; i < 2; ++i)
    {
        const bool overLight = over == (i == 0 ? Part::profileLight : Part::manualLight), overWord = over == (i == 0 ? Part::profile : Part::manual);
        const float on = i == 0 ? profileLit.current : manualLit.current, shown = i == 0 ? 1.0f - at : at;
        const auto ink = i == 0 ? purple() : bright (style::controlColour(), 0.2f);
        auto circle = [&] (float r) { return juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre ({ lightX[i], y }); };
        if (overLight) { g.setColour (ink.withAlpha (0.2f)); g.fillEllipse (circle (6.2f)); }
        if (on < 0.99f) { g.setColour (t.textFaint.withAlpha ((overLight ? 1.0f : 0.8f) * (1.0f - on))); g.drawEllipse (circle (2.2f), 1.0f); }
        if (on > 0.01f) { g.setColour (ink.withAlpha (on)); g.fillEllipse (circle (2.0f + 0.35f * on)); }
        g.setFont (st::fonts::semibold (11.5f));
        g.setColour (t.textDim.interpolatedWith (t.text, juce::jmax (shown, overWord ? 0.8f : 0.0f)));
        g.drawText (i == 0 ? "Profile" : "Manual", juce::Rectangle<float> (wordX[i], bar.getY(), 46.0f, bar.getHeight()), juce::Justification::centredLeft, false);
    }
}

void EqTabs::mouseMove (const juce::MouseEvent& e)
{
    const auto p = partAt (e.position);
    if (p != over) { over = p; repaint(); }
}

void EqTabs::mouseExit (const juce::MouseEvent&) { over = Part::none; repaint(); }

void EqTabs::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    read();
    switch (partAt (e.position))
    {
        case Part::profileLight:
            if (! analyzed) view.setProfileTab (true);                 // where the analysis starts
            else setParams (proc, profileOn ? "Profile EQ off" : "Profile EQ on", { { ids::profileOn, profileOn ? 0.0f : 1.0f } });
            break;
        case Part::manualLight: setParams (proc, manualOn ? "Manual EQ off" : "Manual EQ on", { { ids::manualOn, manualOn ? 0.0f : 1.0f } }); break;
        case Part::profile: view.setProfileTab (true); break;
        case Part::manual:  view.setProfileTab (false); break;
        case Part::none: break;
    }
    repaint();
}

//==============================================================================
EqStepper::EqStepper (StAgProcessor& p, ViewState& v) : proc (p), view (v)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip ("Steps through the bands from low to high");
    tick();
}

void EqStepper::tick()
{
    const int b = view.band(), n = eqbands::count (proc);
    if (b == band && n == count) return;
    band = b;
    count = n;
    repaint();
}

void EqStepper::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const float y = 11.2f, mid = (float) getWidth() * 0.5f;
    for (int side : { -1, 1 })
    {
        const bool possible = count > (band >= 0 ? 1 : 0);
        juce::Path p;
        const float x = mid + 12.6f * (float) side;
        p.startNewSubPath (x - 1.9f * (float) side, y - 3.7f);
        p.lineTo (x + 1.9f * (float) side, y);
        p.lineTo (x - 1.9f * (float) side, y + 3.7f);
        g.setColour (! possible ? t.textFaint.withAlpha (0.35f) : over == side ? juce::Colours::white : t.text.withAlpha (0.85f));
        g.strokePath (p, juce::PathStrokeType (1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setFont (st::fonts::semibold (12.8f));
    g.setColour (band >= 0 ? t.text : t.textFaint);
    g.drawText (band >= 0 ? juce::String (band + 1) : juce::String::charToString ((juce::juce_wchar) 0x2013), juce::Rectangle<float> (16.0f, 20.0f).withCentre ({ mid, y }), juce::Justification::centred, false);
}

void EqStepper::mouseMove (const juce::MouseEvent& e)
{
    const int side = e.position.x < (float) getWidth() * 0.5f ? -1 : 1;
    if (side != over) { over = side; repaint(); }
}

void EqStepper::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) step (e.position.x < (float) getWidth() * 0.5f ? -1 : 1);
}

void EqStepper::step (int by)
{
    const auto bands = eqbands::inOrder (proc);
    if (bands.isEmpty()) return;
    const int now = bands.indexOf (view.band()), n = bands.size();
    view.setBand (bands[now < 0 ? (by > 0 ? 0 : n - 1) : (now + by + n) % n]);
    tick();
}

//==============================================================================
void EqNumber::paint (juce::Graphics& g)
{
    if (isTyping()) return;
    const bool active = isMouseOver() || isDragging();
    g.setFont (st::fonts::semibold (12.2f));
    g.setColour (active ? bright (colour, 0.5f) : colour);
    g.drawText (valueText(), getLocalBounds().toFloat().withTrimmedLeft (4.6f), juce::Justification::centredLeft, false);
}

//==============================================================================
namespace
{
    // the well lies at (0.9, 0.4) in its component, 20 Hz and 20 kHz at its ends
    constexpr float rulerLeft = 0.1f, rulerWidth = 352.1f;
    const juce::Rectangle<float> rulerWell { 0.9f, 0.4f, 350.7f, 30.7f };
    constexpr float rulerMiddle = 8.8f;
}

EqScale::EqScale (StAgProcessor& p, int band)
    : ParameterControl (p.param (ids::band (band, "freq")), &p.undoManager), qParam (p.param (ids::band (band, "q"))),
      qAttachment (qParam, [this] (float v) { q = v; repaint(); }, &p.undoManager)
{
    qAttachment.sendInitialUpdate();
    setTooltip (" ");
}

juce::String EqScale::getTooltip()
{
    if (drag != Zone::none) return {};
    return over == Zone::low || over == Zone::high ? "Q: drag a grip to make the band narrower or wider. Double-click types it"
                                                   : "Frequency of the band: drag it along, wheel nudges, double-click types it";
}

float EqScale::xForHz (float hz) const noexcept { return rulerLeft + rulerWidth * std::log (hz / 20.0f) / std::log (1000.0f); }

float EqScale::gripX (int side) const noexcept
{
    const float x = xForHz (param.convertFrom0to1 (normValue));
    const float half = 2.0f + juce::jmax (4.8f, st::FrequencyScale::halfWidthOctaves (q) * rulerWidth / std::log2 (1000.0f));      // never on top of each other
    return juce::jlimit (rulerWell.getX() + 4.6f, rulerWell.getRight() - 4.6f, x + (float) side * half);
}

EqScale::Zone EqScale::zoneAt (juce::Point<float> p) const
{
    if (! rulerWell.contains (p)) return Zone::none;
    if (qShown && p.y < 20.0f)
    {
        const float low = std::abs (p.x - gripX (-1)), high = std::abs (p.x - gripX (1));
        if (juce::jmin (low, high) < 5.6f) return low < high ? Zone::low : Zone::high;
    }
    return Zone::ruler;
}

void EqScale::drawRuler (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    style::paintWell (g, rulerWell, 7.4f);
    for (int decade : { 10, 100, 1000, 10000 })
        for (int k = 1; k < 10; ++k)
        {
            const int f = decade * k;
            if (f < 30 || f > 10000) continue;
            const bool named = k == 1 || k == 2 || k == 5;
            const float x = xForHz ((float) f);
            g.setColour (t.textDim.withAlpha (named ? 0.9f : 0.36f));
            g.fillRect (juce::Rectangle<float> (x - 0.55f, 3.0f, 1.1f, named ? 9.2f : 5.6f));
            if (! named) continue;
            g.setFont (st::fonts::semibold (10.4f));
            g.setColour (t.textDim);
            g.drawText (f < 1000 ? juce::String (f) : juce::String (f / 1000) + "k", juce::Rectangle<float> (34.0f, 12.0f).withCentre ({ x, 23.6f }), juce::Justification::centred, false);
        }
}

void EqScale::paint (juce::Graphics& g)
{
    // the ruler itself never changes: one picture per scale
    const float scale = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (ruler.isNull() || std::abs (scale - rulerScale) > 0.001f)
    {
        rulerScale = scale;
        ruler = juce::Image (juce::Image::ARGB, juce::roundToInt ((float) getWidth() * scale), juce::roundToInt ((float) getHeight() * scale), true);
        juce::Graphics into (ruler);
        into.addTransform (juce::AffineTransform::scale (scale));
        drawRuler (into);
    }
    g.setOpacity (1.0f);
    g.drawImageTransformed (ruler, juce::AffineTransform::scale (1.0f / scale));

    const float x = xForHz (param.convertFrom0to1 (normValue));
    const auto ink = purple (0.3f);
    if (qShown)
    {
        const float lo = gripX (-1), hi = gripX (1);
        juce::Graphics::ScopedSaveState state (g);
        juce::Path well;
        well.addRoundedRectangle (rulerWell, 7.4f);
        g.reduceClipRegion (well);
        g.setColour (style::liveColour().withAlpha (over == Zone::ruler || drag == Zone::ruler ? 0.42f : 0.35f));
        g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (lo, rulerWell.getY(), hi, 17.4f), 2.0f);
    }
    g.setColour (ink);
    g.fillRoundedRectangle (juce::Rectangle<float> (2.1f, 14.6f).withCentre ({ x, rulerMiddle - 0.2f }), 1.05f);
    if (valueEntry.isOpen() || ! qShown) return;
    for (int side : { -1, 1 })
    {
        const bool lit = over == (side < 0 ? Zone::low : Zone::high) || drag == (side < 0 ? Zone::low : Zone::high);
        const auto grip = juce::Rectangle<float> (7.4f, 15.0f).withCentre ({ gripX (side), rulerMiddle });
        g.setColour (st::Theme::get().bg0.interpolatedWith (style::liveColour(), lit ? 0.35f : 0.12f));
        g.fillRoundedRectangle (grip, 3.7f);
        g.setColour (bright (ink, lit ? 0.6f : 0.25f));
        g.drawRoundedRectangle (grip.reduced (0.55f), 3.15f, 1.1f);
        g.fillRoundedRectangle (juce::Rectangle<float> (1.0f, 5.6f).withCentre (grip.getCentre()), 0.5f);
    }
}

void EqScale::endDrag()
{
    const auto was = std::exchange (drag, Zone::none);
    if (was == Zone::ruler) endEdit();
    else if (was != Zone::none) st::gesture::end (qParam, qAttachment, undo);
}

void EqScale::mouseMove (const juce::MouseEvent& e)
{
    const auto z = zoneAt (e.position);
    if (z == over || wheelTurn.isResting (e)) return;
    over = z;
    setMouseCursor (z == Zone::none ? juce::MouseCursor::NormalCursor : z == Zone::ruler ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::LeftRightResizeCursor);
    repaint();
}

void EqScale::mouseDown (const juce::MouseEvent& e)
{
    const auto z = zoneAt (e.position);
    wheelOver = Zone::none;
    if (z == Zone::none) return;
    if (e.mods.isPopupMenu())
    {
        if (z == Zone::ruler) showContextMenu ({});
        else showContextMenuFor (qParam, {}, {}, [this] { qAttachment.setValueAsCompleteGesture (qParam.convertFrom0to1 (qParam.getDefaultValue())); });
        return;
    }
    if (e.mods.isAltDown() || e.mods.isCommandDown())
    {
        if (z == Zone::ruler) resetToDefault();
        else qAttachment.setValueAsCompleteGesture (qParam.convertFrom0to1 (qParam.getDefaultValue()));
        return;
    }
    drag = z;
    exactQ = q;
    if (z == Zone::ruler) beginEdit();
    else
    {
        st::WheelTurn::endAny();
        st::ValueEntry::closeAny (this);
        st::gesture::begin (qAttachment, undo);
    }
    hand.begin (*this, e, normValue, rulerWidth, st::ValueDrag::Axis::horizontal, false);       // the band stays under the pointer
    repaint();
}

void EqScale::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Zone::none) return;
    const float to = hand.move (e), dx = hand.getLastStep() * rulerWidth;
    if (drag == Zone::ruler) { setNormalisedDuringEdit (to); return; }
    // the grip stays under the mouse; very narrow bands move a little slower, so that they stay easy to set
    const float half = st::FrequencyScale::halfWidthOctaves (exactQ), wide = half * rulerWidth / std::log2 (1000.0f);
    const float outward = drag == Zone::low ? -dx : dx;
    exactQ = qParam.getNormalisableRange().getRange().clipValue (st::FrequencyScale::qForHalfWidth (half * std::exp (outward / juce::jmax (14.0f, wide))));
    qAttachment.setValueAsPartOfGesture (exactQ);
}

void EqScale::mouseUp (const juce::MouseEvent& e)
{
    endDrag();
    repaint();
    hand.end (e);
}

void EqScale::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isAnyModifierKeyDown()) return;
    const auto z = zoneAt (e.position);
    endDrag();
    const auto area = juce::Rectangle<int> (76, 20).withCentre ({ juce::jlimit (42, getWidth() - 42, juce::roundToInt (xForHz (param.convertFrom0to1 (normValue)))), 15 });
    if (z == Zone::ruler) openValueEntry (area);
    else if (z != Zone::none)
        valueEntry.open (*this, area, "Q " + juce::String (q, 2), [this] (const juce::String& text)
        {
            if (const float v = st::params::plainNumbers (text).retainCharacters (".0123456789").getFloatValue(); v > 0.0f) qAttachment.setValueAsCompleteGesture (qParam.getNormalisableRange().getRange().clipValue (v));
        });
    repaint();
}

void EqScale::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! wheelTurn.goesOn (e) || wheelOver == Zone::none) wheelOver = zoneAt (e.position);
    if (wheelOver != Zone::none && drag == Zone::none) turnWheel (wheelOver == Zone::ruler ? param : qParam, e, w);
}

//==============================================================================
EqDial::EqDial (StAgProcessor& p, const juce::String& id, const juce::String& name, const juce::String& tooltip, float r)
    : st::Knob (p.param (id), &p.undoManager, name), radius (r)
{
    setSize (Size::mini);                                // no caption of its own: the panel writes it
    setLook (Look::glass);
    setColour (style::liveColour());
    setTooltip (tooltip);
}

juce::Rectangle<int> EqDial::entryArea() const
{
    const int w = juce::jmin (getWidth(), 54);
    return juce::Rectangle<int> (w, 18).withCentre (getLocalBounds().getCentre());
}

void EqDial::arc (juce::Graphics& g, float r, float from, float to, float width)
{
    const auto c = getDialBounds().getCentre();
    juce::Path p;
    p.addCentredArc (c.x, c.y, r, r, 0.0f, juce::jmin (from, to), juce::jmax (from, to), true);
    g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void EqDial::paintFace (juce::Graphics& g, float r, bool hot)
{
    const auto box = juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (getDialBounds().getCentre());
    juce::Path face;
    face.addEllipse (box);
    style::fillFace (g, face, box, hot ? 0.05f : 0.0f);
    g.setColour (st::Theme::get().silkOutline.brighter (hot ? 0.3f : 0.0f));
    arc (g, r, -end, end, 1.0f);
}

void EqDial::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const bool hot = isShowingValue();
    const auto c = getDialBounds().getCentre();
    paintFace (g, radius, hot);
    const float at = radius - 4.3f, angle = end * (2.0f * normValue - 1.0f);
    g.setColour (purple (hot ? 0.3f : 0.1f).withMultipliedAlpha (shade));
    if (normValue < 0.004f) g.fillEllipse (juce::Rectangle<float> (2.6f, 2.6f).withCentre (c.getPointOnCircumference (at, -end)));
    else arc (g, at, -end, angle, 2.1f);
    if (valueEntry.isOpen()) return;
    const float plain = param.convertFrom0to1 (normValue);
    drawCentred (g, text ? text (plain) : param.getCurrentValueAsText(), c, textHeight, t.text.withMultipliedAlpha (0.25f + 0.75f * shade), 2.0f * (at - 3.2f));
}

void EqDial::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) { st::Knob::mouseDown (e); return; }
    showContextMenu ([this] (juce::PopupMenu& m)
    {
        m.addItem ("Enter value...", [safe = juce::Component::SafePointer<EqDial> (this)] { if (safe != nullptr) safe->openValueEntry (safe->entryArea()); });
    });
}

void EqDial::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isAnyModifierKeyDown()) openValueEntry (entryArea());
}

//==============================================================================
namespace
{
    constexpr float gainOuter = 35.0f, gainRing = 29.5f, gainFace = 23.6f;
}

EqGainDial::EqGainDial (StAgProcessor& p, int b)
    : EqDial (p, ids::band (b, "gain"), "Gain", "", gainFace), proc (p), band (b), range (p.param (ids::band (b, "dyn_range")))
{
    setRecessed (true);
    setBipolar (true);
    setRimParameter (&range, "Range", false);
    setRimStyle (RimStyle::range);
    setTooltip (" ");
    StillImage::keepLive (*this);
}

/** Small gains open up, so that a few dB are easy to see; the range of the dial stays +-24 dB. */
float EqGainDial::angleOf (float db, float bend) noexcept { return (db < 0.0f ? -end : end) * std::pow (juce::jmin (1.0f, std::abs (db) / 24.0f), bend); }

bool EqGainDial::onRing (juce::Point<float> p) const
{
    const float R = getDialBounds().getWidth() * 0.5f, outer = R - juce::jmax (2.0f, 0.07f * R) - 1.5f;       // where st::Knob splits the two
    return p.getDistanceFrom (getDialBounds().getCentre()) >= outer * 0.74f - 1.0f;
}

juce::String EqGainDial::getTooltip()
{
    const juce::String cmd (st::platform::kCmdKey);
    if (isRimActive()) return "Dynamic range: how far the level of the guitar moves this band. Drag the ring (Shift = fine): down = quieter when loud, up = louder when loud. " + cmd + "-click clears it";
    return "Gain of the band. Drag (Shift = fine), double-click types it, " + cmd + "-click resets it. The ring around it makes the band dynamic";
}

void EqGainDial::tick (float dynamicDb)
{
    if (std::abs (dynamicDb - moved) < 0.03f) return;
    moved = dynamicDb;
    StillImage::repaintLive (*this);
}

void EqGainDial::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto c = getDialBounds().getCentre();
    const bool hot = isShowingValue(), ringHot = isRimActive(), faceHot = hot && ! ringHot;
    auto circle = [c] (float r) { return juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (c); };

    // the well the ring lies in
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0a090c).withAlpha (0.5f), c.x, c.y, juce::Colour (0xff0a090c).withAlpha (0.3f), c.x, c.y + gainOuter, true));
    g.fillEllipse (circle (gainOuter));
    g.setColour (juce::Colours::white.withAlpha (ringHot ? 0.13f : 0.075f));
    g.drawEllipse (circle (gainOuter - 0.3f), 0.7f);
    g.setColour (juce::Colours::white.withAlpha (ringHot ? 0.125f : 0.085f));
    arc (g, gainRing, -end, end, 5.2f);

    const float gain = param.convertFrom0to1 (normValue), far = range.convertFrom0to1 (range.getValue());
    const float from = angleOf (gain), to = juce::jlimit (-end, end, angleOf (juce::jlimit (-24.0f, 24.0f, gain + far)));
    const bool moves = std::abs (far) > 0.05f;
    if (moves)
    {
        juce::Path span;
        span.addCentredArc (c.x, c.y, gainRing, gainRing, 0.0f, juce::jmin (from, to), juce::jmax (from, to), true);
        g.setColour (style::liveColour().withAlpha (ringHot ? 0.75f : 0.6f));
        g.strokePath (span, juce::PathStrokeType (5.2f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        if (std::abs (moved) > 0.04f)
        {
            g.setColour (purple (0.32f));
            arc (g, gainRing - 0.3f, from, juce::jlimit (-end, end, angleOf (juce::jlimit (-24.0f, 24.0f, gain + moved))), 2.6f);
        }
        g.setColour (t.text);
        for (float a : { from, to }) g.drawLine (juce::Line<float> (c.getPointOnCircumference (gainRing - 3.5f, a), c.getPointOnCircumference (gainRing + 3.5f, a)), 1.35f);
    }

    paintFace (g, gainFace, faceHot);
    g.setColour (bright (style::controlColour(), faceHot ? 0.5f : 0.1f));
    const float at = gainFace - 4.9f;
    if (std::abs (gain) < 0.05f) g.fillRoundedRectangle (juce::Rectangle<float> (1.9f, 5.0f).withCentre ({ c.x, c.y - at }), 0.95f);
    else arc (g, at, 0.0f, angleOf (gain, 0.53f), 2.3f);

    if (valueEntry.isOpen()) return;
    drawCentred (g, signedValue (gain), moves || ringHot ? c.translated (0.0f, -2.0f) : c.translated (0.0f, 0.6f), 13.1f, t.text, 32.0f);
    if (! moves && ! ringHot) return;
    g.setFont (st::fonts::semibold (10.9f));
    g.setColour (purple (ringHot ? 0.45f : 0.2f));
    g.drawText (signedValue (far), juce::Rectangle<float> (36.0f, 12.0f).withCentre (c.translated (0.0f, 9.6f)), juce::Justification::centred, false);
}

void EqGainDial::setRange (float plain)
{
    range.beginChangeGesture();
    range.setValueNotifyingHost (range.convertTo0to1 (range.getNormalisableRange().getRange().clipValue (plain)));
    range.endChangeGesture();
    repaint();
}

void EqGainDial::typeRange()
{
    valueEntry.open (*this, entryArea(), signedValue (range.convertFrom0to1 (range.getValue())).replaceCharacter ((juce::juce_wchar) 0x2212, '-') + " dB", [this] (const juce::String& text)
    {
        if (undo != nullptr) undo->beginNewTransaction ("Dynamic range");
        turnRange ([&] { setRange (st::params::parseDb (text.replaceCharacter ((juce::juce_wchar) 0x2212, '-'))); });
    });
    repaint();
}

void EqGainDial::mouseDown (const juce::MouseEvent& e)
{
    if (! onRing (e.position)) { EqDial::mouseDown (e); return; }
    if (e.mods.isPopupMenu())
    {
        showContextMenuFor (range, [this] (juce::PopupMenu& m)
        {
            m.addItem ("Enter value...", [safe = juce::Component::SafePointer<EqGainDial> (this)] { if (safe != nullptr) safe->typeRange(); });
        }, {}, [this] { if (undo != nullptr) undo->beginNewTransaction ("Clear dynamics"); setRange (0.0f); });
        return;
    }
    if (e.mods.isCommandDown() || e.mods.isAltDown())
    {
        if (undo != nullptr) undo->beginNewTransaction ("Clear dynamics");
        setRange (0.0f);
        return;
    }
    st::Knob::mouseDown (e);
}

void EqGainDial::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isAnyModifierKeyDown()) return;
    if (onRing (e.position)) typeRange();
    else EqDial::mouseDoubleClick (e);
}

//==============================================================================
EqSlopeDial::EqSlopeDial (StAgProcessor& p, int band)
    : EqDial (p, ids::band (band, "slope"), "Slope", "How steep the filter is. Drag or use the wheel", gainFace) {}

void EqSlopeDial::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto c = getDialBounds().getCentre();
    const bool hot = isShowingValue();
    const int index = juce::roundToInt (param.convertFrom0to1 (normValue)), most = slopeNames.size() - 1;
    auto circle = [c] (float r) { return juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (c); };
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0a090c).withAlpha (0.5f), c.x, c.y, juce::Colour (0xff0a090c).withAlpha (0.3f), c.x, c.y + gainOuter, true));
    g.fillEllipse (circle (gainOuter));
    g.setColour (juce::Colours::white.withAlpha (0.075f));
    g.drawEllipse (circle (gainOuter - 0.3f), 0.7f);
    // the steps on the ring, lit up to the one that is set
    auto angle = [most] (int i) { return end * (2.0f * (float) i / (float) most - 1.0f); };
    g.setColour (juce::Colours::white.withAlpha (0.085f));
    arc (g, gainRing, -end, end, 5.2f);
    const auto warm = bright (style::controlColour(), hot ? 0.4f : 0.1f);
    g.setColour (warm.withAlpha (0.55f));
    if (index > 0) arc (g, gainRing, -end, angle (index), 2.4f);
    for (int i = 0; i <= most; ++i)
    {
        g.setColour (i == index ? warm : i < index ? warm.withAlpha (0.8f) : juce::Colours::white.withAlpha (0.24f));
        const float r = i == index ? 2.2f : 1.3f;
        g.fillEllipse (juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (c.getPointOnCircumference (gainRing, angle (i))));
    }
    paintFace (g, gainFace, hot);
    if (valueEntry.isOpen()) return;
    drawCentred (g, slopeNames[index].upToFirstOccurrenceOf (" ", false, false), c.translated (0.0f, -2.0f), 12.7f, t.text, 31.0f);
    g.setFont (st::fonts::medium (9.2f));
    g.setColour (t.textFaint);
    g.drawText ("dB/oct", juce::Rectangle<float> (40.0f, 12.0f).withCentre (c.translated (0.0f, 8.6f)), juce::Justification::centred, false);
}

//==============================================================================
EqThreshold::EqThreshold (StAgProcessor& p, int b) : ParameterControl (p.param (ids::band (b, "dyn_thresh")), &p.undoManager), proc (p), band (b)
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setTooltip ("Threshold: above it the dynamics of the band set in. Drag it or use the wheel (Shift = fine), double-click types it, " + juce::String (st::platform::kCmdKey) + "-click or A lets it find its own level");
    automatic = isOn (proc, ids::band (band, "dyn_auto"));
    shown = param.convertFrom0to1 (normValue);
    StillImage::keepLive (*this);
}

void EqThreshold::tick (float levelDb, float thresholdDb, double dt)
{
    level = juce::jmax (levelDb, level - 45.0f * (float) dt, -100.0f);
    const bool was = automatic;
    automatic = isOn (proc, ids::band (band, "dyn_auto"));
    const float wanted = automatic ? juce::jlimit (-80.0f, 0.0f, thresholdDb) : param.convertFrom0to1 (normValue);
    wheelLeft = juce::jmax (0.0, wheelLeft - dt);
    shown += gestureActive ? wanted - shown : (wanted - shown) * (1.0f - std::exp (-16.0f * (float) dt));
    // against what is on the screen, not against the last frame: many small steps add up
    if (was == automatic && std::abs (yFor (level) - drawnLevel) < 0.01f && std::abs (yFor (shown) - drawnMark) < 0.01f) return;
    drawnLevel = yFor (level);
    drawnMark = yFor (shown);
    StillImage::repaintLive (*this);
}

void EqThreshold::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const bool hot = isMouseOver() || drag.isActive();
    const float x = (float) getWidth() * 0.5f;
    const auto track = juce::Rectangle<float> (5.4f, (float) getHeight() - 4.0f).withCentre ({ x, (float) getHeight() * 0.5f });
    g.setColour (juce::Colour (0xff050507).withAlpha (0.85f * (0.5f + 0.5f * shade)));
    g.fillRoundedRectangle (track, 2.7f);
    if (const float y = yFor (level); level > -79.0f && y < track.getBottom() - 1.0f)
    {
        const auto fill = track.withTop (juce::jmin (y, track.getBottom() - 5.4f));
        g.setGradientFill (juce::ColourGradient (t.spectrum.withAlpha (0.92f * shade), 0.0f, fill.getY(), t.spectrum.withAlpha (0.3f * shade), 0.0f, track.getBottom(), false));
        g.fillRoundedRectangle (fill, 2.7f);
    }
    const auto handle = juce::Rectangle<float> (14.2f, 6.2f).withCentre ({ x, handleY() });
    g.setColour (st::Theme::get().bg1.interpolatedWith (style::liveColour(), (hot ? 0.4f : 0.22f) * shade));
    g.fillRoundedRectangle (handle, 3.1f);
    g.setColour (purple (hot ? 0.65f : 0.35f).withMultipliedAlpha (shade));
    g.drawRoundedRectangle (handle.reduced (0.55f), 2.55f, 1.1f);
}

void EqThreshold::setAutomatic (bool b)
{
    auto& a = proc.param (ids::band (band, "dyn_auto"));
    if ((a.getValue() > 0.5f) != b) { a.beginChangeGesture(); a.setValueNotifyingHost (b ? 1.0f : 0.0f); a.endChangeGesture(); }
    automatic = b;
    repaint();
}

void EqThreshold::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { showContextMenu ({}); return; }
    if (e.mods.isAltDown() || e.mods.isCommandDown()) { resetToDefault(); return; }
    drag.begin (*this, e, param.convertTo0to1 (shown), st::feel::pixelsFor (param));
}

void EqThreshold::mouseDrag (const juce::MouseEvent& e)
{
    if (! drag.isActive()) return;
    const float to = drag.move (e);
    if (juce::exactlyEqual (drag.getLastStep(), 0.0f)) return;
    if (! gestureActive)
    {
        beginEdit();                                     // from where it is, also when it had found that place by itself
        setAutomatic (false);
    }
    setNormalisedDuringEdit (to);
    shown = param.convertFrom0to1 (to);
    repaint();
}

void EqThreshold::mouseUp (const juce::MouseEvent& e)
{
    if (! drag.isActive()) return;
    endEdit();
    repaint();
    drag.end (e);
}

juce::String EqThreshold::valueInHand() const
{
    return gestureActive || wheelLeft > 0.0 ? withMinus (juce::String (param.convertFrom0to1 (param.getValue()), 1)) : juce::String();
}

void EqThreshold::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto* panel = getParentComponent();
    if (panel == nullptr || e.mods.isAnyModifierKeyDown()) return;
    endEdit();
    drag.end (e);
    // (live as this is, so that it lies over it; a little to the left, clear of the next caption)
    StillImage::keepLive (valueEntry.open (*panel, getBounds().withSizeKeepingCentre (50, 18).translated (-6, 0), st::params::formatDb (shown, 1), [this] (const juce::String& text)
    {
        const auto v = st::params::readValue (param, text);
        if (! v) return;
        const EqStep step (proc, "Threshold");
        setAutomatic (false);
        eqbands::set (proc, band, "dyn_thresh", param.convertFrom0to1 (*v));
        nameUndoStep();
    }));
}

void EqThreshold::resetToDefault()
{
    const EqStep step (proc, "Auto threshold");
    setAutomatic (true);
}

void EqThreshold::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float steps = st::feel::wheelSteps (e, w);
    if (drag.isActive() || juce::exactlyEqual (steps, 0.0f)) return;
    if (automatic)
    {
        // by hand from where it had found its place by itself, in one step with this turn
        st::ValueEntry::closeAny();
        const EqStep step (proc, "Threshold");
        wheelTurn.begins (&param);
        setAutomatic (false);
        eqbands::set (proc, band, "dyn_thresh", shown);
    }
    turnWheel (param, e, w);
    shown = param.convertFrom0to1 (param.getValue());
    wheelLeft = 0.8;
}

//==============================================================================
void paintGlyph (juce::Graphics& g, EqGlyph glyph, juce::Point<float> c, juce::Colour colour)
{
    using Icon = st::icons::Icon;
    const auto box = juce::Rectangle<float> (14.6f, 14.6f).withCentre (c);
    if (glyph == EqGlyph::power)  { st::icons::draw (g, Icon::power, box.translated (0.0f, -0.2f), colour, 1.45f); return; }
    if (glyph == EqGlyph::close)  { st::icons::draw (g, Icon::close, box.reduced (0.6f), colour, 1.4f); return; }
    if (glyph == EqGlyph::listen) { st::icons::draw (g, Icon::headphones, box, colour, 1.35f); return; }
    juce::Path p;
    auto line = [&] (float x0, float y0, float x1, float y1) { p.startNewSubPath (c.x + x0, c.y + y0); p.lineTo (c.x + x1, c.y + y1); };
    if (glyph == EqGlyph::spectral)
    {
        line (-4.5f, 3.9f, -4.5f, 0.9f);
        line (-1.5f, 3.9f, -1.5f, -3.6f);
        line (1.5f, 3.9f, 1.5f, -1.4f);
        line (4.5f, 3.9f, 4.5f, -3.0f);
    }
    else if (glyph == EqGlyph::tilt)
    {
        line (-4.5f, -4.6f, 4.5f, -4.6f);
        line (0.0f, 4.8f, 0.0f, -1.9f);
        p.startNewSubPath (c.x - 3.1f, c.y + 1.0f);
        p.lineTo (c.x, c.y - 2.1f);
        p.lineTo (c.x + 3.1f, c.y + 1.0f);
    }
    else
    {
        line (0.0f, 4.6f, 0.0f, -0.1f);
        p.startNewSubPath (c.x - 3.6f, c.y - 4.7f);
        p.lineTo (c.x, c.y - 0.1f);
        p.lineTo (c.x + 3.6f, c.y - 4.7f);
    }
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

EqButton::EqButton (EqGlyph x, const juce::String& tooltip) : glyph (x)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip (tooltip);
}

void EqButton::setLit (bool b) { lit.setTarget (b ? 1.0f : 0.0f); }

void EqButton::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const bool hot = isMouseOver();
    const auto quiet = hot ? t.text : t.textDim, on = purple (hot ? 0.45f : 0.12f);
    paintGlyph (g, glyph, getLocalBounds().toFloat().getCentre(), quiet.interpolatedWith (on, lit.current).withMultipliedAlpha (shade));
}

void EqButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    down = true;
    if (onHold) onHold (true);
    repaint();
}

void EqButton::mouseUp (const juce::MouseEvent& e)
{
    if (! std::exchange (down, false)) return;
    if (onHold) onHold (false);
    if (onClick && getLocalBounds().contains (e.getPosition())) onClick();
    repaint();
}

//==============================================================================
EqAuto::EqAuto (StAgProcessor& p, int band) : ParameterControl (p.param (ids::band (band, "dyn_auto")), &p.undoManager)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip ("Automatic threshold: follows how loud you play");
}

void EqAuto::paint (juce::Graphics& g)
{
    if (told.isNotEmpty())
    {
        drawCentred (g, told, getLocalBounds().toFloat().getCentre(), 10.9f, purple (0.45f).withMultipliedAlpha (shade), (float) getWidth());
        return;
    }
    const bool on = normValue >= 0.5f, hot = isMouseOver();
    const auto box = juce::Rectangle<float> (14.2f, 12.8f).withCentre (getLocalBounds().toFloat().getCentre());
    g.setColour ((on ? style::liveColour().withAlpha (hot ? 0.45f : 0.33f) : juce::Colours::white.withAlpha (hot ? 0.1f : 0.04f)).withMultipliedAlpha (shade));
    g.fillRoundedRectangle (box, 4.0f);
    g.setColour ((on ? style::liveColour().withAlpha (0.8f) : juce::Colours::white.withAlpha (hot ? 0.26f : 0.15f)).withMultipliedAlpha (shade));
    g.drawRoundedRectangle (box.reduced (0.4f), 3.6f, 0.8f);
    g.setFont (st::fonts::bold (10.2f));
    g.setColour ((on ? st::Theme::get().text : st::Theme::get().textFaint).withMultipliedAlpha (shade));
    g.drawText ("A", box.translated (0.0f, 0.1f), juce::Justification::centred, false);
}

void EqAuto::mouseUp (const juce::MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getPosition())) return;
    if (e.mods.isPopupMenu()) { showContextMenu ({}); return; }
    setNormalisedAsGesture (normValue >= 0.5f ? 0.0f : 1.0f);
}

//==============================================================================
EqChoice::EqChoice (StAgProcessor& p, int b, bool shape)
    : ParameterControl (p.param (ids::band (b, shape ? "shape" : "place")), &p.undoManager), proc (p), band (b), forShape (shape)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip (shape ? "Shape of the band" : "Where the band works: on both channels, left, right, the middle or the sides");
}

void EqChoice::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto r = getLocalBounds().toFloat().reduced (0.2f, 0.1f);
    const bool hot = isMouseOver();
    paintEqField (g, r, hot);
    const float y = r.getCentreY();
    const auto ink = purple (hot ? 0.3f : 0.1f);
    if (forShape)
    {
        g.setColour (ink);
        g.strokePath (eqbands::shapeGlyph ((Shape) index(), juce::Rectangle<float> (10.8f, 5.8f).withCentre ({ r.getX() + 14.0f, y + 0.3f })),
                      juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else eqbands::paintPlacement (g, (Placement) index(), { r.getX() + 14.2f, y }, ink);
    const auto name = forShape ? shapeNames[index()] : placementNames[index()];
    const auto area = r.withTrimmedLeft (forShape ? 26.0f : 26.4f).withTrimmedRight (19.5f);
    float height = 12.1f;
    const float w = st::fonts::stringWidth (st::fonts::semibold (height), name);
    if (w > area.getWidth()) height *= area.getWidth() / w;                     // "Band Pass", "High Shelf"
    g.setFont (st::fonts::semibold (height));
    g.setColour (t.text);
    g.drawText (name, area.withWidth (area.getWidth() + 4.0f), juce::Justification::centredLeft, false);
    style::paintChevron (g, { r.getRight() - 11.4f, y }, hot ? t.text : t.textDim, 7.8f);
}

void EqChoice::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { showContextMenu ({}); return; }
    st::showMenu (forShape ? eqbands::shapeMenu (proc, band, true) : eqbands::placementMenu (proc, band), this);
}

void EqChoice::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // a shape without a gain ends spectral dynamics, which changes the latency: never by a stray scroll
    if (forShape && isOn (proc, ids::band (band, "dyn_spectral"))) return;
    wheelTurn.turnBy (param, undo, -st::feel::wheelSteps (e, w));       // up = to the entry above
}

//==============================================================================
EqAmount::EqAmount (StAgProcessor& p)
    : DragControl (p, ids::manualScale, "Scale", "Scale: all manual gains together. 100 = as set, 0 = flat, 200 = twice as much") {}

void EqAmount::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto r = getLocalBounds().toFloat().reduced (0.2f, 0.1f);
    const bool hot = isMouseOver() || isDragging();
    g.setColour (juce::Colour (0xff0a090c).withAlpha (0.55f));
    g.fillRoundedRectangle (r, 7.6f);
    {
        const juce::Graphics::ScopedSaveState clipped (g);
        juce::Path shape;
        shape.addRoundedRectangle (r, 7.6f);
        g.reduceClipRegion (shape);
        const auto fill = r.withWidth (r.getWidth() * normValue);
        g.setColour (colour.withAlpha (hot ? 0.2f : 0.155f));
        g.fillRect (fill);
        g.setColour (bright (colour, 0.1f));
        g.fillRect (fill.withTop (r.getBottom() - 1.8f));
    }
    g.setColour (juce::Colours::white.withAlpha (hot ? 0.17f : 0.08f));
    g.drawRoundedRectangle (r.reduced (0.35f), 7.25f, 0.7f);
    if (isTyping()) return;
    const auto small = st::fonts::semibold (11.1f), big = st::fonts::semibold (11.6f);
    const auto value = juce::String (juce::roundToInt (param.convertFrom0to1 (normValue)));
    const float name = st::fonts::stringWidth (small, "Scale"), number = st::fonts::stringWidth (big, value), x = r.getCentreX() - 0.5f * (name + 2.3f + number);
    g.setFont (small);
    g.setColour (hot ? t.text : t.textDim);
    g.drawText ("Scale", juce::Rectangle<float> (x, r.getY(), name + 2.0f, r.getHeight()), juce::Justification::centredLeft, false);
    g.setFont (big);
    g.setColour (t.text);
    g.drawText (value, juce::Rectangle<float> (x + name + 2.3f, r.getY(), number + 2.0f, r.getHeight()), juce::Justification::centredLeft, false);
}

} // namespace stag
