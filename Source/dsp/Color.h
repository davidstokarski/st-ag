#pragma once
#include "FxTools.h"

namespace stag
{

/** Saturation (oversampled, loudness compensated): Tape (a magnetic coating: loud highs give way first), Tube (a triode whose
    resting point moves: even harmonics that grow into the note), Edge (firm, plain maths). Tape and Tube are the shell's analog
    parts (st_shell/dsp/Analog.h). The latency is constant, on or off. */
class Saturate
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    int latencySamples() const noexcept { return latency; }
    void process (float* const* x, int n, const SaturateParams&) noexcept;
    /** The transfer curve (for the pictures): input and output -1..1, including the level compensation. */
    static float shape (SatType, float drive, float x) noexcept;

private:
    /** First-order low-pass per side, in single steps. */
    struct Pole { double g = 0.0; std::array<double, 2> s {}; void set (double hz, double fs) noexcept; };

    // Only what the curve adds runs through the oversampling filters: the sound itself stays as it is, delayed.
    struct Side { fx::HalfBand upA, upB, downB, downA; float held[2] {}; st::dsp::analog::Colour colour; };
    std::array<Side, 2> sides;
    bool twice = true;                                   // 4x; from 88.2 kHz on 2x is as high
    st::dsp::DelayLine clean;
    Pole split, dc;
    double fs = 48000.0;
    int latency = 0;
    st::dsp::LinearSmoother mix, output { 1.0f };
    float drive = 0.0f, splitHz = 0.0f;
    float gain = 1.0f, level = 1.0f;                     // into the curve, and back
    float typeFade = 1.0f;
    SatType type = SatType::tape;
    bool running = false, fresh = true;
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
    /** Spreads a sound over time without changing its spectrum: three all-passes in a row. */
    struct Spread
    {
        std::array<std::vector<float>, 3> line;
        std::array<int, 3> length { 1, 1, 1 }, pos {};
        float ms = -1.0f, warm = 1.0f, warmStep = 0.01f;           // an empty one takes its sound in softly: no edge comes out later
        void prepare (double sampleRate);
        void start (float timeMs, double sampleRate) noexcept;
        void process (const float* in, float* out, int n) noexcept;
    };
    /** Slow, never repeating movement, -1..1. */
    struct Drift { double a = 0.0, b = 0.0; float value = 0.0f; float next (double seconds, double hzA, double hzB) noexcept; };

    double fs = 48000.0;
    fx::Cut cutA, cutB;                                  // together 24 dB per octave
    std::array<Spread, 2> spreads;
    int current = 0;
    st::dsp::LinearSmoother spreadFade { 1.0f }, isDoubled, width;
    fx::EchoLine take;
    double takeTime = 0.0;
    float takeWarm = 1.0f;
    bool spreadRan = false, takeRan = false;
    std::array<double, 2> takeDelay {};
    std::array<Drift, 2> drifts;
    // what the added sound has in common with the middle: taken out, so neither side gets louder than the other
    double common = 0.0, power = 0.0, energy = 0.0;
    float lean = 0.0f;
    bool running = false;
};

} // namespace stag
