#pragma once
#include "Settings.h"

namespace stag
{

/** Reads the note that is ringing (from a 12-string's low C up to about 1 kHz) for the tuner in the strip. */
class Tuner
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    /** Listens only. */
    void process (const float* const* x, int n, float refPitch) noexcept;

    struct Reading { int note = -1; float cents = 0.0f; };       // MIDI note, -1 = nothing to read
    Reading read() const noexcept { const int n = note.load (std::memory_order_relaxed); return { n, cents.load (std::memory_order_relaxed) }; }

private:
    double fs = 48000.0;
    std::atomic<int> note { -1 };
    std::atomic<float> cents { 0.0f };
};

} // namespace stag
