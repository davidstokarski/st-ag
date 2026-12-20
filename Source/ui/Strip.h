#pragma once
#include "Common.h"

namespace stag
{

/** ST AG's module in the multiview (st::MultiView via StAgProcessor::createStripView): how the guitar comes in, the ten
    effects in their order as small switches, a level history with what Compress takes away, and five knobs. Other ST plug-ins
    render it off screen and forward the mouse, so it is knobs and self-handled clicks only. */
class StripView : public juce::Component, private juce::Timer
{
public:
    explicit StripView (StAgProcessor&);
    ~StripView() override;
    static int widthFor (int height);

    /** The mark of an effect; they stand in the order of the chain, in two rows. */
    juce::Rectangle<int> getMark (ModuleId) const;
    st::Knob* getKnob (int i) noexcept { return juce::isPositiveAndBelow (i, (int) knobs.size()) ? knobs[(size_t) i].get() : nullptr; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    StAgProcessor& proc;
    st::HistoryReader reader;
    st::SmoothScroll scroll;
    std::vector<std::unique_ptr<st::Knob>> knobs;          // Mics, De-Noise, EQ, Compress, Reverb, Body (in the place of Mics when mic'd up)
    juce::Rectangle<int> chainArea, historyArea, powerArea;
    ModuleId hover = ModuleId::count;

    /** What the left part was drawn from. */
    struct Look
    {
        int order = -1;
        std::array<bool, kNumModules> on {};
        bool pluggedIn = true, bypassed = false;
        bool operator== (const Look&) const = default;
    } look;
    Look readLook() const;
    void showKnobs();
    static int knobWidth (int height);
    static int historyWidth (int height);
    ModuleId markAt (juce::Point<int>) const;
    void timerCallback() override;
    void paintHistory (juce::Graphics&) const;
};

} // namespace stag
