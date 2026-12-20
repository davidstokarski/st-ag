#pragma once
#include "Settings.h"

namespace stag
{

/** Turns down the squeak of fingers sliding on wound strings, only while it sounds and only where it sounds: picks, strums and
    ringing harmonics stay. Zero latency. */
class Squeak
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void process (float* const* x, int n, const SqueakParams&) noexcept;

    /** Deepest reduction right now (dB, <= 0) and the frequency it is at. */
    std::atomic<float> reductionDb { 0.0f }, reductionHz { 3000.0f };
    /** Gain right now at a frequency (dB, <= 0), for the display. Any thread. */
    float responseDb (float hz) const noexcept;

private:
    double fs = 48000.0;
};

} // namespace stag
