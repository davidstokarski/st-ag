#pragma once
#include "Common.h"

namespace stag
{

/** ST AG's module in the multiview (st::MultiView via StAgProcessor::createStripView). Other ST plug-ins render it off screen
    and forward the mouse, so it is knobs and self-handled clicks only. */
class StripView : public juce::Component, private juce::Timer
{
public:
    explicit StripView (StAgProcessor&);
    static int widthFor (int height);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    StAgProcessor& proc;
    void timerCallback() override {}
};

} // namespace stag
