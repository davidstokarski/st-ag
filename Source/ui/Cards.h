#pragma once
#include "EqTile.h"

namespace stag
{

/** The ten effects as a row of cards in the order of the chain. One is open and shows everything, the others their picture and
    one value. Cards are dragged to another place to change the order. See docs/design/1A. */
class CardRow : public juce::Component
{
public:
    /** Height of the row including room for shadows; the tallest open card fits in. */
    static constexpr int height = 222;
    CardRow (StAgProcessor&, ViewState&);
    ~CardRow() override;
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void resized() override;
    /** Only the cards catch the mouse, the display behind them gets the rest. */
    bool hitTest (int x, int y) override;

private:
    StAgProcessor& proc;
    ViewState& view;
    EqTile eq;
};

} // namespace stag
