#pragma once
#include "Settings.h"

namespace stag
{

/** Takes hiss, hum and buzz away between and behind the notes, from the engine of ST DN. Zero latency.

    Six stages in series: a full-band expander, then five first-order high shelves (250 Hz .. 6 kHz). Every stage has its own
    detector, which hears only what that stage would turn down, so a ringing chord keeps the stages its overtones still need
    open while the hiss above them is already gone. Both sides share one gain per stage: the image never moves.

    The threshold is the level below which a sound may be noise. Once the noise is known (it is learned from whatever stays
    steady below the threshold), a stage closes only close to the noise's own level: a chord rings out to its end even when
    it has long fallen below the threshold. */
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
    static constexpr int numStages = 6, numBuckets = 5;
    static constexpr float kneeDb = 6.0f;                 // closed this far below a stage's threshold
    static constexpr float aboveNoiseDb = 7.0f;          // and the threshold sits at most this far above the learned noise
    static constexpr std::array<float, numStages> cornerHz { 0.0f, 250.0f, 600.0f, 1400.0f, 3000.0f, 6000.0f };
    static constexpr std::array<float, numStages> rangeDb { 30.0f, 12.0f, 12.0f, 12.0f, 12.0f, 12.0f };      // at 100 %
    using Stages = std::array<float, numStages>;
    using Shared = std::array<std::array<std::atomic<float>, numStages>, 2>;

    struct Channel
    {
        std::array<std::array<float, numBuckets>, numStages> buckets {};   // detector peaks, ~5 ms each
        Stages level {}, noiseDb {}, thresholdDb {};
        std::array<float, numBuckets> recentDb {};                         // full-band level over the last 25 ms
        bool learned = false;
        int quietMs = 0;
    };
    /** Second-order high-pass section for both sides at once. */
    struct HighPass
    {
        double b0 = 1.0, b1 = 0.0, a1 = 0.0, a2 = 0.0;
        double z1[2] {}, z2[2] {};
    };

    void start() noexcept;
    void takeRestored() noexcept;
    void processPiece (float* const* x, int n) noexcept;
    void detect (const float* const* x, int n, float (&peaks)[numStages][2]) noexcept;
    void updateThresholds() noexcept;
    void updateTargets() noexcept;
    void learn (int channel) noexcept;
    void publish (int channel) noexcept;
    void pushHistory (int n) noexcept;

    double fs = 48000.0;
    DeNoiseParams settings;
    std::array<Channel, 2> ch;
    std::array<std::array<HighPass, 2>, numStages> detectors;              // 24 dB per octave (stages 1..)
    std::array<double, 2> still {};                                        // what the full-band detector leaves out: DC
    double stillG = 0.0;
    std::array<double, numStages> lowG {};
    std::array<std::array<double, 2>, numStages> low {};                   // the shelves' one-pole low-passes
    Stages gain {}, target {};
    float openCoeff = 1.0f, closeCoeff = 1.0f, learnDown = 0.0f, learnUp = 0.0f;
    float strength = 0.0f;                                                 // glides after the amount
    int attackBuckets = 0;                                                 // > 0: a pick's attack holds every stage open
    int pieceLength = 8, bucketLength = 240, bucketCount = 0, bucketIndex = 0, tickLength = 48, tickCount = 0;
    st::dsp::LinearSmoother engaged, listening;
    bool running = false;

    // history frames (~4 ms)
    int frameLength = 192, frameCount = 0;
    float frameIn = 0.0f, frameOut = 0.0f, frameDetector = 0.0f;
    double energyIn = 0.0, energyOut = 0.0;

    // shared with other threads
    Shared sharedNoise {}, restoredNoise {};
    std::array<std::atomic<bool>, 2> sharedLearned {}, restoredLearned {};
    juce::CriticalSection restoring;                                       // among the threads that set a profile, never the audio's
    std::atomic<int> restoredNumber { 0 }, takenNumber { 0 };
    bool isPending() const noexcept { return restoredNumber.load (std::memory_order_acquire) != takenNumber.load (std::memory_order_acquire); }
    std::array<std::atomic<float>, numStages> sharedGain {};
};

} // namespace stag
