#include "TopStrip.h"
#include "MicArt.h"

namespace stag
{

namespace
{
    juce::Font titleFont() { return st::fonts::semibold (11.6f); }
    const juce::Colour resting (0xff7b7984);             // a drawing that is not chosen
    constexpr float kResting = 0.35f;                    // the Virtual Mics card while it is of no use

    juce::Colour live() { return style::liveColour(); }

    std::unique_ptr<st::Knob> valueKnob (StAgProcessor& p, const juce::String& id, const char* label, const char* tip)
    {
        auto k = makeKnob (p, id, label, tip, style::controlColour());
        k->setShowValueAlways (true);
        return k;
    }

    juce::String noteName (int midi)
    {
        static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (names[midi % 12]) + juce::String (midi / 12 - 1);
    }
}

//==============================================================================
void UprightMeter::Held::update (float now, float dt)
{
    if (now >= db) { db = now; age = 0.0f; }
    else if ((age += dt) > 1.2f) db = juce::jmax (now, db - 24.0f * dt);
}

void UprightMeter::update (float left, float right, double dt)
{
    bool moved = false;
    if (kind == Kind::level)
    {
        for (auto [m, held, db] : { std::tuple<Ballistics*, Held*, float> { &a, &peakA, left }, { &b, &peakB, right } })
        {
            m->update (db, dt);
            held->update (m->db, (float) dt);
        }
        // only what can be seen: below its lower end the level goes on falling
        const std::array<float, 4> now { juce::jmax (lowest, a.db), juce::jmax (lowest, b.db), juce::jmax (lowest, peakA.db), juce::jmax (lowest, peakB.db) };
        moved = ! std::equal (now.begin(), now.end(), seen.begin(), [] (float x, float y) { return std::abs (x - y) <= 0.01f; });
        if (moved) seen = now;
    }
    else
    {
        const float next = left < reduction ? left : reduction + (left - reduction) * (1.0f - std::exp (-9.0f * (float) dt));
        moved = std::abs (next - reduction) > 0.01f;
        if (moved) reduction = next;
    }
    if (moved) repaint();
}

void UprightMeter::paintGround (juce::Graphics& g) const
{
    auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff0a090c).withAlpha (0.8f));
    if (kind == Kind::level)
    {
        r = r.reduced (1.0f, 0.0f);
        for (float x : { r.getX(), r.getRight() - levelWidth }) g.fillRoundedRectangle (juce::Rectangle<float> (x, r.getY(), levelWidth, r.getHeight()), levelWidth * 0.5f);
        return;
    }
    const auto bar = r.removeFromLeft (reductionWidth);
    g.fillRoundedRectangle (bar, reductionWidth * 0.5f);
    g.setFont (st::fonts::medium (10.4f));
    g.setColour (st::Theme::get().textFaint);
    for (int db : { 0, 3, 6, 12 })
    {
        const float y = bar.getY() + 4.0f + (bar.getHeight() - 8.2f) * (float) db / 12.0f;
        g.drawText (juce::String (db), juce::Rectangle<float> (16.0f, 12.0f).withCentre ({ r.getX() + 9.2f, y }), juce::Justification::centred, false);
    }
}

void UprightMeter::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    auto r = getLocalBounds().toFloat();
    if (kind == Kind::level)
    {
        // the marks of the held peaks reach a little over the bars
        r = r.reduced (1.0f, 0.0f);
        constexpr float w = levelWidth, lo = lowest;
        for (int i = 0; i < 2; ++i)
        {
            const auto& m = i == 0 ? a : b;
            const auto& held = i == 0 ? peakA : peakB;
            const auto bar = juce::Rectangle<float> (i == 0 ? r.getX() : r.getRight() - w, r.getY(), w, r.getHeight());
            if (const float n = m.norm (lo, 0.0f); n > 0.01f)
            {
                const auto fill = bar.withTop (bar.getBottom() - bar.getHeight() * n);
                g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe8e6ee).withAlpha (0.9f), 0.0f, fill.getY(), juce::Colour (0xff8d8b96).withAlpha (0.45f), 0.0f, fill.getBottom(), false));
                g.fillRoundedRectangle (fill, juce::jmin (w, fill.getHeight()) * 0.5f);
            }
            if (const float n = juce::jlimit (0.0f, 1.0f, 1.0f - held.db / lo); n > 0.02f)
            {
                g.setColour (held.db > -0.1f ? t.danger : t.silkMark);
                g.fillRoundedRectangle (bar.expanded (0.8f, 0.0f).withHeight (1.4f).withY (juce::jlimit (bar.getY(), bar.getBottom() - 1.4f, bar.getBottom() - bar.getHeight() * n - 0.7f)), 0.7f);
            }
        }
        return;
    }
    const auto bar = r.removeFromLeft (reductionWidth);
    if (const float n = juce::jlimit (0.0f, 1.0f, -reduction / 12.0f); n > 0.002f)
    {
        g.setColour (live().withAlpha (juce::jmin (1.0f, n * 30.0f)));
        g.fillRoundedRectangle (bar.withHeight (juce::jmax (bar.getWidth(), bar.getHeight() * n)), reductionWidth * 0.5f);
    }
}

//==============================================================================
void paintPlug (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour c)
{
    // grip, collar, shaft, and the tip behind its ring: drawn 20 wide
    const juce::Graphics::ScopedSaveState state (g);
    const float u = area.getWidth() / 20.0f;
    g.addTransform (juce::AffineTransform::scale (u).translated (area.getX(), area.getCentreY()));
    const juce::Rectangle<float> grip (0.5f, -3.5f, 8.2f, 7.0f);
    g.setColour (c.withMultipliedAlpha (0.3f));
    g.fillRoundedRectangle (grip, 1.9f);
    g.setColour (c);
    g.drawRoundedRectangle (grip, 1.9f, 1.05f);
    g.fillRect (9.1f, -2.4f, 1.7f, 4.8f);
    g.fillRect (10.8f, -1.35f, 3.7f, 2.7f);
    juce::Path tip;
    tip.startNewSubPath (15.2f, -0.95f);
    tip.lineTo (16.4f, -0.95f);
    tip.quadraticTo (17.0f, -1.75f, 17.8f, -1.7f);
    tip.quadraticTo (18.7f, -1.5f, 20.0f, 0.0f);
    tip.quadraticTo (18.7f, 1.5f, 17.8f, 1.7f);
    tip.quadraticTo (17.0f, 1.75f, 16.4f, 0.95f);
    tip.lineTo (15.2f, 0.95f);
    tip.closeSubPath();
    g.fillPath (tip);
}

void paintMicSymbol (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour c)
{
    const juce::Graphics::ScopedSaveState state (g);
    const float u = area.getHeight() / 14.4f;
    g.addTransform (juce::AffineTransform::scale (u).translated (area.getCentreX(), area.getY()));
    const juce::PathStrokeType line (1.05f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path p;
    p.addRoundedRectangle (-2.15f, 0.55f, 4.3f, 8.2f, 2.15f);
    p.startNewSubPath (-4.1f, 6.4f);
    p.lineTo (-4.1f, 6.9f);
    p.addCentredArc (0.0f, 6.9f, 4.1f, 4.1f, 0.0f, -juce::MathConstants<float>::halfPi, -3.0f * juce::MathConstants<float>::halfPi);
    p.lineTo (4.1f, 6.4f);
    p.startNewSubPath (0.0f, 11.0f);
    p.lineTo (0.0f, 13.6f);
    p.startNewSubPath (-2.5f, 13.7f);
    p.lineTo (2.5f, 13.7f);
    g.setColour (c);
    g.strokePath (p, line);
}

SourceSwitch::SourceSwitch (StAgProcessor& p) : ParameterControl (p.param (ids::source), &p.undoManager)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip ("Plugged In / Mic'd Up: plugged in the virtual mics can stand in front of the pickup, mic'd up the guitar was already recorded with microphones");
    place.snap (normValue);
}

void SourceSwitch::tick (double dt)
{
    place.setTarget (normValue < 0.5f ? 0.0f : 1.0f);
    if (juce::exactlyEqual (place.current, place.target)) return;
    place.tick (dt, 18.0f);
    repaint();
}

void SourceSwitch::paint (juce::Graphics& g)
{
    // drawn where it stands in the strip: slide at x 4, drawings beside it
    const auto& t = st::Theme::get();
    const bool over = isMouseOver();
    const auto slot = juce::Rectangle<float> (4.4f, 5.6f, 13.0f, 30.6f);
    const auto ink = style::controlColour();
    g.setColour (ink.withAlpha (over ? 0.16f : 0.085f));
    g.fillRoundedRectangle (slot, 6.5f);
    g.setColour (ink.withAlpha (over ? 0.85f : 0.62f));
    g.drawRoundedRectangle (slot, 6.5f, 0.85f);
    const float y = slot.getY() + 6.5f + (slot.getHeight() - 13.0f) * place.current;
    g.setColour (juce::Colours::black.withAlpha (0.3f));
    g.fillEllipse (juce::Rectangle<float> (9.6f, 9.6f).withCentre ({ slot.getCentreX(), y + 0.5f }));
    g.setColour (t.silkMark);
    g.fillEllipse (juce::Rectangle<float> (9.1f, 9.1f).withCentre ({ slot.getCentreX(), y }));
    auto inkAt = [&] (float lit) { return (over ? resting.brighter (0.25f) : resting).interpolatedWith (t.silkMark, lit); };
    paintPlug (g, { 23.4f, 8.1f, 20.2f, 8.0f }, inkAt (1.0f - place.current));
    paintMicSymbol (g, { 28.6f, 22.7f, 9.6f, 14.4f }, inkAt (place.current));
}

void SourceSwitch::mouseUp (const juce::MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getPosition())) return;
    if (e.mods.isPopupMenu()) { showContextMenu ({}); return; }
    setNormalisedAsGesture (normValue < 0.5f ? 1.0f : 0.0f);
}

//==============================================================================
MicsCard::MicsCard (StAgProcessor& p, ViewState& v) : proc (p), view (v), power (p, ids::micsOn, {}, "Switches the virtual mics on or off")
{
    power.setPillSize (21.9f, 12.0f);
    addAndMakeVisible (power);
    opened.snap (view.showsEffects() ? 0.0f : 1.0f);
    presence.snap (isResting() ? 0.0f : 1.0f);
    setAlpha (kResting + (1.0f - kResting) * presence.current);
    tell();
}

void MicsCard::tell()
{
    const bool rests = isResting();
    power.setInterceptsMouseClicks (! rests, false);
    setMouseCursor (rests ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    setTooltip (rests ? "The virtual mics are for a plugged-in guitar. This one is mic'd up: change over at the small switch on the left to use them."
                      : view.showsEffects() ? "Virtual mics: click to place them in front of the guitar" : "Click to go back to the effects");
}

juce::Rectangle<float> MicsCard::well (int mic) const
{
    const auto b = box();
    return { b.getX() + 7.9f + 102.2f * (float) mic, b.getY() + 26.6f, 97.2f, 37.2f };
}

void MicsCard::resized()
{
    const auto b = box();
    power.setBounds (juce::Rectangle<float> (27.0f, 18.0f).withCentre ({ b.getRight() - 19.6f, b.getY() + 13.4f }).toNearestInt());
}

void MicsCard::tick (double dt)
{
    bool moved = false;
    opened.setTarget (view.showsEffects() ? 0.0f : 1.0f);
    if (! juce::exactlyEqual (opened.current, opened.target)) { moved = true; if (! opened.tick (dt, 14.0f)) tell(); }
    presence.setTarget (isResting() ? 0.0f : 1.0f);
    if (! juce::exactlyEqual (presence.current, presence.target))
    {
        presence.tick (dt, 14.0f);
        setAlpha (kResting + (1.0f - kResting) * presence.current);
        tell();
    }
    Look now;
    now.powered = isOn (proc, ids::micsOn);
    for (int m = 0; m < numMics; ++m)
    {
        now.model[(size_t) m] = choice (proc, ids::mic (m, "model"));
        now.on[(size_t) m] = isOn (proc, ids::mic (m, "on"));
    }
    if (! (now == look)) { look = now; moved = true; }
    if (! moved) return;
    power.setColour (style::controlColour().interpolatedWith (live(), opened.current));
    repaint();
}

void MicsCard::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto b = box();
    const bool over = isMouseOver (true) && ! isResting();
    const float open = opened.current;
    constexpr float radius = 13.8f;
    style::paintCard (g, b, radius, style::controlColour(), over ? 0.3f * (1.0f - open) : 0.0f);
    if (open > 0.005f)
    {
        g.setColour (t.bg1.interpolatedWith (live(), over ? 0.245f : 0.215f).withAlpha (open));
        g.fillRoundedRectangle (b, radius);
        g.setColour (live().withAlpha (0.85f * open));
        g.drawRoundedRectangle (b.reduced (0.4f), radius - 0.4f, 0.95f);
    }
    g.setFont (st::fonts::semibold (12.4f));
    g.setColour (t.text);
    g.drawText ("Virtual Mics", juce::Rectangle<float> (b.getX() + 9.6f, b.getY() + 5.7f, 120.0f, 15.0f), juce::Justification::centredLeft, false);

    const auto warm = style::controlColour().interpolatedWith (juce::Colours::white, 0.12f);
    for (int m = 0; m < numMics; ++m)
    {
        const auto w = well (m);
        style::paintWell (g, w, 7.2f);
        if (hover == m && over) { g.setColour (juce::Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (w.reduced (0.4f), 6.8f, 0.8f); }
        const float there = look.on[(size_t) m] && look.powered ? 1.0f : 0.5f;
        const auto model = (MicModel) juce::jmax (0, look.model[(size_t) m]);
        paintMic (g, model, { w.getX() + 5.4f, w.getY() + 3.6f, 16.0f, 30.0f }, warm.withMultipliedAlpha (there));
        g.setFont (st::fonts::semibold (11.4f));
        g.setColour (t.text.withMultipliedAlpha (there));
        g.drawText (micName (model), juce::Rectangle<float> (w.getX() + 25.9f, w.getY() + 5.1f, w.getWidth() - 27.0f, 14.0f), juce::Justification::centredLeft, false);
        g.setFont (st::fonts::medium (10.7f));
        g.setColour (t.textDim.withMultipliedAlpha (there));
        g.drawText (m == stringsMic ? "Strings" : "Body", juce::Rectangle<float> (w.getX() + 25.9f, w.getY() + 18.4f, w.getWidth() - 27.0f, 13.0f), juce::Justification::centredLeft, false);
    }

    // the arrow turns from "there is more" to "close"
    juce::Path arrow;
    arrow.startNewSubPath (-1.95f, -3.9f);
    arrow.lineTo (1.95f, 0.0f);
    arrow.lineTo (-1.95f, 3.9f);
    g.setColour ((over ? t.text : t.text.withAlpha (0.9f)));
    g.strokePath (arrow, juce::PathStrokeType (1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi * open).translated (b.getRight() - 10.8f, well (0).getCentreY() - 0.2f));
}

void MicsCard::mouseMove (const juce::MouseEvent& e)
{
    int now = -1;
    for (int m = 0; m < numMics; ++m) if (well (m).contains (e.position)) now = m;
    if (now != hover) { hover = now; repaint(); }
}

void MicsCard::mouseUp (const juce::MouseEvent& e)
{
    if (isResting() || e.mods.isPopupMenu() || ! box().contains (e.position)) return;
    const bool opens = view.showsEffects();
    if (opens) for (int m = 0; m < numMics; ++m) if (well (m).contains (e.position)) view.setMic (m);        // the one that was clicked is in hand
    view.showEffects (! opens);
    tell();
}

//==============================================================================
GuitarPill::GuitarPill (StAgProcessor& p, const juce::String& id, const juce::String& tooltip) : Dropdown (p.param (id), &p.undoManager) { setTooltip (tooltip); }

void GuitarPill::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto r = getLocalBounds().toFloat();
    const bool over = isMouseOver();
    const float round = r.getHeight() * 0.5f;
    g.setColour (juce::Colour (0xff0a090c).withAlpha (0.5f));
    g.fillRoundedRectangle (r, round);
    g.setColour (juce::Colours::white.withAlpha (over ? 0.24f : 0.13f));
    g.drawRoundedRectangle (r.reduced (0.35f), round - 0.35f, 0.7f);
    style::paintChevron (g, { r.getRight() - 12.3f, r.getCentreY() }, over ? t.text : t.textDim);
    // the one long name is written a little smaller rather than squeezed
    const auto text = param.getCurrentValueAsText();
    const float room = r.getWidth() - textStart - textEnd, need = st::fonts::stringWidth (st::fonts::semibold (12.4f), text);
    g.setFont (st::fonts::semibold (12.4f * juce::jmin (1.0f, room / juce::jmax (1.0f, need))));
    g.setColour (t.text);
    g.drawText (text, r.withTrimmedLeft (textStart).withWidth (room + 2.0f), juce::Justification::centredLeft, false);
}

//==============================================================================
TunerView::TunerView (StAgProcessor& p) : ParameterControl (p.param (ids::refPitch), &p.undoManager), proc (p)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip ("Tuner: the note that rings and how far it is off. Click for the reference pitch.");
}

float TunerView::lineX (float ct) const { return 8.8f + 65.9f + juce::jlimit (-1.0f, 1.0f, ct / 25.0f) * 65.9f; }

void TunerView::tick (double dt) { show (proc.getEngine().tuner.read(), dt); }

void TunerView::show (Tuner::Reading r, double dt)
{
    const int noteBefore = note;
    const float centsBefore = cents.current, presenceBefore = presence.current;
    const bool reads = r.note >= 0;
    if (reads)
    {
        // a new note comes in at its place, the one that rings glides
        if (r.note != note || presence.current < 0.02f) cents.snap (r.cents);
        note = r.note;
        cents.setTarget (r.cents);
        quiet = 0.0f;
    }
    else quiet += (float) dt;
    cents.tick (dt, 11.0f);
    // between two strokes the reading stays, then it leaves quietly
    presence.setTarget (reads || (quiet < 0.5f && note >= 0) ? 1.0f : 0.0f);
    if (! juce::exactlyEqual (presence.current, presence.target)) presence.tick (dt, reads ? 22.0f : 4.0f);
    const bool text = note != noteBefore || juce::roundToInt (cents.current) != juce::roundToInt (centsBefore) || std::abs (presence.current - presenceBefore) > 0.0005f;
    if (text) repaint();
    else if (std::abs (lineX (cents.current) - drawn.getCentreX()) > 0.1f && presence.current > 0.01f)
        repaint (drawn.getUnion (drawn.withCentre ({ lineX (cents.current), drawn.getCentreY() })).expanded (2.0f).getSmallestIntegerContainer());
}

namespace
{
    constexpr float tunerLeft = 8.2f, tunerRight = 141.6f, tunerBase = 69.4f;
}

/** The reference pitch and the note. */
void TunerView::paintWords (juce::Graphics& g, juce::Colour reference) const
{
    const auto& t = st::Theme::get();
    const float there = presence.current;
    constexpr float left = tunerLeft, right = tunerRight;
    if (const float ref = param.convertFrom0to1 (normValue); std::abs (ref - 440.0f) > 0.04f)
    {
        // another reference pitch is worth a word
        g.setFont (st::fonts::medium (10.7f));
        g.setColour (reference);
        const auto text = juce::String (ref, std::abs (ref - std::round (ref)) < 0.05f ? 0 : 1) + " Hz";
        g.drawText (text, juce::Rectangle<float> (left, 10.4f, right - left, 14.0f), juce::Justification::centredRight, false);
    }
    g.setFont (st::fonts::semibold (21.4f));
    g.setColour (t.text.withAlpha (0.2f + 0.8f * there));
    g.drawText (note < 0 || there < 0.04f ? juce::String::charToString (0x2013) : noteName (note), juce::Rectangle<float> (left - 0.6f, 26.4f, 70.0f, 24.0f), juce::Justification::centredLeft, false);
}

/** How far off, in cents. It changes far more often than the note. */
void TunerView::paintNumber (juce::Graphics& g) const
{
    const auto& t = st::Theme::get();
    const float there = presence.current;
    constexpr float right = tunerRight;
    const int ct = juce::roundToInt (cents.current);
    const auto number = (ct > 0 ? "+" : "") + withMinus (juce::String (ct));
    const auto strong = st::fonts::semibold (12.2f), plain = st::fonts::medium (12.2f);
    const float u = st::fonts::stringWidth (plain, "ct"), w = st::fonts::stringWidth (strong, number);
    const auto line = juce::Rectangle<float> (0.0f, 32.0f, 0.0f, 15.0f);
    g.setFont (plain);
    g.setColour (t.textFaint.withAlpha (there));
    g.drawText ("ct", line.withX (right - u).withWidth (u + 2.0f), juce::Justification::centredLeft, false);
    g.setFont (strong);
    g.setColour ((ct == 0 ? t.text : live()).withAlpha (there));
    g.drawText (number, line.withX (right - u - 3.1f - w).withWidth (w + 2.0f), juce::Justification::centredLeft, false);
}

void TunerView::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const float there = presence.current, over = isMouseOver() ? 1.0f : 0.0f;
    constexpr float base = tunerBase;
    if (! isTyping())
    {
        words.paint (g, *this, getLocalBounds().withTrimmedBottom (24), { { (float) note, there, over, normValue }, {} },
                     [&] (juce::Graphics& into) { paintWords (into, over > 0.0f ? t.textDim : t.textFaint); });
        if (there > 0.01f)
            number.paint (g, *this, { 74, 28, 74, 24 }, { { there, (float) juce::roundToInt (cents.current) }, {} }, [&] (juce::Graphics& into) { paintNumber (into); });
    }
    auto mark = [] (juce::Graphics& into, float x, float bottom, float h, float w, juce::Colour c) { into.setColour (c); into.fillRoundedRectangle (x - 0.5f * w, bottom - h, w, h, 0.5f * w); };
    marks.paint (g, *this, getLocalBounds().withTop (52), { { there, over }, {} }, [&] (juce::Graphics& into)
    {
        const auto tick = over > 0.0f ? t.textFaint : juce::Colour (0xff62606a);
        for (int i = -10; i <= 10; ++i) if (i != 0) mark (into, lineX ((float) i * 2.5f), base, i % 5 == 0 ? 8.6f : 6.0f, 1.0f, tick);
        mark (into, lineX (0.0f), base, 13.2f, 1.45f, t.text.withAlpha (0.35f + 0.65f * there));
    });
    const float x = lineX (cents.current);
    drawn = juce::Rectangle<float> (2.2f, 15.8f).withCentre ({ x, base - 6.9f });
    if (there > 0.01f) mark (g, x, base + 1.0f, 15.8f, 2.1f, live().withAlpha (there));
}

juce::PopupMenu TunerView::menu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Reference pitch (A above middle C)");
    const float now = param.convertFrom0to1 (normValue);
    juce::Component::SafePointer<TunerView> safe (this);
    for (int hz : { 432, 435, 438, 439, 440, 441, 442, 443, 444, 445 })
        m.addItem (juce::String (hz) + " Hz", true, std::abs (now - (float) hz) < 0.04f, [safe, hz] { if (safe != nullptr) safe->setNormalisedAsGesture (safe->param.convertTo0to1 ((float) hz)); });
    m.addSeparator();
    m.addItem ("Type a value...", [safe] { if (safe != nullptr) safe->openValueEntry ({ 8, 28, 80, 20 }); });
    return m;
}

void TunerView::mouseUp (const juce::MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getPosition()) || isTyping()) return;
    if (e.mods.isPopupMenu()) { showContextMenu ({}); return; }
    if (e.mods.isAltDown() || e.mods.isCommandDown()) { resetToDefault(); return; }
    st::showMenu (menu(), this);
}

void TunerView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (std::abs (w.deltaX) > std::abs (w.deltaY) || juce::exactlyEqual (w.deltaY, 0.0f)) { juce::Component::mouseWheelMove (e, w); return; }
    const float step = (e.mods.isShiftDown() ? 0.1f : 0.5f) * (w.deltaY * (w.isReversed ? -1.0f : 1.0f) > 0.0f ? 1.0f : -1.0f);
    setNormalisedAsGesture (param.convertTo0to1 (juce::jlimit (limits::refPitchMin, limits::refPitchMax, param.convertFrom0to1 (normValue) + step)));
}

//==============================================================================
TopStrip::TopStrip (StAgProcessor& p, ViewState& v)
    : ground (*this), source (p), mics (p, v), tuner (p), proc (p),
      input (valueKnob (p, ids::inputGain, "Input", "Input gain. Aim for peaks around -12 dB on the meter beside it.")),
      ceiling (valueKnob (p, ids::limiter, "Limiter", "Ceiling of the limiter")),
      output (valueKnob (p, ids::outputGain, "Output", "Output gain, after the limiter")),
      inMeter (UprightMeter::Kind::level, "Level behind the input gain, left and right"),
      outMeter (UprightMeter::Kind::level, "Output level, left and right"),
      limitMeter (UprightMeter::Kind::reduction, "What the limiter takes away, in dB"),
      limiterOn (p, ids::limiterOn, {}, "Limiter: the last step, peaks never pass its ceiling"),
      shape (p, ids::shape, "Shape of the guitar: the virtual mics, Body and the pictures follow it"),
      strings (p, ids::strings, "Strings of the guitar"),
      style (p, ids::style, "How it is played: the compressor and Squeak follow it")
{
    StillImage::keep (ground);
    ground.setOpaque (true);                    // it paints the window's background itself
    addAndMakeVisible (ground);
    for (auto* c : std::initializer_list<juce::Component*> { &source, &mics, input.get(), ceiling.get(), output.get(), &limiterOn, &shape, &strings, &style }) { c->setBufferedToImage (true); ground.addAndMakeVisible (c); }
    for (auto* c : std::initializer_list<juce::Component*> { &tuner, &inMeter, &outMeter, &limitMeter }) addAndMakeVisible (c);
    setOpaque (true);
}

void TopStrip::tick (double dt)
{
    const auto a = proc.inputMeter.read(), b = proc.outputMeter.read();
    // the first reading holds the loudest peak since the last window was closed: not something to show as a held peak
    auto db = [this] (float v) { return started ? juce::Decibels::gainToDecibels (v, -100.0f) : -100.0f; };
    inMeter.update (db (a.peak[0]), db (a.peak[1]), dt);
    outMeter.update (db (b.peak[0]), db (b.peak[1]), dt);
    limitMeter.update (proc.getEngine().limiter.reductionDb.load(), 0.0f, dt);
    started = true;
    source.tick (dt);
    mics.tick (dt);
    tuner.tick (dt);
}

void TopStrip::paintGround (juce::Graphics& g) const
{
    const auto& t = st::Theme::get();
    if (auto* parent = getParentComponent())
    {
        // the window's own background, as it is behind this strip: nothing has to be drawn under it
        const juce::Graphics::ScopedSaveState state (g);
        g.addTransform (juce::AffineTransform::translation ((float) -getX(), (float) -getY()));
        style::paintBackdrop (g, parent->getLocalBounds().toFloat());
    }
    g.setColour (t.bg1.withAlpha (0.55f));
    g.fillRect (getLocalBounds());
    static constexpr std::pair<const char*, float> titles[] = { { "Input", 17.9f }, { "Guitar", 457.4f }, { "Tuner", 639.6f }, { "Limiter", 808.1f }, { "Output", 988.1f } };
    g.setFont (titleFont());
    g.setColour (t.textDim);
    for (auto& [title, x] : titles)
        g.drawText (title, juce::Rectangle<float> (x, 10.4f, 70.0f, 14.0f), juce::Justification::centredLeft, false);
    for (float x : { 131.9f, 440.3f, 622.4f, 790.7f, 975.5f })
        st::paint::fadedLine (g, { x, 14.0f }, { x, 84.0f }, juce::Colours::white.withAlpha (0.14f), 0.7f, 0.3f);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRect (0.0f, (float) getHeight() - 0.7f, (float) getWidth(), 0.7f);
    for (auto* meter : { &inMeter, &outMeter, &limitMeter })
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.setOrigin (meter->getPosition());
        meter->paintGround (g);
    }
}

void TopStrip::resized()
{
    ground.setBounds (getLocalBounds());
    inMeter.setBounds (17, 30, 14, 52);
    input->setBounds (38, 25, 80, 62);
    source.setBounds (144, 28, 46, 42);
    mics.setBounds (juce::Rectangle<int> (199, 13, 230, 72).expanded (MicsCard::pad).withTop (0).withBottom (getHeight()));
    shape.setBounds (458, 31, 148, 24);
    strings.setBounds (458, 61, 71, 24);
    style.setBounds (535, 61, 71, 24);
    tuner.setBounds (632, 0, 150, 78);
    ceiling->setBounds (814, 25, 80, 62);
    limiterOn.setBounds (930, 8, 30, 18);
    limitMeter.setBounds (936, 33, 28, 50);
    output->setBounds (982, 25, 80, 62);
    outMeter.setBounds (1069, 30, 14, 52);
}

//==============================================================================
void BypassText::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto r = getLocalBounds().toFloat();
    if (isOn())
    {
        g.setColour (style::controlColour());
        g.fillEllipse (juce::Rectangle<float> (4.8f, 4.8f).withCentre ({ r.getX() + 8.0f, r.getCentreY() + 0.3f }));
    }
    g.setFont (st::fonts::semibold (13.3f));
    g.setColour (isOn() || isMouseOver() ? t.text : t.silkInkQuiet);
    g.drawText ("Bypass", r.withTrimmedLeft (18.4f), juce::Justification::centredLeft, false);
}

Footer::Footer (StAgProcessor& p) : proc (p), bypass (p.param (ids::bypass), &p.undoManager, "Bypass")
{
    bypass.setTooltip ("Bypass: click-free, latency compensated");
    addAndMakeVisible (bypass);
    timerCallback();
    startTimerHz (4);
}

void Footer::timerCallback()
{
    const auto l = juce::String (1000.0 * proc.getLatencySamples() / proc.getSampleRateOrDefault(), 1) + " ms latency";
    const auto b = juce::String (proc.getBpm(), 1) + " BPM";
    if (l == latency && b == tempo) return;
    latency = l;
    tempo = b;
    repaint();
}

void Footer::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    style::paintTray (g, r);
    g.setFont (st::fonts::medium (12.0f));
    g.setColour (st::Theme::get().textFaint);
    g.drawText (latency, r, juce::Justification::centred, false);
    g.drawText (tempo, r.reduced (36.4f, 0.0f), juce::Justification::centredRight, false);
}

void Footer::resized() { bypass.setBounds (getLocalBounds().reduced (18, 0).removeFromLeft (76)); }

} // namespace stag
