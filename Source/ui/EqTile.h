#pragma once
#include "EqPanels.h"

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
    /** The empty part of the head lets the mouse through: there the card is dragged and switched. */
    bool hitTest (int x, int y) override;
    bool keyPressed (const juce::KeyPress&) override;

    // For the tests
    EqTabs& getTabs() noexcept { return tabs; }
    EqManualPanel& getManual() noexcept { return manual; }
    EqProfilePanel& getProfile() noexcept { return profile; }

private:
    StAgProcessor& proc;
    ViewState& view;
    EqTabs tabs;
    EqManualPanel manual;
    EqProfilePanel profile;
    st::Animated tab;                                    // 0 = Profile, 1 = Manual
    void showTab();
};

} // namespace stag
