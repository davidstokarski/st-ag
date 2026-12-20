#include "TopStrip.h"

namespace stag
{

TopStrip::TopStrip (StAgProcessor& p, ViewState& v) : proc (p), view (v) {}
void TopStrip::tick (double) { juce::ignoreUnused (proc, view); }
void TopStrip::paint (juce::Graphics&) {}
void TopStrip::resized() {}

Footer::Footer (StAgProcessor& p) : proc (p) { juce::ignoreUnused (proc); }
void Footer::paint (juce::Graphics& g) { style::paintTray (g, getLocalBounds().toFloat()); }
void Footer::resized() {}

} // namespace stag
