#pragma once
#include "Controls.h"
#include "ViewState.h"
#include "Still.h"

namespace stag
{

/** Upright level meter (two thin bars with their held peaks) or gain reduction meter with a small scale. */
class UprightMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Kind { level, reduction };
    UprightMeter (Kind k, const juce::String& tooltip) : kind (k) { setTooltip (tooltip); }
    /** Levels in dB, or the reduction (negative dB) in `left`. */
    void update (float left, float right, double dt);
    float getHeldPeak() const noexcept { return juce::jmax (peakA.db, peakB.db); }
    /** What moves. The wells and the numbers stand still: the strip paints them into its ground. */
    void paint (juce::Graphics&) override;
    void paintGround (juce::Graphics&) const;

private:
    const Kind kind;
    static constexpr float lowest = -54.0f;     // the lower end of the level meter
    static constexpr float levelWidth = 5.0f, reductionWidth = 5.5f;
    std::array<float, 4> seen { lowest, lowest, lowest, lowest };       // the levels and held peaks as they were drawn last
    struct Held { float db = -100.0f, age = 0.0f; void update (float now, float dt); };
    Ballistics a, b;
    Held peakA, peakB;
    float reduction = 0.0f;
};

/** Plugged in or mic'd up: a small upright slide with the drawing of a plug and of a microphone beside it. A click anywhere
    on it changes over. */
class SourceSwitch : public st::ParameterControl
{
public:
    explicit SourceSwitch (StAgProcessor&);
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent&) override;
    bool isPluggedIn() const noexcept { return normValue < 0.5f; }

private:
    st::Animated place;                         // 0 = at the plug, 1 = at the microphone
};

/** The drawings beside the switch, also used in the multiview. `area`: about 20 x 8 and 9 x 14. */
void paintPlug (juce::Graphics&, juce::Rectangle<float> area, juce::Colour);
void paintMicSymbol (juce::Graphics&, juce::Rectangle<float> area, juce::Colour);

/** The two virtual microphones at a glance. A click opens the mic view and closes it again; mic'd up the card rests. */
class MicsCard : public juce::Component, public juce::SettableTooltipClient
{
public:
    MicsCard (StAgProcessor&, ViewState&);
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseUp (const juce::MouseEvent&) override;
    bool hitTest (int x, int y) override { return box().contains ((float) x, (float) y); }
    bool isResting() const noexcept { return ! proc.isPluggedIn(); }

    /** Room for the shadow around the card. */
    static constexpr int pad = 10;

private:
    StAgProcessor& proc;
    ViewState& view;
    TogglePill power;
    st::Animated opened, presence;              // the mic view is shown; the guitar is plugged in
    int hover = -1;
    struct Look
    {
        std::array<int, numMics> model { -1, -1 };
        std::array<bool, numMics> on {};
        bool powered = false;
        bool operator== (const Look&) const = default;
    } look;
    /** Where the glass lies in the component (the rest is room for its shadow). */
    static juce::Rectangle<float> box() { return { 10.4f, 13.0f, 229.5f, 71.4f }; }
    juce::Rectangle<float> well (int mic) const;
    void tell();
};

/** One thing about the guitar: the shell's menu control as a dark pill. */
class GuitarPill : public st::Dropdown
{
public:
    static constexpr float textStart = 10.3f, textEnd = 17.3f;
    GuitarPill (StAgProcessor&, const juce::String& id, const juce::String& tooltip);
    void paint (juce::Graphics&) override;
};

/** The note that rings and how far it is off. A click offers the reference pitch. */
class TunerView : public st::ParameterControl
{
public:
    explicit TunerView (StAgProcessor&);
    void tick (double dt);
    /** What it shows, for pictures and tests: the engine's reading, or another one. */
    void show (Tuner::Reading, double dt);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    /** The reference pitches to choose from. */
    juce::PopupMenu menu();
    bool isTyping() const noexcept { return valueEntry.isOpen(); }

private:
    StAgProcessor& proc;
    int note = -1;                              // the last one read
    st::Animated cents, presence;
    float quiet = 0.0f;                         // seconds without a reading
    juce::Rectangle<float> drawn;               // where the moving line was drawn
    StillPicture words, number, marks;          // all but that line
    void paintWords (juce::Graphics&, juce::Colour reference) const;
    void paintNumber (juce::Graphics&) const;
    float lineX (float ct) const;
};

/** The strip under the header: input meter and gain | source toggle and the Virtual Mics card | guitar | tuner | limiter |
    output. See docs/design/1A and 1E. */
class TopStrip : public juce::Component
{
public:
    static constexpr int height = 94;
    TopStrip (StAgProcessor&, ViewState&);
    void tick (double dt);
    void resized() override;

private:
    /** Everything but the meters and the tuner, and the window's background behind all of it: kept as an image. */
    struct Ground : juce::Component
    {
        explicit Ground (TopStrip& s) : strip (s) { setInterceptsMouseClicks (false, true); }
        void paint (juce::Graphics& g) override { strip.paintGround (g); }
        TopStrip& strip;
    } ground;
    void paintGround (juce::Graphics&) const;

public:
    SourceSwitch source;
    MicsCard mics;
    TunerView tuner;

private:
    StAgProcessor& proc;
    std::unique_ptr<st::Knob> input, ceiling, output;
    UprightMeter inMeter, outMeter, limitMeter;
    TogglePill limiterOn;
    GuitarPill shape, strings, style;
    bool started = false;                       // the meters have been read once
};

/** Bypass in the footer: quiet text, lit with a small light in front while the plug-in is bypassed. */
class BypassText : public st::ToggleChip
{
public:
    using st::ToggleChip::ToggleChip;
    void paint (juce::Graphics&) override;
};

/** Slim tray at the bottom: Bypass, latency, tempo. */
class Footer : public juce::Component, private juce::Timer
{
public:
    static constexpr int height = 32;
    explicit Footer (StAgProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    StAgProcessor& proc;
    BypassText bypass;
    juce::String latency, tempo;                // "2.7 ms latency", "120.0 BPM"
    void timerCallback() override;
};

} // namespace stag
