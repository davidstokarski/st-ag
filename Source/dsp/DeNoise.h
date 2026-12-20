#pragma once
#include "Settings.h"

namespace stag
{

/** Takes hiss, hum and buzz away between and behind the notes, from the engine of ST DN. Zero latency. */
class DeNoise
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void process (float* const* x, int n, const DeNoiseParams&) noexcept;

    /** The learned noise, saved with the session. Empty while nothing has been learned. Any thread. */
    juce::String getProfile() const;
    void setProfile (const juce::String&);
    float noiseFloorDb() const noexcept;                 // -120 while unknown
    /** Gain right now at a frequency (dB, <= 0), for the display. */
    float responseDb (float hz) const noexcept;
    st::LevelHistory history;                            // in, out, reduction, detector

private:
    double fs = 48000.0;
};

} // namespace stag
