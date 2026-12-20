#include "Strip.h"

namespace stag
{

StripView::StripView (StAgProcessor& p) : proc (p) { juce::ignoreUnused (proc); }
int StripView::widthFor (int height) { return height * 3; }
void StripView::paint (juce::Graphics&) {}
void StripView::resized() {}

} // namespace stag
