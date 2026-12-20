#pragma once
#include "Settings.h"

namespace stag
{

/** Chorus, Delay and Reverb as inserts in the chain. Mix: up to 50 % the dry sound stays as it is and the effect comes in,
    above that the dry sound goes. `wet` is the level of the effect, for the pictures (one reader each). An effect that was
    switched off rings out, then it costs nothing. */
class Chorus
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void process (float* const* x, int n, const ChorusParams&) noexcept;
    PeakTap wet;
    std::atomic<float> phase { 0.0f };                   // 0..1 of its cycle

private:
    double fs = 48000.0;
};

class Delay
{
public:
    static constexpr float kMaxSeconds = 4.0f;
    void prepare (double sampleRate);
    void reset() noexcept;
    void process (float* const* x, int n, const DelayParams&) noexcept;
    PeakTap wet;

private:
    double fs = 48000.0;
};

class Reverb
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void process (float* const* x, int n, const ReverbParams&) noexcept;
    PeakTap wet;

private:
    double fs = 48000.0;
};

} // namespace stag
