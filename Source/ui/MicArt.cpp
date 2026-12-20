#include "MicArt.h"

namespace stag
{

void paintMic (juce::Graphics& g, MicModel, juce::Rectangle<float> area, juce::Colour c) { g.setColour (c); g.drawRoundedRectangle (area.reduced (1.0f), 2.0f, 1.2f); }
void paintMicCurve (juce::Graphics&, juce::Rectangle<float>, juce::Colour, const std::function<float (float)>&, float) {}

} // namespace stag
