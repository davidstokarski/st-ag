#pragma once
#include "Profile.h"

namespace stag
{

/** The EQ of ST AG: the analyzed profile, then up to eight manual bands on top of it. The bands are those of ST EQ in their
    zero-latency form: analog-matched filters, dynamics, depth, and spectral dynamics (which adds latency while a band uses it). */
class Eq
{
public:
    Eq();
    ~Eq();
    /** Message thread, not concurrently with process(). Allocates. */
    void prepare (double sampleRate, bool spectral);
    int latencySamples() const noexcept;
    bool isSpectral() const noexcept { return spectralOn; }
    void reset() noexcept;
    void process (float* const* x, int n, const EqParams&) noexcept;

    Profile profile;

    /** Listening aids of the editor: one band alone (-1 = off), or what triggers its dynamics. soloBand says which band,
        soloTrigger what of it: what it works on (for a cut: what it takes away), or what its dynamics listen to. */
    std::atomic<int> soloBand { -1 };
    std::atomic<bool> soloTrigger { false };

    // For the displays (any thread, no allocation)
    /** Response of a band in dB; dynDb is added to its gain (before the scale). Whether the band is used or on isn't asked.
        Remembers its last designs per thread, so a curve costs one design and then a few nanoseconds per point. */
    static float bandDb (const BandParams&, float scale, float dynDb, double sampleRate, float hz) noexcept;
    /** What the dynamics of a band do right now (dB added to its gain; spectral bands: the average over the band). */
    float dynamicDb (int band) const noexcept;
    /** The same at a frequency, for spectral bands. */
    float spectralDb (int band, float hz) const noexcept;
    /** Level the dynamics of a band hear (dB) and the threshold they work with (its own, or the automatic one). */
    float detectorDb (int band) const noexcept;
    float thresholdDb (int band) const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    double fs = 48000.0;
    bool spectralOn = false;
};

} // namespace stag
