#pragma once
#include "Settings.h"

namespace stag
{

/** The bands the EQ profile listens in: 1/3 octave, 50 Hz to 16 kHz. */
namespace profilebands
{
    constexpr int count = 26;
    inline double freq (int band) noexcept { return 50.0 * std::exp2 ((double) band / 3.0); }
}
using ProfileCurve = std::array<float, profilebands::count>;

/** The analyzed layer of the EQ. It learns the average sound of the guitar for about ten seconds of playing and works out the
    curve that brings it to a profile. Blend scales that curve, Smooth evens it out over frequency. Zero latency.

    The curve keeps the loudness: its level is part of appliedDb(), which is exactly what the filters do. */
class Profile
{
public:
    Profile();
    ~Profile();
    /** Message thread. Allocates. A running analysis goes on afterwards (also after reset()). */
    void prepare (double sampleRate);
    void reset() noexcept;
    /** In place. Also listens while an analysis runs (before its own curve). */
    void process (float* const* x, int n, const ProfileParams&) noexcept;

    // Learning. start / cancel / setMeasured: message thread; the rest: any thread.
    void startAnalysis() noexcept     { heard.store (0.0f); command.store (1); analysing.store (true); }
    void cancelAnalysis() noexcept    { command.store (2); analysing.store (false); }
    bool isAnalysing() const noexcept { return analysing.load(); }
    /** 0..1: how much of the needed playing has been heard (silence doesn't count). */
    float progress() const noexcept   { return heard.load(); }
    /** What has been heard so far per band, for the bars while it listens: dB under the loudest band, from kFloorDb (nothing yet)
        to 0. While no analysis runs: what was measured. */
    ProfileCurve listening() const noexcept;
    static constexpr float kFloorDb = -60.0f;
    /** Set once when an analysis finishes; the result is in measured(). */
    bool takeFinished() noexcept      { return finished.exchange (false); }
    /** Average level per band in dB. Only the shape counts, not the level. */
    void setMeasured (const ProfileCurve&) noexcept;
    void clearMeasured() noexcept;
    bool hasMeasured() const noexcept { return known.load(); }
    ProfileCurve measured() const noexcept;

    // For the displays (any thread, no allocation)
    /** The sound a profile aims for (dB, level-free), for the thumbnails. An acoustic guitar gets softer towards the top; that
        natural slope is taken out, so a neutral sound is a flat line at 0 dB, rolled off at both ends. */
    static float targetDb (int target, float hz) noexcept;
    /** The same with the natural slope: the average spectrum of such a track, like measured() (the loudest band near 0 dB). */
    static float targetSpectrumDb (int target, float hz) noexcept;
    /** The full match without Blend and Smooth, as a curve over frequency. Within the limits for boosts and cuts. */
    static float rawDb (const ProfileCurve& measured, int target, float hz) noexcept;
    /** What is applied: 0 everywhere while nothing is measured or the profile is off. */
    static float appliedDb (const ProfileCurve& measured, bool known, const ProfileParams&, float hz) noexcept;
    /** A smooth line through the bands of a curve, e.g. to draw measured(). */
    static float curveDb (const ProfileCurve&, float hz) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    double fs = 48000.0;
    std::atomic<int> command { 0 };
    std::atomic<bool> analysing { false }, finished { false }, known { false };
    std::atomic<float> heard { 0.0f };
    std::atomic<uint32_t> version { 0 };                // counts new measurements, for the filters
    std::array<std::atomic<float>, profilebands::count> curve {}, bars {};

    void listen (const float* const* x, int n) noexcept;
    void finish (const ProfileCurve&) noexcept;
};

} // namespace stag
