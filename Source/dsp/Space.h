#pragma once
#include "FxTools.h"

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
    double fs = 48000.0, turn = 0.0;
    fx::Insert insert;
    fx::EchoLine line;
    fx::Cut low, high;
    float depth = 0.4f, rate = 0.6f, width = 0.8f;
    std::array<std::array<double, 2>, 2> times {};       // [side][voice] samples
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
    fx::Insert insert;
    fx::EchoLine line, apart;                            // the repeats; the time between the sides
    fx::Cut low, high;                                   // in the loop: each repeat loses a little more
    fx::Ducker ducker;
    std::array<double, 2> wear {};                       // what the machine itself takes from the highs
    double time = 0.0, offset = 0.0;                     // seconds; samples the right side comes later
    std::array<double, 2> reads {};
    double slow = 0.0, flutter = 0.0;
    float drift = 0.0f, driftGoal = 0.0f, driftWait = 0.0f;
    float feedback = 0.0f, width = 0.0f, bounce = 0.0f, mod = 0.0f, typeFade = 1.0f;
    DelayType type = DelayType::analog;
    juce::Random random { 0x4443 };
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
    fx::Insert insert;
    st::dsp::Reverb engine;
    st::dsp::Reverb::Params last;
    fx::Cut low, high;
    fx::Ducker ducker;
    st::dsp::Biquad wood;                                // Room: the colour of boards and shelves
    float woodDb = 0.0f;
};

} // namespace stag
