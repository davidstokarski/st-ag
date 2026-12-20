#pragma once
#include "Settings.h"

namespace stag
{

/** The wood of the guitar. Amount brings back the resonances of the body that a pickup (or a distant mic) leaves out, tuned to
    the guitar's shape and strings; Size and Warmth bend them; Tame Boom holds back the notes that make the body boom, only
    while they do. Plugged in it also takes the pickup's honk out of the middle; mic'd up it works more gently. Zero latency. */
class Body
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void process (float* const* x, int n, const BodyParams&) noexcept;

    /** What the settings do at a frequency (dB), without Tame Boom. For the display, any thread. */
    static float responseDb (const BodyParams&, double sampleRate, float hz) noexcept;
    /** What Tame Boom takes away right now (dB, <= 0) and where. */
    std::atomic<float> boomDb { 0.0f }, boomHz { 110.0f };

private:
    double fs = 48000.0;
};

} // namespace stag
