#pragma once
#include "VirtualMics.h"
#include "Body.h"
#include "Squeak.h"
#include "Tuner.h"
#include "Eq.h"
#include "DeNoise.h"
#include "Dynamics.h"
#include "Color.h"
#include "Space.h"

namespace stag
{

/** The complete chain, independent of juce::AudioProcessor so it can be tested offline. Always two channels.

        in -> input gain -+-> Virtual Mics (plugged in) -> ten effects in any order -> limiter -> output gain -> out
                          +-> tuner

    Latency: the oversampled saturation and the limiter, always there, whatever is on or off; plus the EQ's spectral stage
    while a band uses spectral dynamics (setSpectral). Everything else has none. Bypass plays the input, delayed by as much.
    A new order of the effects takes effect in a gap of about 30 ms, once the effects have run empty, so nothing clicks. */
class Engine
{
public:
    /** Message thread. Allocates. `now`: the settings it starts with. */
    void prepare (double sampleRate, const EngineSettings& now);
    /** Message thread with processing suspended: re-times the chain for the EQ's spectral stage. */
    void setSpectral (bool);
    void reset() noexcept;
    void setOffline (bool b) noexcept { mics.setOffline (b); }

    int getLatencySamples() const noexcept { return totalLatency; }
    double getSampleRate() const noexcept { return fs; }

    /** In place, n <= kMaxChunk. */
    void process (float* left, float* right, int n, const EngineSettings&) noexcept;

    Tuner tuner;
    VirtualMics mics;
    DeNoise noise;
    Squeak squeak;
    Body body;
    Eq eq;
    Compress comp;
    Saturate sat;
    Widen widen;
    Chorus chorus;
    Delay delay;
    Reverb reverb;
    Limiter limiter;

    // taps for the displays
    st::MeterSource* inputMeter = nullptr;
    st::AnalyzerSource* preAnalyzer = nullptr;       // what goes into the EQ
    st::AnalyzerSource* postAnalyzer = nullptr;      // what comes out of it

private:
    double fs = 48000.0;
    int totalLatency = 0;
    st::dsp::DelayLine dryDelay;
    st::dsp::LinearSmoother inputGain { 1.0f }, outputGain { 1.0f }, bypass;
    ModuleOrder order;
    int orderNumber = 0, orderWait = 0;
    float orderFade = 1.0f;                          // gain into the effects: 0 while they run empty for a new order
    bool fresh = true;                               // the first chunk after a reset starts at its levels instead of gliding there

    void updateLatency();
    void runModules (float* const* x, int n, const EngineSettings&) noexcept;
};

} // namespace stag
