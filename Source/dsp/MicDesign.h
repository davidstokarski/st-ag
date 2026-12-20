#pragma once
#include "GuitarSound.h"
#include <complex>

namespace stag
{

/** How loud the designed responses are and how well they go together, weighted by the spectrum of a guitar. With these the
    audio thread knows the loudness of any mix of pickup and mics without measuring it. */
struct MicBalance
{
    float power[numMics] { 1.0f, 1.0f };       // of each mic (pickup = 1)
    float together = 0.0f;                     // cross power of the two mics
    float withPickup[numMics] {};              // cross power of each mic with the pickup
    float distanceGain[numMics] { 1.0f, 1.0f };
};

/** Designs what each virtual mic does to the sound of the pickup, as one impulse response per mic.

    The tone (pickup correction, guitar shape, sound::PlacedTone) and the resonances of the body, each as strong as the mic's
    place hears it, make one magnitude curve. It becomes a minimum-phase response: it starts at once, rings like the resonances
    do, and its phase stays close enough to the pickup's that nothing cancels when the two are mixed. Then come the parts that
    are late by nature: a short diffuse tail of the body and the early reflections of a small room, stronger with distance.
    Not for the audio thread (a few milliseconds); no allocation after prepare. */
class MicDesigner
{
public:
    void prepare (double sampleRate, int responseLength);
    /** irs: one per mic, `responseLength` samples each. */
    void design (const MicsParams&, std::array<std::vector<float>, numMics>& irs, MicBalance&);

    /** True when the two settings give the same responses (level, pan, blend and switches do not count). */
    static bool same (const MicsParams&, const MicsParams&) noexcept;
    static constexpr double responseMs = 110.0;

private:
    using Cpx = std::complex<float>;
    struct Mode { float hz, q, level, kx, ky, px, py; };

    double fs = 0.0;
    int length = 0, size = 0, bins = 0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> work, weights;                        // weights: loudness per bin, sum 1
    std::array<std::vector<Cpx>, numMics> spectra, tail, room;
    std::vector<float> fadeOut;

    // curves live on a grid of even steps in log frequency, the same at every sample rate
    static constexpr int perOctave = 96, octaves = 14, gridSize = perOctave * octaves, coarse = 8;
    static constexpr float gridLowest = 10.0f;
    std::vector<float> gridHz, gridInverse, re, im, curve, smooth, sums;
    std::vector<int> binAt;                                  // grid position of each bin
    std::vector<float> binPart;

    std::vector<Mode> modes;                                 // of the guitar below
    GuitarInfo modesFor;
    bool haveModes = false;

    void makeModes (const GuitarInfo&);
    void makeLate();
    void makeCurve (const MicParams&, const sound::PlacedTone&, const GuitarInfo&);
    void toMinimumPhase (std::vector<Cpx>& out);
};

} // namespace stag
