#include "EqDisplay.h"

namespace stag
{

EqDisplay::EqDisplay (StAgProcessor& p, ViewState& v) : proc (p), view (v) { juce::ignoreUnused (proc, view); }
EqDisplay::~EqDisplay() = default;
void EqDisplay::tick (double) {}
void EqDisplay::paint (juce::Graphics&) {}
void EqDisplay::resized() {}

// 20 Hz .. 20 kHz over the width, +-15 dB over the free height
float EqDisplay::xForHz (float hz) const noexcept { return (float) getWidth() * std::log (hz / 20.0f) / std::log (1000.0f); }
float EqDisplay::hzForX (float x) const noexcept { return 20.0f * std::pow (1000.0f, x / (float) juce::jmax (1, getWidth())); }
float EqDisplay::yForDb (float db) const noexcept { return 0.5f * (float) freeHeight - db * 0.5f * (float) freeHeight / 15.0f; }

} // namespace stag
