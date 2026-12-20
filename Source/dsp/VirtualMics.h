#pragma once
#include "Settings.h"

namespace stag
{

/** Makes a plugged-in guitar sound as if two microphones stood in front of it. Zero latency.

        pickup -+-> pickup tone taken out, body put back, two mics (model, place, distance, angle) -> level, pan -+-> blend
                +--------------------------------------------------------------------------------------------------+

    The mics are one stereo impulse response, designed away from the audio thread whenever a setting changes and faded in. */
class VirtualMics
{
public:
    VirtualMics();
    ~VirtualMics();
    /** Message thread. Allocates and designs the response for `params` before it returns. */
    void prepare (double sampleRate, const MicsParams& params);
    void reset() noexcept;
    /** Offline rendering: a changed setting is waited for, so every bounce sounds the same. */
    void setOffline (bool) noexcept;
    /** In place, stereo, n <= kMaxChunk. With params.on = false it fades out and then costs nothing. */
    void process (float* const* x, int n, const MicsParams& params) noexcept;

    // For the displays (any thread, no allocation)
    /** On-axis response of a microphone in dB (0 dB around 1 kHz). */
    static float modelDb (MicModel, float hz) noexcept;
    /** What a mic does in its place: model, distance and angle together, dB. */
    static float placedDb (const MicParams&, float hz) noexcept;
    /** How far apart the two mics are in time (ms): what Align Phase takes out. */
    static float offsetMs (const MicsParams&) noexcept;
    /** Level of each mic, for the rings on the guitar. One reader. */
    std::array<PeakTap, numMics> peaks;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace stag
