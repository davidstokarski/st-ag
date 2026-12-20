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
    /** Static curve: gain change (dB, <= 0) at a level, without make-up. */
    static float staticGainDb (const CompressParams&, float levelDb) noexcept;
    static float makeUpDb (const CompressParams&) noexcept;
    static float attackMs (const CompressParams&) noexcept;
    static float releaseMs (const CompressParams&) noexcept;

    std::atomic<float> reductionDb { 0.0f };             // <= 0
    /** Multi: signed gain change of a band (low, mid, high). Any thread. */
    float bandGainDb (int band) const noexcept;
    st::LevelHistory history;                            // in, out, reduction (without make-up)

private:
    double fs = 48000.0;
};

/** True-peak-safe look-ahead limiter at the end of the chain. Its latency is constant, on or off. */
class Limiter
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    int latencySamples() const noexcept { return 0; }
    void process (float* const* x, int n, bool on, float ceilingDb) noexcept;
    std::atomic<float> reductionDb { 0.0f };             // <= 0

private:
    double fs = 48000.0;
};

} // namespace stag
