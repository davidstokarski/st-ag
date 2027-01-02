#include "EqActions.h"

namespace stag
{

EqStep::EqStep (StAgProcessor& p, const juce::String& name) : proc (p)
{
    proc.apvts.copyState();                     // writes pending changes into the step they belong to
    proc.undoManager.beginNewTransaction (name);
}

EqStep::~EqStep() { proc.apvts.copyState(); }

namespace eqbands
{

int count (const StAgProcessor& p)
{
    int n = 0;
    for (int b = 0; b < limits::numBands; ++b) n += isOn (p, ids::band (b, "used")) ? 1 : 0;
    return n;
}

int nextFree (const StAgProcessor& p)
{
    for (int b = 0; b < limits::numBands; ++b) if (! isOn (p, ids::band (b, "used"))) return b;
    return -1;
}

juce::Array<int> inOrder (const StAgProcessor& p)
{
    juce::Array<int> bands;
    for (int b = 0; b < limits::numBands; ++b) if (isOn (p, ids::band (b, "used"))) bands.add (b);
    std::stable_sort (bands.begin(), bands.end(), [&p] (int a, int b) { return raw (p, ids::band (a, "freq")) < raw (p, ids::band (b, "freq")); });
    return bands;
}

New forPlace (float hz, float gainDb)
{
    New n;
    n.hz = juce::jlimit (20.0f, 20000.0f, hz);
    n.shape = hz < 38.0f ? Shape::lowCut : hz < 85.0f ? Shape::lowShelf : hz > 8500.0f ? Shape::highShelf : Shape::bell;
    n.gain = st::dsp::eq::hasGain (n.shape) ? std::round (juce::jlimit (-24.0f, 24.0f, gainDb) * 10.0f) * 0.1f : 0.0f;
    n.q = n.shape == Shape::bell ? 1.0f : 0.7071f;
    n.slope = isCut (n.shape) ? 3 : 1;
    return n;
}

namespace
{
    void change (StAgProcessor& p, const juce::String& id, float plain)
    {
        auto& prm = p.param (id);
        prm.beginChangeGesture();
        prm.setValueNotifyingHost (prm.convertTo0to1 (plain));
        prm.endChangeGesture();
    }

    void clear (StAgProcessor& p, int band)
    {
        for (auto& s : ids::bandSuffixes)
        {
            auto& prm = p.param (ids::band (band, s));
            if (juce::approximatelyEqual (prm.getValue(), prm.getDefaultValue())) continue;
            prm.beginChangeGesture();
            prm.setValueNotifyingHost (prm.getDefaultValue());
            prm.endChangeGesture();
        }
    }
}

void set (StAgProcessor& p, int band, const juce::String& suffix, float plain) { change (p, ids::band (band, suffix), plain); }

void show (ViewState& v, int band)
{
    v.setOpenCard (ModuleId::eq);
    v.setProfileTab (false);
    v.setBand (band);
}

int add (StAgProcessor& p, ViewState& v, const New& n)
{
    const int b = nextFree (p);
    if (b < 0) return -1;
    {
        const EqStep step (p, "Add band");
        clear (p, b);
        set (p, b, "shape", (float) (int) n.shape);
        set (p, b, "freq", n.hz);
        set (p, b, "gain", n.gain);
        set (p, b, "q", n.q);
        set (p, b, "slope", (float) n.slope);
        set (p, b, "used", 1.0f);
        if (! isOn (p, ids::manualOn)) change (p, ids::manualOn, 1.0f);      // a band you add is a band you want to hear
    }
    show (v, b);
    return b;
}

void remove (StAgProcessor& p, int band)
{
    if (! juce::isPositiveAndBelow (band, limits::numBands) || ! isOn (p, ids::band (band, "used"))) return;
    auto& eq = p.getEngine().eq;
    if (eq.soloBand.load() == band) { eq.soloBand = -1; eq.soloTrigger = false; }
    const EqStep step (p, "Delete band");
    clear (p, band);
}

bool canSplit (const StAgProcessor& p, int band)
{
    return juce::isPositiveAndBelow (band, limits::numBands) && nextFree (p) >= 0 && choice (p, ids::band (band, "place")) == (int) Placement::stereo;
}

bool split (StAgProcessor& p, ViewState& v, int band, bool midSide)
{
    if (! canSplit (p, band)) return false;
    const int other = nextFree (p);
    {
        const EqStep step (p, midSide ? "Split into mid and side" : "Split into left and right");
        for (auto& s : ids::bandSuffixes) if (s != "used" && s != "place") set (p, other, s, raw (p, ids::band (band, s)));
        set (p, band, "place", (float) (int) (midSide ? Placement::mid : Placement::left));
        set (p, other, "place", (float) (int) (midSide ? Placement::side : Placement::right));
        set (p, other, "used", 1.0f);
    }
    show (v, band);
    return true;
}

void toggle (StAgProcessor& p, int band)
{
    const bool on = isOn (p, ids::band (band, "on"));
    const EqStep step (p, on ? "Band off" : "Band on");
    set (p, band, "on", on ? 0.0f : 1.0f);
}

void invertGain (StAgProcessor& p, int band)
{
    const auto b = p.readBand (band);
    if (! st::dsp::eq::hasGain (b.shape) || std::abs (b.gain) < 0.005f) return;
    const EqStep step (p, "Invert gain");
    set (p, band, "gain", -b.gain);
}

void rangeMoved (StAgProcessor& p, int band) { if (! isOn (p, ids::band (band, "dyn_on"))) set (p, band, "dyn_on", 1.0f); }

float cutDb (float q, int slope) noexcept { return slopeToOrder (slope) < 2 ? -3.01f : 20.0f * std::log10 (q / 0.7071f) - 3.01f; }
float qForCutDb (float db) noexcept { return juce::jlimit (0.1f, 30.0f, 0.7071f * std::pow (10.0f, (db + 3.01f) / 20.0f)); }

//==============================================================================
juce::Path shapeGlyph (Shape s, juce::Rectangle<float> r)
{
    juce::Path p;
    const float x0 = r.getX(), x1 = r.getRight(), y0 = r.getY(), y1 = r.getBottom(), cx = r.getCentreX();
    auto X = [&] (float t) { return x0 + r.getWidth() * t; };
    switch (s)
    {
        case Shape::bell:
            p.startNewSubPath (x0, y1);
            p.cubicTo (X (0.26f), y1, X (0.3f), y0, cx, y0);
            p.cubicTo (X (0.7f), y0, X (0.74f), y1, x1, y1);
            break;
        case Shape::lowShelf:
            p.startNewSubPath (x0, y0);
            p.lineTo (X (0.28f), y0);
            p.cubicTo (cx, y0, cx, y1, X (0.72f), y1);
            p.lineTo (x1, y1);
            break;
        case Shape::highShelf:
            p.startNewSubPath (x0, y1);
            p.lineTo (X (0.28f), y1);
            p.cubicTo (cx, y1, cx, y0, X (0.72f), y0);
            p.lineTo (x1, y0);
            break;
        case Shape::lowCut:
            p.startNewSubPath (X (0.06f), y1);
            p.cubicTo (X (0.22f), y0, X (0.36f), y0, X (0.55f), y0);
            p.lineTo (x1, y0);
            break;
        case Shape::highCut:
            p.startNewSubPath (x0, y0);
            p.lineTo (X (0.45f), y0);
            p.cubicTo (X (0.64f), y0, X (0.78f), y0, X (0.94f), y1);
            break;
        case Shape::notch:
            p.startNewSubPath (x0, y0);
            p.lineTo (X (0.3f), y0);
            p.cubicTo (X (0.46f), y0, X (0.46f), y1, cx, y1);
            p.cubicTo (X (0.54f), y1, X (0.54f), y0, X (0.7f), y0);
            p.lineTo (x1, y0);
            break;
        case Shape::bandPass:
            p.startNewSubPath (X (0.06f), y1);
            p.cubicTo (X (0.36f), y1 - 1.0f, X (0.36f), y0, cx, y0);
            p.cubicTo (X (0.64f), y0, X (0.64f), y1 - 1.0f, X (0.94f), y1);
            break;
        case Shape::tiltShelf:
            p.startNewSubPath (x0, y1);
            p.cubicTo (X (0.4f), y1, X (0.6f), y0, x1, y0);
            break;
        case Shape::flatTilt:
        case Shape::allPass:
            p.startNewSubPath (x0, y1);
            p.lineTo (x1, y0);
            break;
    }
    return p;
}

void paintPlacement (juce::Graphics& g, Placement place, juce::Point<float> c, juce::Colour colour)
{
    g.setColour (colour);
    if (place == Placement::stereo)
    {
        for (float dx : { -1.65f, 1.65f }) g.drawEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (c.translated (dx, 0.0f)), 1.1f);
        return;
    }
    static const char* letters[] = { "", "L", "R", "M", "S" };
    const auto ring = juce::Rectangle<float> (11.6f, 11.6f).withCentre (c);
    g.drawEllipse (ring, 1.05f);
    g.setFont (st::fonts::bold (8.6f));
    g.drawText (letters[(int) place], ring.translated (0.1f, 0.0f), juce::Justification::centred, false);
}

namespace
{
    std::unique_ptr<juce::Drawable> menuIcon (const juce::Path& p, float stroke)
    {
        // a fixed frame of 24 x 24, so that every symbol keeps its proportions inside the menu
        auto comp = std::make_unique<juce::DrawableComposite>();
        auto frame = std::make_unique<juce::DrawablePath>();
        juce::Path box;
        box.addRectangle (0.0f, 0.0f, 24.0f, 24.0f);
        frame->setPath (box);
        frame->setFill (juce::Colours::transparentBlack);
        comp->addChild (std::move (frame));
        auto glyph = std::make_unique<juce::DrawablePath>();
        glyph->setPath (p);
        glyph->setFill (juce::Colours::transparentBlack);
        glyph->setStrokeFill (juce::Colours::black);
        glyph->setStrokeType (juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        comp->addChild (std::move (glyph));
        comp->resetBoundingBoxToContentArea();
        return comp;
    }

    /** One value of a band from a menu, as a step of its own. */
    std::function<void()> chooser (StAgProcessor& p, int band, const juce::String& suffix, float value, const juce::String& name)
    {
        return [&p, band, suffix, value, name]
        {
            const EqStep step (p, name);
            set (p, band, suffix, value);
        };
    }
}

juce::PopupMenu slopeMenu (StAgProcessor& p, int band)
{
    juce::PopupMenu m;
    const int now = choice (p, ids::band (band, "slope"));
    for (int i = 0; i < slopeNames.size(); ++i)
        m.addItem (juce::PopupMenu::Item (slopeNames[i]).setTicked (i == now).setAction (chooser (p, band, "slope", (float) i, "Slope")));
    return m;
}

juce::PopupMenu shapeMenu (StAgProcessor& p, int band, bool withSlope)
{
    juce::PopupMenu m;
    const int now = choice (p, ids::band (band, "shape"));
    for (int i = 0; i < shapeNames.size(); ++i)
        m.addItem (juce::PopupMenu::Item (shapeNames[i]).setTicked (i == now).setImage (menuIcon (shapeGlyph ((Shape) i, { 2.0f, 6.0f, 20.0f, 12.0f }), 1.8f))
                       .setAction (chooser (p, band, "shape", (float) i, "Shape")));
    if (withSlope && st::dsp::eq::hasSlope ((Shape) now))
    {
        m.addSeparator();
        m.addSubMenu ("Slope", slopeMenu (p, band));
    }
    return m;
}

juce::PopupMenu placementMenu (StAgProcessor& p, int band)
{
    static const char* letters[] = { "", "L", "R", "M", "S" };
    juce::PopupMenu m;
    const int now = choice (p, ids::band (band, "place"));
    for (int i = 0; i < placementNames.size(); ++i)
    {
        juce::Path icon;
        if (i == 0) icon = st::icons::path (st::icons::Icon::stereoLink);
        else
        {
            icon.addEllipse (3.0f, 3.0f, 18.0f, 18.0f);
            juce::GlyphArrangement text;
            text.addFittedText (st::fonts::medium (12.0f), letters[i], 6.0f, 5.0f, 12.0f, 14.0f, juce::Justification::centred, 1);
            juce::Path letter;
            text.createPath (letter);
            icon.addPath (letter);
        }
        m.addItem (juce::PopupMenu::Item (placementNames[i]).setTicked (i == now).setImage (menuIcon (icon, i == 0 ? 1.8f : 1.2f))
                       .setAction (chooser (p, band, "place", (float) i, "Stereo placement")));
    }
    return m;
}

juce::PopupMenu splitMenu (StAgProcessor& p, ViewState& v, int band)
{
    juce::PopupMenu m;
    const bool possible = canSplit (p, band);
    if (! possible)
        m.addSectionHeader (nextFree (p) < 0 ? "All eight bands are in use" : "Only a stereo band can be split");
    m.addItem (juce::PopupMenu::Item ("Split into Left and Right").setEnabled (possible).setAction ([&p, &v, band] { split (p, v, band, false); }));
    m.addItem (juce::PopupMenu::Item ("Split into Mid and Side").setEnabled (possible).setAction ([&p, &v, band] { split (p, v, band, true); }));
    return m;
}

juce::PopupMenu bandMenu (StAgProcessor& p, ViewState& v, int band, std::function<void()> type)
{
    const auto b = p.readBand (band);
    juce::PopupMenu m;
    m.addSectionHeader ("Band " + juce::String (band + 1));
    m.addSubMenu ("Shape", shapeMenu (p, band, false));
    if (st::dsp::eq::hasSlope (b.shape)) m.addSubMenu ("Slope", slopeMenu (p, band));
    m.addSubMenu ("Placement", placementMenu (p, band));
    if (st::dsp::eq::hasGain (b.shape))
    {
        juce::PopupMenu dyn;
        const bool moves = std::abs (b.dynRange) > 0.05f;
        if (! moves)
        {
            dyn.addItem (juce::PopupMenu::Item ("Turn Down When Loud").setAction ([&p, band] { const EqStep s (p, "Make dynamic"); set (p, band, "dyn_range", newRangeDb); set (p, band, "dyn_on", 1.0f); }));
            dyn.addItem (juce::PopupMenu::Item ("Turn Up When Loud").setAction ([&p, band] { const EqStep s (p, "Make dynamic"); set (p, band, "dyn_range", -newRangeDb); set (p, band, "dyn_on", 1.0f); }));
        }
        else dyn.addItem (juce::PopupMenu::Item ("Dynamics On").setTicked (b.dynOn).setAction (chooser (p, band, "dyn_on", b.dynOn ? 0.0f : 1.0f, b.dynOn ? "Dynamics off" : "Dynamics on")));
        const bool spectral = b.isSpectral();
        dyn.addItem (juce::PopupMenu::Item ("Spectral").setTicked (spectral).setAction ([&p, band, spectral, moves]
        {
            const EqStep s (p, spectral ? "Spectral off" : "Make spectral");
            if (! spectral && ! moves) set (p, band, "dyn_range", newRangeDb);
            if (! spectral) set (p, band, "dyn_on", 1.0f);
            set (p, band, "dyn_spectral", spectral ? 0.0f : 1.0f);
        }));
        if (moves) dyn.addItem (juce::PopupMenu::Item ("Clear Dynamics").setAction (chooser (p, band, "dyn_range", 0.0f, "Clear dynamics")));
        m.addSubMenu ("Dynamics", dyn);
    }
    m.addSeparator();
    if (type) m.addItem (juce::PopupMenu::Item ("Enter Value...").setAction (std::move (type)));
    if (st::dsp::eq::hasGain (b.shape)) m.addItem (juce::PopupMenu::Item ("Invert Gain").setAction ([&p, band] { invertGain (p, band); }));
    m.addItem (juce::PopupMenu::Item ("Band On").setTicked (b.on).setAction ([&p, band] { toggle (p, band); }));
    m.addSubMenu ("Split", splitMenu (p, v, band));
    m.addSeparator();
    m.addItem (juce::PopupMenu::Item ("Delete Band").setAction ([&p, band] { remove (p, band); }));
    return m;
}

} // namespace eqbands
} // namespace stag
