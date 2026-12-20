#pragma once
#include "Common.h"

namespace stag
{

/** The drawings of the eight microphones and their curves: on the Virtual Mics card, on the guitar, on the mic cards. */
void paintMic (juce::Graphics&, MicModel, juce::Rectangle<float> area, juce::Colour);
/** A response as a thin line with a faint fill over its 0 dB line. */
void paintMicCurve (juce::Graphics&, juce::Rectangle<float> area, juce::Colour, const std::function<float (float hz)>& db, float rangeDb = 12.0f);

} // namespace stag
