#pragma once
#include "Controls.h"
#include "ViewState.h"

namespace stag
{

/** The EQ over the whole width of the window: spectrum before and after, the profile as a purple layer, and the manual bands on
    top of it. The warm white line is the sum of both, what is heard. See docs/design/1A to 1D.

    While another card is open the same display carries that effect's own picture (`setCard`): the EQ steps back. */
class EqDisplay : public juce::Component
{
public:
    EqDisplay (StAgProcessor&, ViewState&);
    ~EqDisplay() override;
    /** Covered by the cards at the bottom: the part of the display that stays free for bands and curves. */
    void setFreeHeight (int h) { freeHeight = h; resized(); }
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void resized() override;

    // For the tests and snapshots
    float xForHz (float hz) const noexcept;
    float hzForX (float x) const noexcept;
    float yForDb (float db) const noexcept;

private:
    StAgProcessor& proc;
    ViewState& view;
    int freeHeight = 320;
};

} // namespace stag
