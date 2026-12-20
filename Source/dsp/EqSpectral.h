#pragma once
#include "Settings.h"

namespace stag
{

/** What the interface reads of a band's dynamics (audio thread writes). */
struct BandMeter
{
    std::atomic<float> dynDb { 0.0f }, levelDb { -100.0f }, thresholdDb { -30.0f };
};

/** Spectral dynamics: for a band with it on, the dynamic part (the difference between its range curve and its own curve) is
    applied per frequency, each compressed or expanded from its own level. That tames single tones and resonances that come and
    go inside a wide band without touching the rest.

    Runs after the bands (which apply their own gain) as one STFT stage; latency = its frame, always the same while it is
    prepared. While no band needs it the sound passes through a plain delay instead. It listens to what goes into the bands:
      - Density: how finely it looks (low = groups of neighbours react together, high = every frequency for itself),
      - Tilt:    3 dB per octave around the band's frequency, so that the softer highs aren't missed,
      - automatic threshold: the average level in the band + 6 dB. */
class SpectralDynamics
{
public:
    static constexpr int kGrid = 64;                    // what the displays get: 20 Hz .. 20 kHz
    static float gridHz (int i) noexcept { return 20.0f * std::pow (1000.0f, (float) i / (float) (kGrid - 1)); }

    /** Message thread. Allocates / frees. */
    void prepare (double sampleRate);
    void release();
    void reset() noexcept;
    bool isPrepared() const noexcept { return stft.isPrepared(); }
    int latencySamples() const noexcept { return stft.isPrepared() ? stft.getLatencySamples() : 0; }

    void setBand (int band, const BandParams&, float scale, bool on) noexcept;
    /** In place; `heard` = what the bands got, not delayed. */
    void process (float* const* x, const float* const* heard, int n) noexcept;

    std::array<BandMeter, limits::numBands> meters;
    /** 0..1 of the band's range, per display frequency: the most of what is between its neighbours, so no peak gets lost. */
    std::array<std::array<std::atomic<float>, kGrid>, limits::numBands> amount {};

private:
    struct Band
    {
        BandParams params;
        float scale = 1.0f;
        bool on = false, wasOn = false, dirty = true;
        std::vector<float> change, offset, spread, level;       // per bin: dB at the full range, tilt, smoothing, level (dB)
        int first = 0, last = -1;                               // bins it works on
        float average = -60.0f, heardFor = 0.0f, attack = 0.5f, release = 0.05f;
    };

    st::dsp::StftProcessor stft;
    st::dsp::DelayLine plain;
    st::dsp::LinearSmoother mix;                                // 0 = the plain delay, 1 = the STFT
    bool running = false;
    int filling = 0;
    double fs = 48000.0;
    int bins = 0;
    std::array<Band, limits::numBands> bands;
    std::vector<float> octave, gridPlace, smooth;               // per bin: log2 (Hz), place on the design grid
    std::array<std::vector<float>, 5> power, gainDb;            // per placement
    std::array<bool, 5> powerReady {};
    std::array<int, 5> firstGain {}, lastGain {};
    std::array<std::pair<int, int>, kGrid> gridBins {};         // first and last bin around a display frequency

    void design (Band&) noexcept;
    const float* powerOf (Placement) noexcept;
    void frame() noexcept;
    void silence (int band) noexcept;
};

} // namespace stag
