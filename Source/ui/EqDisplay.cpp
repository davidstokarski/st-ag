#include "EqDisplay.h"

namespace stag
{

namespace
{
    constexpr float handleReach = 11.0f, rangeApart = 18.0f;

    st::SpectrumAnalyzerOptions analyzerOptions()
    {
        st::SpectrumAnalyzerOptions o;
        o.nonConsuming = true;
        o.minHz = 18.0f;
        o.maxHz = 21000.0f;
        o.slopeDbPerOct = 3.6f;
        return o;
    }

    /** Value field: Return applies, Tab applies and goes to the next value, Escape cancels. */
    struct EntryField : juce::TextEditor
    {
        std::function<void()> onTab;
        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k == juce::KeyPress::tabKey) { if (onTab) onTab(); return true; }
            return juce::TextEditor::keyPressed (k);
        }
    };

    /** The room a handle needs, with the letter above it. */
    juce::Rectangle<int> boxAround (juce::Point<float> p) { return juce::Rectangle<int> (48, 48).withCentre (p.roundToInt()); }
    juce::Colour warm (float white = 0.2f) { return style::controlColour().interpolatedWith (juce::Colours::white, white); }
    /** A clean minus instead of the hyphen. */
    juce::String typeset (const juce::String& s) { return s.replaceCharacter ('-', (juce::juce_wchar) 0x2212); }
}

EqDisplay::EqDisplay (StAgProcessor& p, ViewState& v)
    : proc (p), view (v), before (p.preAnalyzer, analyzerOptions()), after (p.postAnalyzer, analyzerOptions()),
      history (p.getEngine().comp.history, 2048, 130.0f)
{
    setWantsKeyboardFocus (true);
    settings = proc.readSettings();
    front.snap (view.openCard() == ModuleId::eq ? 1.0f : 0.0f);
    profileTab.snap (view.profileTab() ? 1.0f : 0.0f);
    eqOn.snap (settings.eq.on ? 1.0f : 0.0f);
    for (int i = 0; i < limits::numBands; ++i)
        bands[(size_t) i].presence.snap (settings.eq.bands[(size_t) i].isActive() && settings.eq.manualOn ? 1.0f : 0.0f);
}

EqDisplay::~EqDisplay()
{
    letGo();
}

void EqDisplay::resized()
{
    const int n = (int) std::ceil ((float) getWidth() / sampleStep) + 1;
    hz.resize ((size_t) juce::jmax (2, n));
    for (size_t i = 0; i < hz.size(); ++i) hz[i] = juce::jlimit (20.0f, 20000.0f, hzForX (sampleStep * (float) i));
    for (auto& band : bands) band.known = false;
    profileKnown = false;
    for (auto* s : { &applied, &appliedTarget, &match, &heard, &main, &still, &far, &flat, &effectDb }) s->assign (hz.size(), 0.0f);
    for (auto& s : sums) s.assign (hz.size(), 0.0f);
    curvesChanged = curvesMoved = layerMoved = effectMoved = true;
    if (getWidth() > 0) updateCurves (0.0);
    refresh();
}

// 20 Hz .. 20 kHz over the width. 0 dB in the middle of the free height, 6 dB = 62 px (docs/design/1A)
float EqDisplay::xForHz (float f) const noexcept { return (float) getWidth() * std::log (f / 20.0f) / std::log (1000.0f); }
float EqDisplay::hzForX (float x) const noexcept { return 20.0f * std::pow (1000.0f, x / (float) juce::jmax (1, getWidth())); }
float EqDisplay::yForDb (float db) const noexcept { return (float) freeHeight * (0.503f - db * 0.03153f); }
float EqDisplay::dbForY (float y) const noexcept { return (0.503f - y / (float) freeHeight) / 0.03153f; }

void EqDisplay::refresh()
{
    raster.invalidate();
    repaint (0, 0, getWidth(), juce::roundToInt (tall()) + 1);       // the rest lies behind the cards and never changes
}

/** Only the spectrum (or the levels) and the curves over it: the picture is written ahead of being drawn, so that no more than
    the part that moves has to be drawn again. Not for ever, though: a window that is hidden is never drawn. */
void EqDisplay::repaintMoving (bool handlesToo)
{
    unseen = raster.wasShown() ? 0 : unseen + 1;
    if (! raster.isReady() || unseen > 3) { refresh(); return; }
    auto area = raster.movingArea();
    if (handlesToo) area = area.getUnion (handlesAt).getUnion (handleArea());
    render();
    repaint (area.getUnion (raster.movingArea()));
}

void EqDisplay::forgetPictures()
{
    raster.release();
    curvesMoved = layerMoved = effectMoved = true;
    for (auto* p : { &frequencies, &gains, &edgeNames[0], &edgeNames[1] }) p->release();
    for (auto& p : handlePictures) p.release();
}

float EqDisplay::sampleAt (const Samples& s, float x) const noexcept
{
    if (s.size() < 2) return 0.0f;
    const float at = juce::jlimit (0.0f, (float) s.size() - 1.001f, x / sampleStep);
    const size_t k = (size_t) at;
    const float f = at - (float) k, p0 = s[k > 0 ? k - 1 : 0], p1 = s[k], p2 = s[k + 1], p3 = s[juce::jmin (k + 2, s.size() - 1)];
    return p1 + 0.5f * f * (p2 - p0 + f * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + f * (3.0f * (p1 - p2) + p3 - p0)));
}

float EqDisplay::heardDb (float f) const noexcept { return sampleAt (main, xForHz (f)); }
float EqDisplay::profileDb (float f) const noexcept { return sampleAt (applied, xForHz (f)) * profileIn.current; }

juce::Point<float> EqDisplay::handle (int i) const noexcept
{
    const auto& band = bands[(size_t) i];
    const float x = xForHz (band.params.freq);
    // the selected band's handle stays where you put it, the others ride on the line
    const bool movable = i == selected && band.params.isDynamic() && band.presence.target > 0.5f;
    const auto place = band.params.place;
    const auto& line = movable ? still : sums[place == Placement::stereo ? (size_t) mainSum : (size_t) place];
    float db = sampleAt (line, x);
    if (band.params.shape == Shape::notch && band.live.size() == hz.size()) db -= band.presence.current * sampleAt (band.live, x);      // over its gap, not down in it
    // always in reach: never behind the open card
    return { juce::jlimit (4.0f, (float) getWidth() - 4.0f, x), juce::jlimit (30.0f, handleBottom(), yForDb (juce::jlimit (-40.0f, 40.0f, db))) };
}

int EqDisplay::bandAt (juce::Point<float> p) const
{
    int best = -1;
    float nearest = handleReach;
    for (int i = 0; i < limits::numBands; ++i)
    {
        if (! settings.eq.bands[(size_t) i].used) continue;
        const float d = handle (i).getDistanceFrom (p) - (i == selected ? 2.0f : 0.0f);      // the selected one wins when two lie on each other
        if (d < nearest) { nearest = d; best = i; }
    }
    return best;
}

juce::Point<float> EqDisplay::rangeMarker() const noexcept
{
    if (selected < 0 || ! bands[(size_t) selected].params.isDynamic() || areaIn.target < 0.5f) return { -100.0f, -100.0f };
    const auto& p = bands[(size_t) selected].params;
    const float x = xForHz (p.freq), dot = handle (selected).y, side = p.dynRange < 0.0f ? 1.0f : -1.0f;
    // a small range ends under the handle of the band: its marker stays far enough away to be taken, and never behind the open card
    const float y = juce::jlimit (16.0f, handleBottom(), dot + side * juce::jmax (rangeApart, side * (yForDb (sampleAt (far, x)) - dot)));
    return { x, std::abs (y - dot) < rangeApart - 0.1f ? dot - side * rangeApart : y };
}

//==============================================================================
/** Works out what has changed. Returns true when a curve is different from the last frame. */
bool EqDisplay::updateCurves (double dt)
{
    settings = proc.readSettings();
    const auto& eq = settings.eq;
    const double rate = proc.getSampleRateOrDefault();
    auto& engine = proc.getEngine().eq;
    bool changed = curvesChanged;
    curvesChanged = false;
    if (! juce::exactlyEqual (rate, sampleRate) || ! juce::exactlyEqual (eq.scale, bandScale))
    {
        for (auto& band : bands) band.known = false;
        profileKnown = profileKnown && juce::exactlyEqual (rate, sampleRate);
        sampleRate = rate;
        bandScale = eq.scale;
    }
    const size_t n = hz.size();
    const int now = view.band();
    if (now != selected) { selected = now; changed = true; }

    for (int i = 0; i < limits::numBands; ++i)
    {
        auto& band = bands[(size_t) i];
        const auto& p = eq.bands[(size_t) i];
        const bool there = p.isActive() && eq.manualOn;
        band.presence.setTarget (there ? 1.0f : 0.0f);
        if (dt <= 0.0) band.presence.snap (band.presence.target);
        else if (band.presence.tick (dt, 22.0f)) changed = true;
        if (! there)
        {
            // leaves with the shape it had
            if (! (band.params == p)) { if (p.used || band.presence.current <= 0.0f) { band.params = p; band.known = false; } changed = true; }
            if (band.presence.current > 0.0f || ! p.used) continue;
        }
        const bool fresh = ! band.known || ! (band.params == p);
        if (fresh)
        {
            const bool first = ! band.known;
            band.params = p;
            band.known = true;
            band.still.resize (n);
            for (size_t k = 0; k < n; ++k) band.still[k] = Eq::bandDb (p, eq.scale, 0.0f, rate, hz[k]);
            if (first) band.live = band.still;
            changed = true;
        }
        if (p.isDynamic())
        {
            if (fresh || band.far.size() != n)
            {
                band.far.resize (n);
                for (size_t k = 0; k < n; ++k) band.far[k] = Eq::bandDb (p, eq.scale, p.dynRange, rate, hz[k]);
            }
            const float glide = 1.0f - std::exp (-30.0f * (float) dt);
            if (p.isSpectral())
            {
                band.spectral.resize (n, 0.0f);
                float most = 0.0f;
                for (size_t k = 0; k < n; ++k)
                {
                    const float move = (engine.spectralDb (i, hz[k]) - band.spectral[k]) * glide;
                    band.spectral[k] += move;
                    most = juce::jmax (most, std::abs (move));
                }
                if (fresh || most > 0.004f)
                {
                    band.live.resize (n);
                    // each frequency moves by its own share of the way to the end of the range
                    for (size_t k = 0; k < n; ++k) band.live[k] = band.still[k] + (band.far[k] - band.still[k]) * juce::jlimit (0.0f, 1.0f, band.spectral[k] / p.dynRange);
                    changed = true;
                }
            }
            else
            {
                const float was = band.dynamics, wanted = engine.dynamicDb (i);
                band.dynamics = std::abs (wanted - was) < 0.005f ? wanted : was + (wanted - was) * glide;
                if (fresh || std::abs (band.dynamics - was) > 0.003f)
                {
                    band.live.resize (n);
                    for (size_t k = 0; k < n; ++k) band.live[k] = Eq::bandDb (p, eq.scale, band.dynamics, rate, hz[k]);
                    changed = true;
                }
            }
        }
        else if (fresh) { band.dynamics = 0.0f; band.live = band.still; }
    }

    // the profile: what is applied glides to its new shape
    const bool bandsChanged = std::exchange (changed, false);
    const bool known = engine.profile.hasMeasured();
    const auto learned = engine.profile.measured();
    if (! profileKnown || known != measuredKnown || learned != measured || ! (eq.profile == profile))
    {
        const bool first = ! profileKnown;
        profileKnown = true;
        measuredKnown = known;
        measured = learned;
        profile = eq.profile;
        if (known && eq.profile.on)
            for (size_t k = 0; k < n; ++k) appliedTarget[k] = Profile::appliedDb (measured, true, profile, hz[k]);
        if (known)
            for (size_t k = 0; k < n; ++k) match[k] = Profile::rawDb (measured, profile.target, hz[k]);
        if (first || profileIn.current <= 0.001f) applied = appliedTarget;
        changed = true;
    }
    const float toward = dt <= 0.0 ? 1.0f : 1.0f - std::exp (-16.0f * (float) dt);
    float most = 0.0f;
    for (size_t k = 0; k < n; ++k)
    {
        const float d = appliedTarget[k] - applied[k];
        most = juce::jmax (most, std::abs (d));
        applied[k] = std::abs (d) < 0.002f ? appliedTarget[k] : applied[k] + d * toward;
    }
    changed = changed || most > 0.0f;
    profileIn.setTarget (known && eq.profile.on ? 1.0f : 0.0f);
    matchIn.setTarget (known ? 1.0f : 0.0f);
    if (dt <= 0.0) { profileIn.snap (profileIn.target); matchIn.snap (matchIn.target); }
    else { changed = profileIn.tick (dt, 12.0f) || changed; changed = matchIn.tick (dt, 12.0f) || changed; }

    layerMoved = layerMoved || changed;
    if (changed || bandsChanged) { addUp(); curvesMoved = true; }
    return changed || bandsChanged;
}

/** The lines: profile plus every band, per placement. */
void EqDisplay::addUp()
{
    const size_t n = hz.size();
    sumShown.fill (false);
    for (auto& band : bands)
    {
        const auto place = band.params.place;
        if (! band.params.used || place == Placement::stereo) continue;
        const bool sides = place == Placement::left || place == Placement::right;
        sumShown[(size_t) (sides ? Placement::left : Placement::mid)] = sumShown[(size_t) (sides ? Placement::right : Placement::side)] = true;
    }
    sumShown[0] = std::none_of (sumShown.begin(), sumShown.end(), [] (bool x) { return x; });
    const auto own = selected >= 0 ? bands[(size_t) selected].params.place : Placement::stereo;
    mainSum = own != Placement::stereo ? (int) own : (int) (std::find (sumShown.begin(), sumShown.end(), true) - sumShown.begin());

    for (int s = 0; s < 5; ++s)
    {
        auto& sum = sums[(size_t) s];
        for (size_t k = 0; k < n; ++k) sum[k] = applied[k] * profileIn.current;
        for (auto& band : bands)
        {
            const float part = band.presence.current;
            if (part <= 0.0f || band.live.size() != n || (band.params.place != Placement::stereo && (int) band.params.place != s)) continue;
            for (size_t k = 0; k < n; ++k) sum[k] += part * band.live[k];
        }
    }
    main = sums[(size_t) mainSum];
    still = far = main;
    if (selected >= 0)
        if (const auto& band = bands[(size_t) selected]; band.params.isDynamic() && band.far.size() == n && band.live.size() == n)
            for (size_t k = 0; k < n; ++k)
            {
                still[k] += band.presence.current * (band.still[k] - band.live[k]);
                far[k] += band.presence.current * (band.far[k] - band.live[k]);
            }
}

void EqDisplay::tick (double dt)
{
    if (getWidth() <= 0) return;
    bool moves = after.update (dt);
    moves = before.update (dt) || moves;
    if (effect == ModuleId::compress && effectIn.current >= 1.0f) moves = false;      // the levels are there instead of the spectrum
    const bool curves = updateCurves (dt);
    const auto changes = updateEffect (dt);
    bool all = changes.all;

    const bool dynamic = selected >= 0 && bands[(size_t) selected].params.isDynamic() && bands[(size_t) selected].presence.target > 0.5f;
    front.setTarget (view.openCard() == ModuleId::eq ? 1.0f : 0.0f);
    profileTab.setTarget (view.profileTab() ? 1.0f : 0.0f);
    listenIn.setTarget (proc.getEngine().eq.profile.isAnalysing() ? 1.0f : 0.0f);
    eqOn.setTarget (settings.eq.on ? 1.0f : 0.0f);
    areaIn.setTarget (dynamic ? 1.0f : 0.0f);
    for (auto* x : { &front, &profileTab, &listenIn, &eqOn, &areaIn }) all = x->tick (dt, 12.0f) || all;

    if (wheelBand >= 0 && (wheelLeft -= dt) <= 0.0) { wheelBand = -1; all = true; }
    if (hintLeft > 0.0 && (hintLeft -= dt) <= 0.0) hintIn.setTarget (0.0f);
    all = hintIn.tick (dt, 10.0f) || all;
    const bool followed = curves && (hover >= 0 || dragged >= 0 || wheelBand >= 0);         // the readout beside a handle
    if (all || followed) refresh();
    else if (moves || curves || changes.moves) repaintMoving (curves);
}

//==============================================================================
juce::String EqDisplay::getTooltip()
{
    if (drag != Drag::none || entry != nullptr) return {};
    const juce::String cmd (st::platform::kCmdKey);
    if (hoverRange) return "Dynamic range: how far the band moves with the level. Drag it up or down (Shift = fine), double-click types it, " + cmd + "-click clears it";
    if (hover < 0) return {};
    const auto shape = settings.eq.bands[(size_t) hover].shape;
    return "Drag to move the band (Shift = fine), wheel for " + juce::String (eqbands::isCut (shape) ? "the slope" : "Q")
           + (st::dsp::eq::hasGain (shape) ? ", Shift-" + cmd + "-click inverts the gain, " : ", ") + "double-click types a value, right-click for more";
}

void EqDisplay::mouseMove (const juce::MouseEvent& e)
{
    if (e.eventComponent != this || wheelTurn.isResting (e)) return;
    const int h = bandAt (e.position);
    const bool r = h < 0 && rangeMarker().getDistanceFrom (e.position) < 11.0f;
    if (h == hover && r == hoverRange) return;
    hover = h;
    hoverRange = r;
    setMouseCursor (h >= 0 ? juce::MouseCursor::PointingHandCursor : r ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    refresh();
}

void EqDisplay::mouseExit (const juce::MouseEvent& e)
{
    if (e.eventComponent != this || drag != Drag::none || (hover < 0 && ! hoverRange)) return;
    hover = -1;
    hoverRange = false;
    refresh();
}

void EqDisplay::hold (int band, std::initializer_list<const char*> suffixes)
{
    letGo();
    int i = 0;
    for (auto* s : suffixes) { held[i] = &proc.param (ids::band (band, s)); held[i++]->beginChangeGesture(); }
    dragged = band;
}

void EqDisplay::letGo()
{
    bool any = false;
    for (auto& h : held) if (h != nullptr) { h->endChangeGesture(); h = nullptr; any = true; }
    dragged = -1;
    if (any) proc.apvts.copyState();                    // the step is complete
}

void EqDisplay::setHeld (int band, const char* suffix, float plain)
{
    auto& p = proc.param (ids::band (band, suffix));
    const float v = juce::jlimit (0.0f, 1.0f, p.convertTo0to1 (p.getNormalisableRange().getRange().clipValue (plain)));
    if (! juce::approximatelyEqual (v, p.getValue())) p.setValueNotifyingHost (v);
}

void EqDisplay::beginBandDrag (int band, bool newStep)
{
    if (newStep) { const EqStep undoStep (proc, "Move band " + juce::String (band + 1)); }
    start = proc.readBand (band);
    const bool gains = st::dsp::eq::hasGain (start.shape);
    hold (band, { "freq", gains ? "gain" : "q" });
    drag = Drag::band;
    axisFree = true;
    axisX = axisY = true;
}

void EqDisplay::dragBand (const juce::MouseEvent& e, juce::Point<float> way)
{
    if (e.mods.isAltDown())
    {
        // Alt: along one axis only, the one you started on
        if (axisFree && e.position.getDistanceFrom (pressed) > 4.0f)
        {
            axisX = std::abs (e.position.x - pressed.x) >= std::abs (e.position.y - pressed.y);
            axisY = ! axisX;
            axisFree = false;
        }
    }
    else axisFree = axisX = axisY = true;

    const int band = dragged;
    const float x = axisX ? way.x : 0.0f, y = axisY ? way.y : 0.0f, db = dbForY (y) - dbForY (0.0f);
    setHeld (band, "freq", start.freq * std::pow (1000.0f, x / (float) juce::jmax (1, getWidth())));
    if (st::dsp::eq::hasGain (start.shape)) setHeld (band, "gain", start.gain + db / scaleOfGains() * (start.shape == Shape::tiltShelf ? 2.0f : 1.0f));
    else if (! eqbands::isCut (start.shape)) setHeld (band, "q", start.q * std::exp2 (-y / st::feel::pixelsPerOctave));
    else if (slopeToOrder (start.slope) >= 2) setHeld (band, "q", eqbands::qForCutDb (eqbands::cutDb (start.q, start.slope) + db));
}

/** Brings the curves up to date between two frames; the next frame still draws them. */
void EqDisplay::catchUp()
{
    updateCurves (0.001);
    curvesChanged = true;
}

void EqDisplay::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent != this) return;
    if (isShowing()) grabKeyboardFocus();
    if (entry != nullptr) commitEntry (true, false);
    st::WheelTurn::endAny();
    wheelBand = -1;
    catchUp();
    pressed = e.position;
    trail.begin (e);
    const int h = bandAt (e.position);

    if (e.mods.isPopupMenu())
    {
        if (h >= 0)
        {
            eqbands::show (view, h);
            st::showMenu (eqbands::bandMenu (proc, view, h, [safe = juce::Component::SafePointer<EqDisplay> (this), h] { if (safe != nullptr) safe->typeValue (h); }), nullptr, {}, true);
            return;
        }
        juce::PopupMenu m;
        const bool room = eqbands::nextFree (proc) >= 0;
        const float f = hzForX (e.position.x), db = dbForY (e.position.y) - heardDb (f);
        m.addItem (juce::PopupMenu::Item (room ? "Add Band Here" : "All eight bands are in use").setEnabled (room)
                       .setAction ([safe = juce::Component::SafePointer<EqDisplay> (this), f, db] { if (safe != nullptr) eqbands::add (safe->proc, safe->view, eqbands::forPlace (f, db / safe->scaleOfGains())); }));
        m.addSeparator();
        m.addItem (juce::PopupMenu::Item ("Delete All Bands").setEnabled (eqbands::count (proc) > 0).setAction ([&p = proc]
        {
            const EqStep undoStep (p, "Delete all bands");
            for (int index : eqbands::inOrder (p)) for (auto& s : ids::bandSuffixes) if (auto& prm = p.param (ids::band (index, s)); true) prm.setValueNotifyingHost (prm.getDefaultValue());
        }));
        st::showMenu (m, nullptr, {}, true);
        return;
    }

    if (h >= 0)
    {
        if (e.mods.isCommandDown() && e.mods.isShiftDown())
        {
            eqbands::show (view, h);
            eqbands::invertGain (proc, h);
            return;
        }
        if (e.mods.isCommandDown())
        {
            // back to nothing: no gain, or the flat corner of a cut
            const auto p = proc.readBand (h);
            eqbands::show (view, h);
            const EqStep undoStep (proc, st::dsp::eq::hasGain (p.shape) ? "Reset gain" : "Reset Q");
            if (st::dsp::eq::hasGain (p.shape)) eqbands::set (proc, h, "gain", 0.0f);
            else eqbands::set (proc, h, "q", p.shape == Shape::bell ? 1.0f : 0.7071f);
            return;
        }
        eqbands::show (view, h);
        catchUp();
        pendingToggle = e.mods.isAltDown() ? h : -1;
        beginBandDrag (h, true);
        refresh();
        return;
    }
    if (rangeMarker().getDistanceFrom (e.position) < 11.0f)
    {
        const int band = selected;
        if (e.mods.isCommandDown() || e.mods.isAltDown())
        {
            const EqStep undoStep (proc, "Clear dynamics");
            eqbands::set (proc, band, "dyn_range", 0.0f);
            return;
        }
        { const EqStep undoStep (proc, "Dynamic range"); }
        start = proc.readBand (band);
        hold (band, { "dyn_range" });
        drag = Drag::range;
        return;
    }
    if (e.position.y < lineBottom()) drag = Drag::fresh;
}

void EqDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::none) return;
    const auto way = trail.move (e);
    if (drag == Drag::fresh && e.position.getDistanceFrom (pressed) > 3.0f)
    {
        // pulled out of the line or the empty space: a new band, in one step with this drag
        drag = Drag::none;
        const float f = hzForX (pressed.x), line = heardDb (f), off = dbForY (pressed.y) - line;
        const bool onLine = std::abs (pressed.y - yForDb (line)) < 8.0f;
        const int band = eqbands::add (proc, view, eqbands::forPlace (f, onLine ? 0.0f : off / scaleOfGains()));
        if (band < 0) { say ("All eight bands are in use", pressed); return; }
        catchUp();
        beginBandDrag (band, false);
    }
    if (drag == Drag::band)
    {
        if (pendingToggle >= 0 && e.position.getDistanceFrom (pressed) > 3.0f) pendingToggle = -1;
        if (pendingToggle < 0) dragBand (e, way);
    }
    else if (drag == Drag::range)
    {
        const float db = (dbForY (way.y) - dbForY (0.0f)) / scaleOfGains();
        setHeld (dragged, "dyn_range", start.dynRange + db * (start.shape == Shape::tiltShelf ? 2.0f : 1.0f));
    }
}

void EqDisplay::mouseUp (const juce::MouseEvent& e)
{
    const auto was = std::exchange (drag, Drag::none);
    const int band = dragged;
    letGo();
    if (pendingToggle >= 0)
    {
        eqbands::toggle (proc, pendingToggle);
        pendingToggle = -1;
    }
    else if (was == Drag::fresh && e.getNumberOfClicks() < 2 && view.openCard() == ModuleId::eq) view.setBand (-1);      // a click beside everything lets go of the band
    if (was != Drag::none && band >= 0) hover = bandAt (e.position);
    if (was != Drag::none) refresh();
}

void EqDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.eventComponent != this || e.mods.isAnyModifierKeyDown() || e.mods.isPopupMenu()) return;
    drag = Drag::none;
    letGo();
    if (const int h = bandAt (e.position); h >= 0) { eqbands::show (view, h); typeValue (h); return; }
    if (rangeMarker().getDistanceFrom (e.position) < 11.0f) { typeValue (selected, 3); return; }
    if (e.position.y >= lineBottom()) return;
    const float f = hzForX (e.position.x), line = heardDb (f);
    const bool onLine = std::abs (e.position.y - yForDb (line)) < 8.0f;
    if (eqbands::add (proc, view, eqbands::forPlace (f, onLine ? 0.0f : (dbForY (e.position.y) - line) / scaleOfGains())) < 0)
        say ("All eight bands are in use", e.position);
}

void EqDisplay::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! wheelTurn.goesOn (e) || (wheelBand >= 0 && ! isOn (proc, ids::band (wheelBand, "used")))) wheelBand = -1;
    const int over = wheelBand >= 0 ? wheelBand : bandAt (e.position), band = over >= 0 ? over : view.openCard() == ModuleId::eq && ! view.profileTab() ? view.band() : -1;
    if (band < 0 || drag != Drag::none) { juce::Component::mouseWheelMove (e, w); return; }
    if (w.isInertial) return;
    if (entry != nullptr) commitEntry (true, false);                // what was typed comes before the wheel
    // plain: Q, of cuts the slope (Shift: their Q); Alt: the dynamic range; Cmd: the gain
    const auto shape = proc.readBand (band).shape;
    const bool gains = st::dsp::eq::hasGain (shape);
    const char* suffix = gains && e.mods.isAltDown() ? "dyn_range" : gains && e.mods.isCommandDown() ? "gain" : eqbands::isCut (shape) && ! e.mods.isShiftDown() ? "slope" : "q";
    if (wheelTurn.turn (proc.param (ids::band (band, suffix)), &proc.undoManager, e, w) && gains && e.mods.isAltDown()) eqbands::rangeMoved (proc, band);
    wheelBand = band;
    wheelLeft = 0.6;
}

bool EqDisplay::keyPressed (const juce::KeyPress& key)
{
    const int band = view.band();
    if (band < 0) return false;
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) { eqbands::remove (proc, band); return true; }
    if (key == juce::KeyPress::escapeKey) { view.setBand (-1); return true; }
    return false;
}

//==============================================================================
void EqDisplay::typeValue (int band, int field)
{
    if (! isOn (proc, ids::band (band, "used"))) return;
    const auto p = proc.readBand (band);
    if (field == 1 && ! st::dsp::eq::hasGain (p.shape)) field = 2;
    auto field_ = std::make_unique<EntryField>();
    field_->onTab = [this] { commitEntry (true, true); };
    entry = std::move (field_);
    entryBand = band;
    entryField = field;
    const auto& t = st::Theme::get();
    entry->setFont (st::fonts::semibold (12.0f));
    entry->setJustification (juce::Justification::centred);
    entry->setColour (juce::TextEditor::backgroundColourId, t.bg1);
    entry->setColour (juce::TextEditor::textColourId, t.text);
    entry->setColour (juce::TextEditor::outlineColourId, style::controlColour().withAlpha (0.5f));
    entry->setColour (juce::TextEditor::focusedOutlineColourId, style::controlColour().withAlpha (0.8f));
    entry->setText (field == 0 ? st::params::formatHz (p.freq) : field == 1 ? st::params::formatDb (p.gain) : field == 2 ? "Q " + juce::String (p.q, 2) : st::params::formatDb (p.dynRange), false);
    entryShown = entry->getText();
    const auto at = field == 3 ? rangeMarker() : handle (band);
    const float y = at.y > 60.0f ? at.y - 34.0f : at.y + 34.0f;
    entry->setBounds (juce::Rectangle<int> (92, 22).withCentre ({ juce::jlimit (50, getWidth() - 50, juce::roundToInt (at.x)), juce::roundToInt (y) }));
    entry->onReturnKey = [this] { commitEntry (true, false); };
    entry->onEscapeKey = [this] { commitEntry (false, false); };
    entry->onFocusLost = [this] { commitEntry (true, false); };
    addAndMakeVisible (*entry);
    if (entry->isShowing()) entry->grabKeyboardFocus();
    entry->selectAll();
    refresh();
}

void EqDisplay::commitEntry (bool apply, bool next)
{
    if (entry == nullptr) return;
    const auto text = entry->getText();
    const int band = entryBand, field = entryField;
    // put away now, so that nothing applies it twice, but deleted later: this may be one of its own callbacks
    entry->onFocusLost = nullptr;
    entry->setVisible (false);
    retired = std::move (entry);
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<EqDisplay> (this)] { if (safe != nullptr) safe->retired.reset(); });
    if (apply && text != entryShown && text.containsAnyOf ("0123456789"))
    {
        static constexpr const char* suffixes[] = { "freq", "gain", "q", "dyn_range" };
        static constexpr const char* names[] = { "Frequency", "Gain", "Q", "Dynamic range" };
        const float v = field == 0 ? st::params::parseHz (text) : field == 2 ? st::params::plainNumbers (text).retainCharacters (".0123456789").getFloatValue() : st::params::parseDb (text.replaceCharacter ((juce::juce_wchar) 0x2212, '-'));
        if (field == 1 || field == 3 || v > 0.0f)
        {
            const EqStep undoStep (proc, names[field]);
            eqbands::set (proc, band, suffixes[field], v);
        }
    }
    if (next && field < 3)
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<EqDisplay> (this), band, field] { if (safe != nullptr) { safe->catchUp(); safe->typeValue (band, (field + 1) % 3); } });
    refresh();
}

void EqDisplay::say (const juce::String& text, juce::Point<float> at)
{
    hintText = text;
    hintAt = at;
    hintLeft = 2.2;
    hintIn.setTarget (1.0f);
    refresh();
}

//==============================================================================
void EqDisplay::paint (juce::Graphics& g)
{
    if (getWidth() <= 0 || freeHeight < 60) return;
    if (raster.begin (g, *this, tall())) render();
    raster.draw (g);
    paintScales (g);
    paintEffectMarks (g);
    paintRange (g);
    paintHandles (g);
    paintReadout (g);
    paintHint (g);
}

/** The numbers: frequencies along the top, gains on the right (levels while the compressor's picture is there). */
void EqDisplay::paintScales (juce::Graphics& g)
{
    const float levels = effect == ModuleId::compress ? smoothstep (effectIn.current) : 0.0f;
    const auto ink = st::Theme::get().textFaint;
    const auto font = st::fonts::medium (10.9f);
    auto write = [ink] (juce::Graphics& into, const juce::String& text, juce::Rectangle<float> r, juce::Justification just, float alpha)
    {
        into.setColour (ink.withMultipliedAlpha (alpha));
        into.drawText (text, r, just, false);
    };
    const StillPicture::Key key { { levels, (float) freeHeight }, {} };
    if (levels < 1.0f)
        frequencies.paint (g, *this, { 0, 5, getWidth(), 16 }, key, [&] (juce::Graphics& into)
        {
            into.setFont (font);
            for (int f : { 50, 100, 200, 500, 1000, 2000, 5000, 10000 })
                write (into, f < 1000 ? juce::String (f) : juce::String (f / 1000) + "k", juce::Rectangle<float> (40.0f, 14.0f).withCentre ({ xForHz ((float) f), 12.9f }), juce::Justification::centred, 1.0f - levels);
        });
    gains.paint (g, *this, { getWidth() - 56, 22, 56, freeHeight - 22 }, key, [&] (juce::Graphics& into)
    {
        into.setFont (font);
        const float right = (float) getWidth() - 14.0f;
        if (levels < 1.0f)
            for (int db : { 12, 6, -6 })
                write (into, typeset ((db > 0 ? "+" : "") + juce::String (db)), juce::Rectangle<float> (40.0f, 14.0f).withCentre ({ right - 20.0f, yForDb ((float) db) }), juce::Justification::centredRight, 1.0f - levels);
        if (levels > 0.0f)
            for (int db : { 0, -12, -24, -36, -48 })
                write (into, typeset (juce::String (db)), juce::Rectangle<float> (40.0f, 14.0f).withCentre ({ right - 20.0f, levelY ((float) db) }), juce::Justification::centredRight, levels);
    });
}

void EqDisplay::paintRange (juce::Graphics& g)
{
    const auto at = rangeMarker();
    const float alpha = smoothstep (areaIn.current) * front.current * (1.0f - profileTab.current) * (0.4f + 0.6f * eqOn.current);
    if (at.x < 0.0f || alpha < 0.01f) return;
    const bool lit = hoverRange || drag == Drag::range;
    g.setColour (warm (lit ? 0.7f : 0.25f).withAlpha (alpha));
    juce::Path arrows;
    arrows.addTriangle (at.x - 3.4f, at.y - 2.9f, at.x + 3.4f, at.y - 2.9f, at.x, at.y - 7.4f);
    arrows.addTriangle (at.x - 3.4f, at.y + 2.9f, at.x + 3.4f, at.y + 2.9f, at.x, at.y + 7.4f);
    g.fillPath (arrows);
}

void EqDisplay::paintHandles (juce::Graphics& g)
{
    const float tab = profileTab.current, in = front.current, life = 0.45f + 0.55f * eqOn.current;
    const float lit = in * (1.0f - tab);                  // 1: the manual bands are being edited
    const float r = 3.5f + 1.1f * lit + 0.4f * (1.0f - in) * (1.0f - tab);
    const float strength = (0.62f + 0.38f * lit) * life;
    const auto line = warm();
    const auto dark = st::Theme::get().bg0;
    auto draw = [&] (int i)
    {
        const auto& p = settings.eq.bands[(size_t) i];
        const auto at = handle (i);
        const bool chosen = i == selected, hot = i == hover || i == dragged;
        const float alpha = strength * (p.on && settings.eq.manualOn ? 1.0f : 0.5f);
        const float pick = chosen ? lit : 0.0f;
        const float size = r + (hot ? 0.8f : 0.0f) + 1.7f * pick;
        const StillPicture::Key key { { at.x, at.y, alpha, pick, size, lit, hot ? 1.0f : 0.0f, chosen ? 1.0f : 0.0f, p.on ? 1.0f : 0.0f, (float) p.place }, {} };
        handlePictures[(size_t) i].paint (g, *this, boxAround (at), key, [&] (juce::Graphics& into)
        {
            auto circle = [at] (float radius) { return juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (at); };
            if (pick > 0.01f)
            {
                into.setColour (line.withAlpha (0.27f * pick * alpha));
                into.fillEllipse (circle (11.6f));
            }
            else if (hot)
            {
                into.setColour (line.withAlpha (0.13f * alpha));
                into.fillEllipse (circle (9.6f));
            }
            into.setColour (dark.interpolatedWith (line.interpolatedWith (juce::Colours::white, 0.12f), pick * (p.on ? 1.0f : 0.3f)));
            into.fillEllipse (circle (size));
            into.setColour (line.interpolatedWith (juce::Colours::white, hot || chosen ? 0.6f * juce::jmax (pick, hot ? 1.0f : 0.0f) : 0.0f).withAlpha (alpha));
            into.drawEllipse (circle (size), 1.0f + 0.35f * lit);
            if (p.place != Placement::stereo)
            {
                into.setFont (st::fonts::semibold (9.6f));
                into.setColour (line.withAlpha (0.85f * alpha));
                into.drawText (placementNames[(int) p.place].substring (0, 1), circle (6.0f).translated (0.0f, at.y > 40.0f ? -15.5f : 15.5f), juce::Justification::centred, false);
            }
        });
    };
    for (int i = 0; i < limits::numBands; ++i) if (settings.eq.bands[(size_t) i].used && i != selected) draw (i);
    if (selected >= 0) draw (selected);
    handlesAt = handleArea();
}

/** All handles with their letters, and the marker of the dynamic range. */
juce::Rectangle<int> EqDisplay::handleArea() const
{
    juce::Rectangle<int> r;
    for (int i = 0; i < limits::numBands; ++i) if (settings.eq.bands[(size_t) i].used) r = r.getUnion (boxAround (handle (i)));
    if (const auto at = rangeMarker(); at.x >= 0.0f) r = r.getUnion (boxAround (at));
    return r;
}

void EqDisplay::paintReadout (juce::Graphics& g)
{
    const int i = dragged >= 0 && drag != Drag::none ? dragged : wheelBand >= 0 ? wheelBand : hover;
    if (i < 0 || entry != nullptr || ! settings.eq.bands[(size_t) i].used) return;
    const auto& t = st::Theme::get();
    const auto& p = settings.eq.bands[(size_t) i];
    juce::StringArray parts { st::params::formatHz (p.freq) };
    if (drag == Drag::range) parts = { "Range " + typeset (st::params::formatDb (p.dynRange)) };
    else
    {
        if (st::dsp::eq::hasGain (p.shape)) parts.add (typeset (st::params::formatDb (p.gain)));
        else if (eqbands::isCut (p.shape)) parts.add (slopeNames[p.slope]);
        parts.add ("Q " + juce::String (p.q, 2));
    }
    const auto font = st::fonts::semibold (11.2f);
    constexpr float gap = 9.0f;
    float w = 18.0f + gap * (float) (parts.size() - 1);
    for (auto& s : parts) w += st::fonts::stringWidth (font, s);
    const auto at = drag == Drag::range ? rangeMarker() : handle (i);
    const float y = at.y > 62.0f ? at.y - 29.0f : at.y + 29.0f;
    auto box = juce::Rectangle<float> (w, 20.0f).withCentre ({ at.x, y });
    box.setX (juce::jlimit (6.0f, (float) getWidth() - 6.0f - w, box.getX()));
    g.setColour (t.bg1.withAlpha (0.93f));
    g.fillRoundedRectangle (box, 10.0f);
    g.setColour (juce::Colours::white.withAlpha (0.1f));
    g.drawRoundedRectangle (box.reduced (0.35f), 9.65f, 0.7f);
    g.setFont (font);
    float x = box.getX() + 9.0f;
    for (int k = 0; k < parts.size(); ++k)
    {
        const float wide = st::fonts::stringWidth (font, parts[k]);
        g.setColour (k == 0 ? t.text : t.textDim);
        g.drawText (parts[k], juce::Rectangle<float> (x, box.getY(), wide + 2.0f, box.getHeight()), juce::Justification::centredLeft, false);
        x += wide + gap;
    }
}

void EqDisplay::paintHint (juce::Graphics& g)
{
    const float alpha = smoothstep (hintIn.current);
    if (alpha < 0.01f) return;
    const auto& t = st::Theme::get();
    const auto font = st::fonts::semibold (11.2f);
    const float w = st::fonts::stringWidth (font, hintText) + 24.0f;
    auto box = juce::Rectangle<float> (w, 22.0f).withCentre ({ hintAt.x, hintAt.y > 50.0f ? hintAt.y - 22.0f : hintAt.y + 22.0f });
    box.setX (juce::jlimit (6.0f, (float) getWidth() - 6.0f - w, box.getX()));
    g.setColour (t.bg1.withAlpha (0.93f * alpha));
    g.fillRoundedRectangle (box, 11.0f);
    g.setColour (juce::Colours::white.withAlpha (0.1f * alpha));
    g.drawRoundedRectangle (box.reduced (0.35f), 10.65f, 0.7f);
    g.setFont (font);
    g.setColour (t.textDim.withMultipliedAlpha (alpha));
    g.drawText (hintText, box, juce::Justification::centred, false);
}

} // namespace stag
