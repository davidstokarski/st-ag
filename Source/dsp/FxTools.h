#pragma once
#include "Settings.h"

/** Small parts the effects share (Saturate, Widen, Chorus, Delay, Reverb). Everything here allocates in prepare() only. */
namespace stag::fx
{

/** One-pole coefficient for a step of n samples at once. */
inline float blockCoeff (double ms, double fs, int n) noexcept { return (float) (1.0 - std::exp (-(double) n / (ms * 0.001 * fs))); }
inline float peakOf (const float* x, int n) noexcept { const auto r = juce::FloatVectorOperations::findMinAndMax (x, n); return juce::jmax (-r.getStart(), r.getEnd()); }
inline float peakOf (const float* const* x, int n) noexcept { return juce::jmax (peakOf (x[0], n), peakOf (x[1], n)); }

/** A low or high cut, 12 dB per octave, for one or two channels at once. Its corner glides and it is never taken out of the
    path, not even at the end of its range, so nothing clicks however the knob is moved. */
class Cut
{
public:
    void prepare (double sampleRate, bool isLowCut, double quality = 0.70710678) noexcept;
    /** The next corner applies at once. */
    void reset() noexcept;
    /** n <= kMaxChunk. r may be null. */
    void process (float* l, float* r, int n, float hz) noexcept;

private:
    void design() noexcept;
    double fs = 48000.0, k = 1.414, a1 = 1.0, a2 = 0.0, a3 = 0.0;
    double corner = -1.0;                // log2 (Hz), < 0: not set yet
    bool lowCut = true;
    double s1[2] {}, s2[2] {};
};

/** A long stereo line with smooth fractional reads (cubic Hermite). Times are doubles: a float cannot hold a fraction of a
    sample at a few hundred thousand samples. */
class EchoLine
{
public:
    void prepare (int maximumDelay);
    /** Forgets everything, at no cost. */
    void clear() noexcept { filled = 0; }
    void write (float l, float r) noexcept { data[0][(size_t) pos] = l; data[1][(size_t) pos] = r; }
    void advance() noexcept { pos = (pos + 1) & mask; if (filled <= mask) ++filled; }
    int maximum() const noexcept { return mask - 8; }
    /** delay >= 2 samples, read before the current sample is written. */
    float read (int channel, double delay) const noexcept
    {
        const int whole = (int) delay;
        if (whole + 3 > filled) return 0.0f;
        const float t = (float) (delay - (double) whole);
        const float* x = data[(size_t) channel].data();
        const float a = x[(pos - whole + 1) & mask], b = x[(pos - whole) & mask], c = x[(pos - whole - 1) & mask], d = x[(pos - whole - 2) & mask];
        const float m1 = 0.5f * (c - a), m2 = 0.5f * (d - b), e = b - c;
        return ((2.0f * e + m1 + m2) * t - 3.0f * e - 2.0f * m1 - m2) * t * t + m1 * t + b;
    }

private:
    std::array<std::vector<float>, 2> data;
    int pos = 0, mask = 0, filled = 0;
};

/** Turns an effect down while the guitar itself sounds, and lets it bloom in the gaps. */
class Ducker
{
public:
    void prepare (double sampleRate) noexcept { fs = sampleRate; reset(); }
    void reset() noexcept { envelope = 0.0f; gain = 1.0f; }
    void process (float keyPeak, float* l, float* r, int n, float amount) noexcept;

private:
    double fs = 48000.0;
    float envelope = 0.0f, gain = 1.0f;
};

/** What Chorus, Delay and Reverb have in common: the mix law, the fades of their switch, and that they ring out after it. */
class Insert
{
public:
    void prepare (double sampleRate) noexcept;
    void reset() noexcept;
    /** First call of a chunk. False: nothing sounds any more, leave the input as it is. */
    bool begin (bool on, float mix) noexcept;
    /** The effect has just come in (its content may be old). */
    bool justStarted() const noexcept { return starts; }
    bool isActive() const noexcept { return active; }
    /** What goes into the effect. */
    void send (const float* const* x, float* l, float* r, int n) noexcept;
    /** Blends the effect's output into x. It has rung out once it stayed below -100 dB for `hold` samples. */
    void finish (float* const* x, const float* l, const float* r, int n, int hold, PeakTap&) noexcept;

private:
    st::dsp::LinearSmoother sending { 0.0f }, dry { 1.0f }, wet { 0.0f };
    bool running = false, active = false, starts = false;
    int quiet = 0;
};

/** Doubles or halves the sample rate with one linear-phase half-band filter of 4 * pairs - 1 taps. One channel. */
class HalfBand
{
public:
    /** up and back down = this many samples at the lower rate */
    static constexpr int delayFor (int pairs) noexcept { return 2 * pairs - 1; }
    static constexpr int kMaxPairs = 16, kMaxIn = 2 * kMaxChunk;
    void prepare (int pairs, double stopBandDb);
    void reset() noexcept;
    void up (const float* in, float* out, int n) noexcept;         // n -> 2n
    void down (const float* in, float* out, int n) noexcept;       // 2n -> n

private:
    int half = kMaxPairs;
    std::array<float, kMaxPairs> taps {};
    static constexpr int kHistory = 2 * kMaxPairs;
    std::array<float, kHistory + kMaxIn> upLine {}, evenLine {}, oddLine {};
};

} // namespace stag::fx
