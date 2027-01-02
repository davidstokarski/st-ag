#pragma once
#include "EqActions.h"
#include "Still.h"

namespace stag
{

/** Profile | Manual with a light in front of each name. A click on a name shows its tab, a click on a light switches that
    layer of the EQ on or off: both always apply together, the tabs only choose what is shown. */
class EqTabs : public juce::Component, public juce::TooltipClient
{
public:
    EqTabs (StAgProcessor&, ViewState&);
    void tick (double dt);
    void paint (juce::Graphics&) override;
    juce::String getTooltip() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

    enum class Part { none, profileLight, profile, manualLight, manual };
    /** For the mouse and the tests: at least 14 px for a light. */
    static juce::Rectangle<float> areaOf (Part);
    static Part partAt (juce::Point<float>);

private:
    StAgProcessor& proc;
    ViewState& view;
    Part over = Part::none;
    st::Animated tab, profileLit, manualLit;
    bool analyzed = false, profileOn = false, manualOn = false;
    void read();
};

/** Dimmed without a layer of its own (a component with alpha costs a whole layer per frame): the control draws its ink fainter. */
struct EqShade
{
    virtual ~EqShade() = default;
    float shade = 1.0f;
};

/** The number of the band between two arrows that step through the bands from low to high. */
class EqStepper : public juce::Component, public juce::SettableTooltipClient
{
public:
    EqStepper (StAgProcessor&, ViewState&);
    void tick();
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { over = 0; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;

private:
    StAgProcessor& proc;
    ViewState& view;
    int over = 0, band = -1, count = 0;
    void step (int by);
};

/** A value as plain text: drag, wheel, double-click types it. */
class EqNumber : public DragControl
{
public:
    using DragControl::DragControl;
    void paint (juce::Graphics&) override;

private:
    /** A frequency or a Q, right beside its scale: as far as it takes to set it exactly. */
    float travel() const override { const auto& r = param.getNormalisableRange(); return std::log2 (r.end / r.start) * st::feel::pixelsPerOctave; }
    juce::Rectangle<int> entryArea() const override { return getLocalBounds().reduced (0, 2); }
};

/** The frequency ruler of a band: the whole audible range with the band as a purple span. Drag the span (or anywhere on the
    ruler) to move it, its two grips for Q. Wheel = frequency, over a grip = Q; double-click types, Cmd-click resets. */
class EqScale : public st::ParameterControl
{
public:
    EqScale (StAgProcessor&, int band);
    ~EqScale() override { endDrag(); }
    void setQShown (bool b) { if (b != qShown) { qShown = b; repaint(); } }
    void paint (juce::Graphics&) override;
    juce::String getTooltip() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { over = wheelOver = Zone::none; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    float xForHz (float hz) const noexcept;
    /** The middle of a grip: -1 = low, 1 = high. */
    float gripX (int side) const noexcept;

private:
    enum class Zone { none, ruler, low, high };
    juce::RangedAudioParameter& qParam;
    juce::ParameterAttachment qAttachment;
    float q = 1.0f, exactQ = 1.0f;                       // exact: not rounded, during a drag
    bool qShown = true;
    Zone over = Zone::none, drag = Zone::none;
    Zone wheelOver = Zone::none;                         // what the wheel turns, also when the grip moves away
    st::ValueDrag hand;
    juce::Image ruler;
    float rulerScale = 0.0f;
    Zone zoneAt (juce::Point<float>) const;
    void endDrag();
    void drawRuler (juce::Graphics&);
};

/** A dial with its value on the face, see docs/design/1A. The gestures are those of every knob of the family. */
class EqDial : public st::Knob, public EqShade
{
public:
    EqDial (StAgProcessor&, const juce::String& id, const juce::String& name, const juce::String& tooltip, float radius);
    /** The value as written on the face; the part after a space stands in grey. */
    std::function<juce::String (float plain)> text;
    float textHeight = 10.9f;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

protected:
    float radius;
    juce::Rectangle<int> entryArea() const;
    void paintFace (juce::Graphics&, float r, bool hot);
    void arc (juce::Graphics&, float r, float from, float to, float width);
    static constexpr float end = juce::MathConstants<float>::pi * 140.0f / 180.0f;
};

/** Gain on the face and the dynamic range as the ring around it: a purple span from the gain to where the level can take it,
    with the part it has moved right now in bright. */
class EqGainDial : public EqDial
{
public:
    EqGainDial (StAgProcessor&, int band);
    void tick (float dynamicDb);
    void paint (juce::Graphics&) override;
    juce::String getTooltip() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent& e) override { turnRange ([&] { EqDial::mouseDrag (e); }); }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { turnRange ([&] { EqDial::mouseWheelMove (e, w); }); }

private:
    StAgProcessor& proc;
    int band;
    juce::RangedAudioParameter& range;
    float moved = 0.0f;
    bool onRing (juce::Point<float>) const;
    void setRange (float plain);
    /** What may move the range: when it does, the band is dynamic. */
    template <typename Turn> void turnRange (Turn&& turn)
    {
        const float was = range.getValue();
        turn();
        if (! juce::exactlyEqual (range.getValue(), was)) eqbands::rangeMoved (proc, band);
    }
    void typeRange();
    static float angleOf (float db, float bend = 0.77f) noexcept;
};

/** The slope of a cut, in seven steps, in place of the gain. */
class EqSlopeDial : public EqDial
{
public:
    EqSlopeDial (StAgProcessor&, int band);
    void paint (juce::Graphics&) override;
};

/** Threshold of a band's dynamics: the level it hears rises from below, the handle is the threshold. While it finds it by
    itself the handle moves on its own; taking hold of it, the wheel or a typed value (double-click) sets it by hand, and a reset
    (Cmd-click) lets it find its level again. */
class EqThreshold : public st::ParameterControl, public EqShade
{
public:
    EqThreshold (StAgProcessor&, int band);
    void tick (float levelDb, float thresholdDb, double dt);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    float handleY() const noexcept { return yFor (shown); }
    /** The threshold in dB while it is being set, empty otherwise. */
    juce::String valueInHand() const;

private:
    StAgProcessor& proc;
    int band;
    float level = -100.0f, shown = -30.0f;
    float drawnLevel = -1.0f, drawnMark = -1.0f;         // heights on the screen
    bool automatic = true;
    st::ValueDrag drag;
    double wheelLeft = 0.0;                              // how long the value is still told after the wheel
    float yFor (float db) const noexcept { return juce::jmap (juce::jlimit (-80.0f, 0.0f, db), -80.0f, 0.0f, (float) getHeight() - 4.0f, 4.0f); }
    void setAutomatic (bool);
    void resetToDefault() override;
};

/** The small symbols: lit in purple when on. */
enum class EqGlyph { power, spectral, tilt, listen, close, split };
void paintGlyph (juce::Graphics&, EqGlyph, juce::Point<float> centre, juce::Colour);

class EqButton : public juce::Component, public juce::SettableTooltipClient, public EqShade
{
public:
    EqButton (EqGlyph, const juce::String& tooltip);
    std::function<void()> onClick;
    /** For what only lasts while the button is held. */
    std::function<void (bool down)> onHold;
    juce::RangedAudioParameter* parameter = nullptr;        // for the host's menu
    void setLit (bool);
    bool isLit() const noexcept { return lit.target > 0.5f; }
    void tick (double dt) { if (lit.tick (dt, 18.0f)) repaint(); }
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    EqGlyph glyph;
    st::Animated lit;
    bool down = false;
};

/** The "A" over the threshold: finds it by itself. While the threshold is being set its value stands here. */
class EqAuto : public st::ParameterControl, public EqShade
{
public:
    EqAuto (StAgProcessor&, int band);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent&) override;
    void tell (const juce::String& value) { if (value != told) { told = value; repaint(); } }

private:
    juce::String told;
};

/** Shape or placement of a band: a symbol, the name, an arrow; opens a menu, the wheel steps. */
class EqChoice : public st::ParameterControl
{
public:
    EqChoice (StAgProcessor&, int band, bool shape);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    StAgProcessor& proc;
    int band;
    bool forShape;
    int index() const { return juce::roundToInt (param.convertFrom0to1 (normValue)); }
};

/** Scale of all manual gains, name and value in one field. */
class EqAmount : public DragControl
{
public:
    explicit EqAmount (StAgProcessor&);
    void paint (juce::Graphics&) override;

private:
    juce::Rectangle<int> entryArea() const override { return getLocalBounds().reduced (3, 3); }
};

/** The field of dark glass behind values and menus, and its edge. */
void paintEqField (juce::Graphics&, juce::Rectangle<float>, bool active, float radius = 7.6f);

} // namespace stag
