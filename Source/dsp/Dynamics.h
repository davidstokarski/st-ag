#pragma once
#include "Settings.h"

namespace stag
{

/** Compressor with three characters: Smooth (slow, two-stage release), Punch (fast and firm), Multi (three bands held
    together). The amount lowers the threshold and makes up most of the level it takes; Style leans the times. */
class Compress
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void process (float* const* x, int n, const CompressParams&) noexcept;

    // What the settings mean (also used by the display)
    static float thresholdDb (const CompressParams&) noexcept;
    /** Static curve: gain change (dB) at a level, without make-up. <= 0, except for Multi (its middle band), which also
        brings quiet notes up. */
    static float staticGainDb (const CompressParams&, float levelDb) noexcept;
    static float makeUpDb (const CompressParams&) noexcept;
    static float attackMs (const CompressParams&) noexcept;
    static float releaseMs (const CompressParams&) noexcept;

    std::atomic<float> reductionDb { 0.0f };             // <= 0
    /** Multi: signed gain change of a band (low, mid, high). Any thread. */
    float bandGainDb (int band) const noexcept;
    st::LevelHistory history;                            // in, out, reduction (without make-up)

private:
    struct Curve { float threshold = 0.0f, slope = 0.0f, knee = 6.0f; };       // slope: dB of gain per dB above the threshold
    static Curve curveFor (const CompressParams&) noexcept;
    static float curveGain (const Curve&, float level) noexcept;
    static st::dsp::UpDownCompressor::Params bandParams (int band, const CompressParams&) noexcept;
    void processSingle (float* const* x, int n, const CompressParams&) noexcept;
    void processMulti (const float* const* x, float* const* wet, float* const* plain, int n, const CompressParams&) noexcept;
    void pushHistory (float in, float out, float gain, int n) noexcept;

    /** Low cut of a detector, and what it has heard since the last step of the gain. */
    struct Ear
    {
        std::array<double, 2> low {};
        std::array<float, 2> sum {}, square {};
        float peak = 0.0f;
        void hear (const float* l, const float* r, int n, double g) noexcept;
        /** Mean square of the louder side, over a window. */
        float power (int samples, float window) noexcept;
    };

    double fs = 48000.0;
    int tick = 4;                                        // samples between two steps of the gain (about 0.08 ms)
    st::dsp::LinearSmoother engaged, isMulti, output { 1.0f }, blend { 1.0f };
    bool idle = true, singleRuns = false, multiRuns = false, fresh = true;
    float amount = 0.0f;                                 // glides after the knob

    // Smooth and Punch: one gain for the whole sound
    struct Single
    {
        Ear ear;
        Curve curve;                                     // glides from one type to the other
        float typical = -20.0f;
        float peak = 0.0f, fast = 0.0f, slow = 0.0f;     // dB of reduction: two stages that let go at different speeds
        float gain = 1.0f, step = 0.0f, lift = 1.0f;
        int count = 0, settling = 0;
        CompType type = CompType::smooth;
    } single;

    // Multi
    struct Band
    {
        Ear ear;
        float change = 0.0f, gain = 1.0f, step = 0.0f;   // dB, linear
    };
    st::dsp::Crossover crossover;
    std::array<juce::AudioBuffer<float>, st::dsp::Crossover::kMaxBands> split;
    std::array<Band, 3> bands;
    int bandCount = 0;
    float bandLift = 1.0f;
    std::array<std::atomic<float>, 3> bandGains {};

    float deepest = 0.0f;
    int frameCount = 0, framePeriod = 192;
    float frameIn = 0.0f, frameOut = 0.0f, frameGain = 0.0f;
};

/** True-peak-safe look-ahead limiter at the end of the chain. Its latency is constant, on or off. */
class Limiter
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    int latencySamples() const noexcept { return latency; }
    void process (float* const* x, int n, bool on, float ceilingDb) noexcept;
    std::atomic<float> reductionDb { 0.0f };             // <= 0

private:
    /** Highest level of both sides at every sample, also between the samples. */
    void findPeaks (const float* const* x, float* peaks, int n) noexcept;

    static constexpr int kTaps = 32;                     // of the filter that looks between the samples
    double fs = 48000.0;
    int latency = 0, lookahead = 48;
    std::array<std::vector<float>, 2> delay;             // the sound on its way through
    int pos = 0;
    int phases = 3;                                      // places looked at between two samples
    std::array<std::array<float, kTaps>, 3> between {};
    float overshoot = 2.5f;                              // the most such a place can exceed its neighbours
    std::array<std::array<float, kTaps + kMaxChunk>, 2> recent {};

    std::vector<float> peaks;                            // ring of the last look-ahead
    std::vector<int> queue;                              // sliding maximum: positions of falling peaks
    int queueHead = 0, queueSize = 0, slot = 0;
    std::vector<float> box;                              // moving average of the gain = a ramp that ends on time
    double boxSum = 0.0;
    int boxPos = 0;
    float released = 1.0f, releaseCoeff = 0.001f;
    int calm = 0;                                        // samples since anything came near the ceiling
    st::dsp::LinearSmoother ceiling { 1.0f }, engaged;
    bool fresh = true;
};

} // namespace stag
