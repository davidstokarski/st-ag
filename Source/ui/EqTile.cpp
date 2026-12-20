#include "EqTile.h"

namespace stag
{

EqTile::EqTile (StAgProcessor& p, ViewState& v) : proc (p), view (v) { juce::ignoreUnused (proc, view); }
EqTile::~EqTile() = default;
void EqTile::tick (double) {}
void EqTile::paint (juce::Graphics&) {}
void EqTile::resized() {}

} // namespace stag
