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
    curve that brings it to a profile. Blend scales that curve, Smooth evens it out over frequency. Zero latency. */
class Profile
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    /** In place. Also listens while an analysis runs (before its own curve). */
    void process (float* const* x, int n, const ProfileParams&) noexcept;

    // Learning. start / cancel / setMeasured: message thread; the rest: any thread.
    void startAnalysis() noexcept     { command.store (1); }
    void cancelAnalysis() noexcept    { command.store (2); }
    bool isAnalysing() const noexcept { return analysing.load(); }
    /** 0..1: how much of the needed playing has been heard (silence doesn't count). */
    float progress() const noexcept   { return heard.load(); }
    /** What has been heard so far per band (dB), for the bars while it listens. */
    ProfileCurve listening() const noexcept;
    /** Set once when an analysis finishes; the result is in measured(). */
    bool takeFinished() noexcept      { return finished.exchange (false); }
    void setMeasured (const ProfileCurve&) noexcept;
    void clearMeasured() noexcept;
    bool hasMeasured() const noexcept { return known.load(); }
    ProfileCurve measured() const noexcept;

    // For the displays (any thread, no allocation)
    /** The sound a profile aims for (dB, level-free), for the thumbnails. */
    static float targetDb (int target, float hz) noexcept;
    /** The full match without Blend and Smooth, as a curve over frequency. */
    static float rawDb (const ProfileCurve& measured, int target, float hz) noexcept;
    /** What is applied: 0 everywhere while nothing is measured or the profile is off. */
    static float appliedDb (const ProfileCurve& measured, bool known, const ProfileParams&, float hz) noexcept;

private:
    double fs = 48000.0;
    std::atomic<int> command { 0 };
    std::atomic<bool> analysing { false }, finished { false }, known { false };
    std::atomic<float> heard { 0.0f };
    std::array<std::atomic<float>, profilebands::count> curve {};
};

} // namespace stag
