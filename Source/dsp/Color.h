#pragma once
#include "Settings.h"

namespace stag
{

/** Saturation (oversampled, loudness compensated): Tape (soft, highs give way first), Tube (even harmonics), Edge (firm). The
    latency is constant, on or off. */
class Saturate
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    int latencySamples() const noexcept { return 0; }
    void process (float* const* x, int n, const SaturateParams&) noexcept;
    /** The transfer curve (for the pictures): input and output -1..1, including the level compensation. */
    static float shape (SatType, float drive, float x) noexcept;

private:
    double fs = 48000.0;
};

/** Makes a single guitar wide. Natural spreads its sound between the sides without touching the sum (mono stays exactly as it
    was); Doubled adds a second, slightly different take at the sides. Everything below "Mono Below" stays in the middle. */
class Widen
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void process (float* const* x, int n, const WidenParams&) noexcept;
    PeakTap mid, side;                                   // for the picture

private:
    double fs = 48000.0;
};

} // namespace stag
