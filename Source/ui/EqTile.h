#pragma once
#include "Controls.h"
#include "ViewState.h"

namespace stag
{

/** The inside of the open EQ card: the tabs Profile and Manual with a light each (a click on a light turns that layer off), then
    Profile: Analyze, listening, the eight profiles with Blend and Smooth; or Manual: the selected band. See docs/design/1A to 1D.
    The card around it (glass, switch, dragging) belongs to Cards. */
class EqTile : public juce::Component
{
public:
    /** Size of the open card in design pixels. */
    static constexpr int width = 371, height = 206;
    EqTile (StAgProcessor&, ViewState&);
    ~EqTile() override;
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    StAgProcessor& proc;
    ViewState& view;
};

} // namespace stag
