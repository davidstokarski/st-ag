#include "DeNoise.h"

namespace stag
{

void DeNoise::prepare (double sampleRate) { fs = sampleRate; }
void DeNoise::reset() noexcept {}
void DeNoise::process (float* const*, int, const DeNoiseParams&) noexcept {}
juce::String DeNoise::getProfile() const { return {}; }
void DeNoise::setProfile (const juce::String&) {}
float DeNoise::noiseFloorDb() const noexcept { return -120.0f; }
float DeNoise::responseDb (float) const noexcept { return 0.0f; }

} // namespace stag
