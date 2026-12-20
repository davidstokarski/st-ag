#include "MicView.h"

namespace stag
{

MicView::MicView (StAgProcessor& p, ViewState& v) : proc (p), view (v) { juce::ignoreUnused (proc, view); }
MicView::~MicView() = default;
void MicView::tick (double) {}
void MicView::paint (juce::Graphics&) {}
void MicView::resized() {}

} // namespace stag
