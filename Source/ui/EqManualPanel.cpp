#include "EqPanels.h"

namespace stag
{

namespace
{
    /** Bounds around a centre. */
    juce::Rectangle<int> around (float x, float y, int w, int h) { return juce::Rectangle<int> (w, h).withPosition (juce::roundToInt (x - 0.5f * (float) w), juce::roundToInt (y - 0.5f * (float) h)); }

    const juce::Rectangle<float> dynamicsWell { 100.2f, 76.3f, 179.5f, 91.0f };
    constexpr float captionY = 160.4f, smallCaptionY = 126.3f;

    void setParam (StAgProcessor& p, int band, const juce::String& suffix, float v) { eqbands::set (p, band, suffix, v); }

    juce::String milliseconds (float ms) { return ms >= 1000.0f ? juce::String (ms * 0.001f, 1) + " s" : ms < 9.95f ? juce::String (ms, 1) : juce::String (juce::roundToInt (ms)); }
}

EqManualPanel::Band::Band (StAgProcessor& p, int b)
    : index (b),
      frequency (p, ids::band (b, "freq"), "Frequency", "Frequency of the band. Drag, double-click types it", st::Theme::get().text),
      q (p, ids::band (b, "q"), "Q", "Q: higher is narrower. Drag, double-click types it", style::liveColour().interpolatedWith (juce::Colours::white, 0.22f)),
      scale (p, b), gain (p, b), slope (p, b), threshold (p, b), automatic (p, b),
      attack (p, ids::band (b, "dyn_attack"), "Attack", "Attack: how fast the dynamics of the band set in (ms)", 16.5f),
      release (p, ids::band (b, "dyn_release"), "Release", "Release: how fast the band comes back (ms)", 16.5f),
      density (p, ids::band (b, "dyn_density"), "Density", "Density of the spectral dynamics: low = broad, high = only the frequencies that stick out", 16.5f),
      depth (p, ids::band (b, "depth"), "Depth", "Depth: moves what the band boosts further back, wider and softer; what it cuts leaves the middle and stays at the sides", 24.8f),
      dynamics (EqGlyph::power, "Dynamics of the band on or off"),
      spectral (EqGlyph::spectral, "Spectral: moves only the frequencies in the band that stick out (adds latency)"),
      tilt (EqGlyph::tilt, "Tilt: spectral dynamics expect less level towards the highs, as in music"),
      trigger (EqGlyph::listen, "Hold to hear what triggers the dynamics"),
      clear (EqGlyph::close, "Clears the dynamics of the band"),
      shape (p, b, true), placement (p, b, false),
      on (EqGlyph::power, "Band on or off"),
      solo (EqGlyph::listen, "Listen to this band alone, click again to stop"),
      split (EqGlyph::split, "Split into two bands: left and right, or mid and side"),
      remove (EqGlyph::close, "Delete this band")
{
    q.text = [] (float v) { return "Q " + juce::String (v, v >= 9.995f ? 1 : 2); };
    attack.text = release.text = milliseconds;
    density.text = [] (float v) { return juce::String (juce::roundToInt (v)); };
    depth.text = [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; };
    depth.textHeight = 13.2f;
    dynamics.parameter = &p.param (ids::band (b, "dyn_on"));
    spectral.parameter = &p.param (ids::band (b, "dyn_spectral"));
    tilt.parameter = &p.param (ids::band (b, "dyn_tilt"));
    on.parameter = &p.param (ids::band (b, "on"));
}

EqManualPanel::EqManualPanel (StAgProcessor& p, ViewState& v) : proc (p), view (v), stepper (p, v), amount (p)
{
    setInterceptsMouseClicks (false, true);
    addAndMakeVisible (stepper);
    addAndMakeVisible (amount);
    rebuild (view.band());
}

EqManualPanel::~EqManualPanel() { setSolo (false); proc.getEngine().eq.soloTrigger = false; }

void EqManualPanel::resized()
{
    stepper.setBounds (171, 6, 42, 22);
    amount.setBounds (juce::Rectangle<float> (196.4f, 175.0f, 61.6f, 23.0f).toNearestInt());
    if (band == nullptr) return;
    auto& b = *band;
    b.frequency.setBounds (219, 6, 54, 22);
    b.q.setBounds (273, 6, 46, 22);
    b.scale.setBounds (9, 36, 353, 32);
    b.gain.setBounds (around (50.0f, 114.0f, 80, 80));
    b.slope.setBounds (b.gain.getBounds());
    b.automatic.setBounds (around (115.0f, 88.7f, 30, 16));
    b.threshold.setBounds (around (115.0f, 131.0f, 18, 65));
    b.attack.setBounds (around (151.0f, 100.5f, 40, 40));
    b.release.setBounds (around (199.0f, 100.5f, 40, 40));
    b.density.setBounds (around (247.0f, 100.5f, 40, 40));
    b.depth.setBounds (around (325.5f, 114.5f, 58, 58));
    float x = 142.4f;
    for (auto* button : { &b.dynamics, &b.spectral, &b.tilt, &b.trigger, &b.clear }) { button->setBounds (around (x, 150.8f, 26, 22)); x += 28.9f; }
    b.shape.setBounds (9, 175, 84, 23);
    b.placement.setBounds (100, 175, 89, 23);
    x = 277.2f;
    for (auto* button : { &b.on, &b.solo, &b.split, &b.remove }) { button->setBounds (around (x, 186.5f, 25, 24)); x += 26.9f; }
}

void EqManualPanel::setSolo (bool b)
{
    auto& eq = proc.getEngine().eq;
    if (! b && soloLatched) { eq.soloBand = -1; eq.soloTrigger = false; }
    soloLatched = b && band != nullptr;
    if (soloLatched) { eq.soloTrigger = false; eq.soloBand = band->index; }
}

void EqManualPanel::rebuild (int b)
{
    setSolo (false);
    band.reset();
    if (b >= 0)
    {
        band = std::make_unique<Band> (proc, b);
        auto& c = *band;
        auto& eq = proc.getEngine().eq;
        for (juce::Component* x : std::initializer_list<juce::Component*> { &c.frequency, &c.q, &c.scale, &c.gain, &c.slope, &c.automatic, &c.threshold, &c.attack, &c.release, &c.density,
                                                                            &c.depth, &c.dynamics, &c.spectral, &c.tilt, &c.trigger, &c.clear, &c.shape, &c.placement, &c.on, &c.solo, &c.split, &c.remove })
            addAndMakeVisible (x);

        auto& p = proc;
        c.dynamics.onClick = [&p, b]
        {
            // without a range there is nothing to switch on yet: give it one
            const auto now = p.readBand (b);
            const EqStep step (p, now.isDynamic() ? "Dynamics off" : "Dynamics on");
            if (! now.isDynamic() && std::abs (now.dynRange) <= 0.05f) setParam (p, b, "dyn_range", eqbands::newRangeDb);
            setParam (p, b, "dyn_on", now.isDynamic() ? 0.0f : 1.0f);
        };
        c.spectral.onClick = [&p, b]
        {
            const auto now = p.readBand (b);
            const EqStep step (p, now.isSpectral() ? "Spectral off" : "Make spectral");
            if (! now.isSpectral())
            {
                if (std::abs (now.dynRange) <= 0.05f) setParam (p, b, "dyn_range", eqbands::newRangeDb);
                setParam (p, b, "dyn_on", 1.0f);
            }
            setParam (p, b, "dyn_spectral", now.isSpectral() ? 0.0f : 1.0f);
        };
        c.tilt.onClick = [&p, b]
        {
            const bool was = isOn (p, ids::band (b, "dyn_tilt"));
            const EqStep step (p, was ? "Spectral tilt off" : "Spectral tilt on");
            setParam (p, b, "dyn_tilt", was ? 0.0f : 1.0f);
        };
        c.trigger.onHold = [this, &eq, b] (bool down)
        {
            if (down) { setSolo (false); eq.soloTrigger = true; eq.soloBand = b; }
            else { eq.soloBand = -1; eq.soloTrigger = false; }
        };
        c.clear.onClick = [&p, b]
        {
            const EqStep step (p, "Clear dynamics");
            setParam (p, b, "dyn_range", 0.0f);
            setParam (p, b, "dyn_spectral", 0.0f);
        };
        c.on.onClick = [&p, b] { eqbands::toggle (p, b); };
        c.solo.onClick = [this] { setSolo (! soloLatched); };
        c.split.onClick = [this, b] { st::showMenu (eqbands::splitMenu (proc, view, b), &band->split); };
        c.remove.onClick = [&p, b] { eqbands::remove (p, b); };

        const auto now = proc.readBand (b);
        gains.snap (st::dsp::eq::hasGain (now.shape) ? 1.0f : 0.0f);
        moving.snap (now.isDynamic() ? 1.0f : 0.0f);
        dense.snap (now.isSpectral() ? 1.0f : 0.0f);
    }
    resized();
    update (1.0);
    repaint();
}

/** Everything that follows the band's settings: what is lit, what is dimmed, which dial stands on the left. */
void EqManualPanel::update (double dt)
{
    if (band == nullptr) return;
    auto& c = *band;
    const auto p = proc.readBand (c.index);
    const bool hasGain = st::dsp::eq::hasGain (p.shape);
    gains.setTarget (hasGain ? 1.0f : 0.0f);
    moving.setTarget (p.isDynamic() ? 1.0f : 0.0f);
    dense.setTarget (p.isSpectral() ? 1.0f : 0.0f);
    const float g0 = gains.current;
    bool moves = gains.tick (dt, 16.0f);
    moves = moving.tick (dt, 16.0f) || moves;
    moves = dense.tick (dt, 16.0f) || moves;

    const float has = smoothstep (gains.current), works = has * (0.5f + 0.5f * moving.current);
    auto fade = [] (juce::Component& x, float alpha, bool usable)
    {
        // dimmed controls draw themselves fainter; only the gain and the slope dial, which cross over, take a layer while they do
        auto* shaded = dynamic_cast<EqShade*> (&x);
        if (shaded != nullptr && dynamic_cast<EqGainDial*> (&x) == nullptr && dynamic_cast<EqSlopeDial*> (&x) == nullptr)
        {
            if (std::abs (shaded->shade - alpha) > 0.004f) { shaded->shade = alpha; x.repaint(); }
        }
        else if (std::abs (x.getAlpha() - alpha) > 0.004f) x.setAlpha (alpha);
        x.setVisible (alpha > 0.004f);
        bool self = true, children = true;
        x.getInterceptsMouseClicks (self, children);
        if (self != usable) x.setInterceptsMouseClicks (usable, usable);
    };
    fade (c.gain, has, hasGain);
    fade (c.slope, 1.0f - has, ! hasGain);
    const float out = 0.26f * (1.0f - has);                              // without a gain there is nothing for dynamics to move
    for (juce::Component* x : std::initializer_list<juce::Component*> { &c.automatic, &c.threshold, &c.attack, &c.release }) fade (*x, works + out, hasGain);
    fade (c.density, (works + out) * (0.45f + 0.55f * dense.current), hasGain);
    for (juce::Component* x : std::initializer_list<juce::Component*> { &c.dynamics, &c.spectral, &c.trigger }) fade (*x, 0.94f * has + 0.06f + out, hasGain);
    fade (c.tilt, (0.5f + 0.5f * dense.current) * has + out, hasGain);
    fade (c.clear, works + out, hasGain);
    c.scale.setQShown (st::dsp::eq::hasQ (p.shape));

    c.dynamics.setLit (p.isDynamic());
    c.spectral.setLit (p.isSpectral());
    c.tilt.setLit (p.isSpectral() && p.tilt);
    c.trigger.setLit (c.trigger.isMouseButtonDown());
    c.on.setLit (p.on);
    c.solo.setLit (soloLatched);
    for (auto* b : { &c.dynamics, &c.spectral, &c.tilt, &c.trigger, &c.clear, &c.on, &c.solo, &c.split, &c.remove }) b->tick (dt);
    if (moves || ! juce::exactlyEqual (g0, gains.current)) repaint (0, 74, getWidth(), 96);      // the captions
}

void EqManualPanel::tick (double dt)
{
    if (const int b = view.band(); b != (band != nullptr ? band->index : -1)) rebuild (b);
    stepper.tick();
    if (band == nullptr) return;
    update (dt);
    const auto& eq = proc.getEngine().eq;
    band->gain.tick (eq.dynamicDb (band->index));
    if (band->threshold.isVisible()) band->threshold.tick (eq.detectorDb (band->index), eq.thresholdDb (band->index), dt);
    band->automatic.tell (band->threshold.valueInHand());
    // another editor of this instance may have taken the listening away
    if (soloLatched && proc.getEngine().eq.soloBand.load() != band->index) soloLatched = false;
}

void EqManualPanel::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    if (band == nullptr)
    {
        const bool any = eqbands::count (proc) > 0;
        const auto well = juce::Rectangle<float> (9.9f, 36.4f, 350.7f, 130.9f);
        style::paintWell (g, well, 9.4f);
        g.setFont (st::fonts::semibold (12.8f));
        g.setColour (t.text);
        g.drawText (any ? "No band selected" : "No bands yet", well.withSizeKeepingCentre (340.0f, 18.0f).translated (0.0f, -9.0f), juce::Justification::centred, false);
        g.setFont (st::fonts::medium (11.5f));
        g.setColour (t.textDim);
        g.drawText (any ? "Click a ring on the line, or double-click beside it to add a band." : "Double-click in the display to add one, or drag the line.",
                    well.withSizeKeepingCentre (340.0f, 16.0f).translated (0.0f, 8.5f), juce::Justification::centred, false);
        return;
    }
    style::paintWell (g, dynamicsWell, 9.0f);
    const float has = smoothstep (gains.current), works = has * (0.5f + 0.5f * moving.current) + 0.26f * (1.0f - has);
    auto caption = [&g] (const juce::String& text, float x, float y, juce::Colour c)
    {
        g.setFont (st::fonts::semibold (11.3f));
        g.setColour (c);
        g.drawText (text, juce::Rectangle<float> (70.0f, 14.0f).withCentre ({ x, y }), juce::Justification::centred, false);
    };
    const auto ink = t.text.withMultipliedAlpha (0.93f);
    caption ("Attack", 151.0f, smallCaptionY, ink.withMultipliedAlpha (works));
    caption ("Release", 199.0f, smallCaptionY, ink.withMultipliedAlpha (works));
    caption ("Density", 247.0f, smallCaptionY, ink.withMultipliedAlpha (works * (0.45f + 0.55f * dense.current)));
    caption ("Depth", 325.5f, captionY, ink);
    if (has > 0.01f)
    {
        // "Gain Range", together in the middle under their dial
        const auto font = st::fonts::semibold (11.3f);
        const float w0 = st::fonts::stringWidth (font, "Gain"), w1 = st::fonts::stringWidth (font, "Range"), gap = 5.8f, x = 53.6f - 0.5f * (w0 + w1 + gap);
        g.setFont (font);
        g.setColour (ink.withMultipliedAlpha (has));
        g.drawText ("Gain", juce::Rectangle<float> (x, captionY - 7.0f, w0 + 2.0f, 14.0f), juce::Justification::centredLeft, false);
        g.setColour (style::liveColour().interpolatedWith (juce::Colours::white, 0.12f).withAlpha (has));
        g.drawText ("Range", juce::Rectangle<float> (x + w0 + gap, captionY - 7.0f, w1 + 2.0f, 14.0f), juce::Justification::centredLeft, false);
    }
    if (has < 0.99f) caption ("Slope", 50.0f, captionY, ink.withMultipliedAlpha (1.0f - has));
}

} // namespace stag
