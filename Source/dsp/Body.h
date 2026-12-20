#pragma once
#include "MovingFilter.h"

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

    /** The tone as filters: five resonances, the honk, and two for the warmth. */
    static constexpr int numFilters = 8;
    struct Tone
    {
        std::array<float, numFilters> hz {}, db {};
        float makeupDb = 0.0f;
        bool isFlat() const noexcept { for (auto d : db) if (! juce::exactlyEqual (d, 0.0f)) return false; return juce::exactlyEqual (makeupDb, 0.0f); }
    };
    static Tone design (const BodyParams&) noexcept;
    static st::dsp::SvfCoeffs coefficients (const Tone&, int filter, double sampleRate) noexcept;

    BodyParams known;
    Tone target, now;
    bool fresh = true, toneRuns = false;
    std::array<MovingFilter, numFilters> filters;
    float glide = 0.1f, gain = 1.0f;
    static constexpr int kStep = 16;
    void runTone (float* const* x, int n) noexcept;

    // Tame Boom: a bank of narrow bands listens at a low rate and pulls down the ones that ring far above the rest of the note
    static constexpr int numBands = 9;
    static float bandHz (int b) noexcept { return 80.0f * std::exp2 ((float) b * 0.2125f); }      // 80..260 Hz
    struct Ring { float b0 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0, power = 0, db = 0; };
    std::array<Ring, numBands> rings;
    std::array<MovingFilter, numBands> cuts;
    std::array<bool, numBands> cutRuns {};
    st::dsp::Biquad guard1, guard2;
    float total = 0.0f, powerGlide = 0.1f, attack = 0.1f, release = 0.01f;
    int every = 16, phase = 0;
    void listen (const float* const* x, int n, float boom) noexcept;
    void runBoom (float* const* x, int n) noexcept;
};

} // namespace stag
