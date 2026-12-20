#pragma once
#include "MovingFilter.h"

namespace stag
{

/** Turns down the squeak of fingers sliding on wound strings, only while it sounds and only where it sounds: picks, strums and
    ringing harmonics stay. Zero latency. */
class Squeak
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void process (float* const* x, int n, const SqueakParams&) noexcept;

    /** Deepest reduction right now (dB, <= 0) and the frequency it is at. */
    std::atomic<float> reductionDb { 0.0f }, reductionHz { 3000.0f };
    /** Gain right now at a frequency (dB, <= 0), for the display. Any thread. */
    float responseDb (float hz) const noexcept;

private:
    double fs = 48000.0;

    /*  How it hears a squeak: every band of the range keeps a floor that follows the sound down as fast as strings fade and up
        only slowly, except right after a pluck (which the middle below the range announces). What rises far above its floor,
        without a pluck and without the jump of a struck string, is a squeak; those bands are pulled down towards their floor. */
    static constexpr int maxBands = 16, kStep = 16;
    struct Band
    {
        float hz = 1000.0f;
        float b0 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;      // band pass that listens
        float power = 0.0f, quick = 0.0f, levelDb = -75.0f, floorDb = -75.0f, overDb = 0.0f, gainDb = 0.0f;
        MovingFilter cut;
        bool runs = false;
    };
    std::array<Band, maxBands> bands;
    int count = 0;
    float lowHz = 0.0f, highHz = 0.0f;
    std::array<std::atomic<float>, maxBands> shownDb {}, shownHz {};
    std::atomic<int> shownCount { 0 };

    st::dsp::Biquad lowCut, highCut, highCut2;               // the middle, where plucks show
    float fast = 0.0f, slow = 0.0f, pluckHold = 0.0f;
    float powerGlide = 0, quickGlide = 0, quickRelease = 0, suspectHold = 0, evenFor = 0, fastGlide = 0, slowGlide = 0, smoothOver = 0, attack = 0, release = 0, stepSeconds = 0;
    bool active = false;

    void place (float low, float high) noexcept;
};

} // namespace stag
