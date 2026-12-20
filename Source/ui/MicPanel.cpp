#include "MicPanel.h"

namespace stag
{

namespace
{
    constexpr int kLeft = 14, kWidth = 196;
    juce::Colour softPurple() { return style::liveColour().interpolatedWith (juce::Colours::white, 0.25f); }
}

void BlendSlider::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const bool active = (isMouseOver() || dragging) && isEnabled();
    const auto line = thread();
    const auto words = getLocalBounds().toFloat().reduced (inset, 0.0f).withHeight (18.0f);
    g.setFont (st::fonts::semibold (12.5f));
    g.setColour (active ? t.text : t.silkInk);
    g.drawText ("Pickup", words, juce::Justification::centredLeft, false);
    g.drawText ("Mics", words, juce::Justification::centredRight, false);
    g.setColour (t.text);
    if (! isTyping()) g.drawText (valueText().replace ("%", " %"), words, juce::Justification::centred, false);

    const float y = line.getCentreY(), x = line.getX() + line.getWidth() * normValue;
    const auto track = juce::Rectangle<float> (line.getX(), y - 1.0f, line.getWidth(), 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (track, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.1f));
    g.fillRoundedRectangle (track, 1.0f);
    g.setColour (colour);
    if (x > track.getX() + 1.0f) g.fillRoundedRectangle (track.withRight (x), 1.0f);

    const auto cap = juce::Rectangle<float> (7.6f, 13.8f).withCentre ({ juce::jlimit (line.getX() + 3.4f, line.getRight() - 3.4f, x), y });
    juce::Path shape;
    shape.addRoundedRectangle (cap, 3.8f);
    style::fillFace (g, shape, cap, active ? 0.1f : 0.03f);
    const auto ink = colour.interpolatedWith (juce::Colours::white, active ? 0.45f : 0.25f);
    g.setColour (ink);
    g.strokePath (shape, juce::PathStrokeType (1.1f));
    g.fillRoundedRectangle (juce::Rectangle<float> (1.1f, 5.6f).withCentre (cap.getCentre()), 0.55f);
}

//==============================================================================
struct MicPanel::Tabs : public juce::Component, public juce::SettableTooltipClient
{
    explicit Tabs (ViewState& v) : view (v)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("The microphone to set: the one for the strings or the one for the body");
    }
    void paint (juce::Graphics& g) override { ChoiceRow::paintBar (g, getLocalBounds().toFloat().reduced (0.0f, 0.25f), { "Strings", "Body" }, view.mic(), hover, style::liveColour()); }
    void mouseMove (const juce::MouseEvent& e) override { if (const int n = at (e); n != hover) { hover = n; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override { view.setMic (at (e)); repaint(); }
    int at (const juce::MouseEvent& e) const { return e.position.x < (float) getWidth() * 0.5f ? stringsMic : bodyMic; }
    ViewState& view;
    int hover = -1;
};

//==============================================================================
/** Everything of one microphone. Both pages exist all the time, so the change from one to the other is a short cross-fade. */
struct MicPanel::Page : public juce::Component
{
    Page (StAgProcessor& p, int m)
        : proc (p), mic (m), on (p, ids::mic (m, "on"), {}, m == bodyMic ? "Switches the body mic on or off" : "Switches the strings mic on or off"),
          distance (p, ids::mic (m, "dist"), "Distance", "From the guitar to the mic. Close: full and direct. Far: lighter, with more of the room between"),
          angle (p, ids::mic (m, "angle"), "Angle", "Turns the mic: towards the sound hole it gets rounder, away from it brighter and leaner"),
          level (p, ids::mic (m, "level"), "Level", "How loud this mic is in the mix of the two"),
          pan (p, ids::mic (m, "pan"), "Pan", "Places this mic between left and right. The two a little apart make a wide guitar")
    {
        setInterceptsMouseClicks (false, true);
        on.setColour (style::liveColour());
        addAndMakeVisible (on);
        for (auto* s : all()) addAndMakeVisible (*s);
        curve.fill (0.0f);
    }

    std::array<FillSlider*, 4> all() { return { &distance, &angle, &level, &pan }; }

    void resized() override
    {
        on.setBounds (kLeft + kWidth - TogglePill::pillWidth + 1, 51, TogglePill::pillWidth, 16);
        for (int i = 0; i < 4; ++i) all()[(size_t) i]->setBounds (kLeft + (i % 2) * 101, i < 2 ? 149 : 198, 95, FillSlider::height + 4);
    }

    static float hzAt (int i) { return 22.0f * std::pow (900.0f, (float) i / (float) (points - 1)); }

    bool update (const MicParams& now, double dt, bool snap)
    {
        bool changed = false;
        if (! (now == params) || snap)
        {
            if (now.on != params.on || now.model != params.model || snap) changed = true;
            params = now;
            float most = 0.0f;
            for (int i = 0; i < points; ++i) { goal[(size_t) i] = VirtualMics::placedDb (params, hzAt (i)); most = juce::jmax (most, std::abs (goal[(size_t) i])); }
            if (! (most > 1.0e-4f && most < 1.0e4f)) for (int i = 0; i < points; ++i) goal[(size_t) i] = VirtualMics::modelDb (params.model, hzAt (i));
            // the picture grows for a mic that stands very close instead of cutting off its lows
            range.setTarget (juce::jmax (9.0f, *std::max_element (goal.begin(), goal.end()) * 1.12f));
            if (snap) range.snap (range.target);
            settled = false;
        }
        if (range.tick (dt, 12.0f)) changed = true;
        if (! settled)
        {
            settled = true;
            const float k = snap ? 1.0f : 1.0f - std::exp (-18.0f * (float) dt);
            for (size_t i = 0; i < (size_t) points; ++i)
            {
                curve[i] += (goal[i] - curve[i]) * k;
                if (std::abs (goal[i] - curve[i]) > 0.01f) settled = false; else curve[i] = goal[i];
            }
            changed = true;
        }
        lit.setTarget (params.on ? 1.0f : 0.0f);
        if (snap) lit.snap (lit.target);
        if (lit.tick (dt, 12.0f) || snap)
        {
            for (auto* s : all()) s->setAlpha (0.4f + 0.6f * lit.current);
            changed = true;
        }
        return changed;
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = st::Theme::get();
        const float alpha = 0.4f + 0.6f * lit.current;
        const auto title = st::fonts::semibold (15.0f);
        const juce::String name (micName (params.model));
        const float w = st::fonts::stringWidth (title, name);
        g.setFont (title);
        g.setColour (t.text.withMultipliedAlpha (alpha));
        g.drawText (name, juce::Rectangle<float> ((float) kLeft + 0.4f, 47.3f, w + 4.0f, 20.0f), juce::Justification::centredLeft, false);
        g.setFont (st::fonts::medium (11.65f));
        g.setColour (t.textFaint.withMultipliedAlpha (alpha));
        g.drawText (micCharacter (params.model), juce::Rectangle<float> ((float) kLeft + w + 9.6f, 48.2f, 80.0f, 20.0f), juce::Justification::centredLeft, false);

        const juce::Rectangle<float> well ((float) kLeft, 73.0f, (float) kWidth, 66.0f);
        style::paintWell (g, well);
        paintMic (g, params.model, juce::Rectangle<float> (36.0f, 50.4f).withCentre ({ well.getX() + 20.6f, well.getCentreY() }),
                  style::controlColour().interpolatedWith (juce::Colours::white, 0.1f).withMultipliedAlpha (alpha));
        paintMicCurve (g, { well.getX() + 44.0f, well.getY() + 4.0f, 143.0f, 58.0f }, style::liveColour().withMultipliedAlpha (alpha), [this] (float hz)
        {
            const float at = juce::jlimit (0.0f, (float) points - 1.001f, std::log (hz / 22.0f) / std::log (900.0f) * (float) (points - 1));
            const auto i = (size_t) at;
            return curve[i] + (curve[i + 1] - curve[i]) * (at - (float) i);
        }, range.current);
    }

    StAgProcessor& proc;
    const int mic;
    TogglePill on;
    FillSlider distance, angle, level, pan;
    MicParams params;
    static constexpr int points = 128;
    std::array<float, (size_t) points> curve {}, goal {};
    bool settled = true;
    st::Animated lit, shown, range;
};

//==============================================================================
MicPanel::MicPanel (StAgProcessor& p, ViewState& v)
    : proc (p), view (v), tabBar (std::make_unique<Tabs> (v)),
      blend (p, ids::micsBlend, "Blend", "From the pickup alone to the two mics alone", style::liveColour()),
      align (p, ids::micsAlign, "Align phase", "Takes out the time the sound needs to the mics, so the two and the pickup add up to a full tone instead of thinning each other out")
{
    setInterceptsMouseClicks (false, true);
    addAndMakeVisible (*tabBar);
    for (int m = 0; m < numMics; ++m) addChildComponent (*(pages[(size_t) m] = std::make_unique<Page> (p, m)));
    addAndMakeVisible (blend);
    addAndMakeVisible (align);
    setSize (width, height);
}

MicPanel::~MicPanel() = default;

juce::Component& MicPanel::tabs() noexcept { return *tabBar; }

DragControl& MicPanel::slider (int mic, const juce::String& suffix)
{
    auto& page = *pages[(size_t) juce::jlimit (0, numMics - 1, mic)];
    return suffix == "dist" ? page.distance : suffix == "angle" ? page.angle : suffix == "level" ? page.level : page.pan;
}

void MicPanel::resized()
{
    tabBar->setBounds (kLeft, 12, kWidth, 28);
    for (auto& p : pages) p->setBounds (0, 0, width, 246);
    blend.setBounds (kLeft - 7, 262, kWidth + 14, 42);
    align.setBounds (kLeft - 1, 328, 124, 17);
}

void MicPanel::tick (double dt)
{
    const auto now = proc.readSettings().mics;
    for (int m = 0; m < numMics; ++m)
    {
        auto& page = *pages[(size_t) m];
        const bool chosen = view.mic() == m;
        page.shown.setTarget (chosen ? 1.0f : 0.0f);
        if (fresh) page.shown.snap (page.shown.target);
        if (page.shown.tick (dt, 20.0f) || fresh)
        {
            page.setVisible (page.shown.current > 0.01f);
            page.setAlpha (page.shown.current);
            page.setInterceptsMouseClicks (false, chosen);
            if (chosen) page.toFront (false);
            tabBar->repaint();
        }
        if (page.update (now.mics[(size_t) m], dt, fresh)) page.repaint();
    }
    if (fresh || ! (now == known))
    {
        known = now;
        const auto text = juce::String (VirtualMics::offsetMs (now), 1) + " ms";
        if (text != offset || fresh) { offset = text; repaint(); }
    }
    fresh = false;
}

void MicPanel::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    // the glass catches a little light from above
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.036f), 0.0f, 0.0f, juce::Colours::white.withAlpha (0.008f), 0.0f, 250.0f, false));
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 16.0f);
    for (float y : { 254.6f, 313.6f })
        st::paint::fadedLine (g, { (float) kLeft, y }, { (float) (kLeft + kWidth), y }, juce::Colours::white.withAlpha (0.1f), 0.8f, 0.08f);
    g.setFont (st::fonts::semibold (12.0f));
    g.setColour (t.textFaint.withMultipliedAlpha (known.align ? 1.0f : 0.5f));
    g.drawText (offset, juce::Rectangle<float> ((float) (kLeft + kWidth) - 70.0f, 328.0f, 69.6f, 17.0f), juce::Justification::centredRight, false);
}

} // namespace stag
