#include "Cards.h"

namespace stag
{

CardRow::CardRow (StAgProcessor& p, ViewState& v) : proc (p), view (v), eq (p, v) { juce::ignoreUnused (proc, view); addAndMakeVisible (eq); }
CardRow::~CardRow() = default;
void CardRow::tick (double dt) { eq.tick (dt); }
void CardRow::paint (juce::Graphics&) {}
void CardRow::resized() { eq.setBounds (248, 8, EqTile::width, EqTile::height); }
bool CardRow::hitTest (int x, int y) { return eq.getBounds().contains (x, y); }

} // namespace stag
