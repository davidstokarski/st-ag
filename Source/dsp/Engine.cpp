#include "Engine.h"

namespace stag
{

using namespace st::dsp;

void Engine::prepare (double sampleRate, const EngineSettings& now)
{
    fs = sampleRate;
    tuner.prepare (fs);
    mics.prepare (fs, now.mics);
    noise.prepare (fs);
    squeak.prepare (fs);
    body.prepare (fs);
    eq.prepare (fs, now.eq.needsSpectral());
    comp.prepare (fs);
    sat.prepare (fs);
    widen.prepare (fs);
    chorus.prepare (fs);
    delay.prepare (fs);
    reverb.prepare (fs);
    limiter.prepare (fs);
    dryDelay.prepare (2, (int) std::ceil (fs * 0.25) + 8192);
    inputGain.prepare (fs, 20.0);
    outputGain.prepare (fs, 20.0);
    bypass.prepare (fs, 10.0);
    updateLatency();
}

void Engine::setSpectral (bool spectral)
{
    if (spectral == eq.isSpectral()) return;
    eq.prepare (fs, spectral);
    updateLatency();
}

void Engine::updateLatency()
{
    totalLatency = eq.latencySamples() + sat.latencySamples() + limiter.latencySamples();
    dryDelay.setDelay (totalLatency);
    reset();
}

void Engine::reset() noexcept
{
    tuner.reset();
    mics.reset();
    noise.reset();
    squeak.reset();
    body.reset();
    eq.reset();
    comp.reset();
    sat.reset();
    widen.reset();
    chorus.reset();
    delay.reset();
    reverb.reset();
    limiter.reset();
    dryDelay.reset();
    for (auto* s : { &inputGain, &outputGain, &bypass }) s->setCurrentAndTarget (s->getTarget());
    orderFade = 1.0f;
    orderWait = 0;
    fresh = true;
}

void Engine::runModules (float* const* x, int n, const EngineSettings& s) noexcept
{
    // a new order waits until the sound has been faded out and has left the effects
    if (s.order != orderNumber || orderFade < 1.0f)
    {
        const float step = (float) (1.0 / (fs * 0.004));
        const bool leaving = s.order != orderNumber;
        for (int i = 0; i < n; ++i)
        {
            orderFade = leaving ? juce::jmax (0.0f, orderFade - step) : juce::jmin (1.0f, orderFade + step);
            x[0][i] *= orderFade;
            x[1][i] *= orderFade;
        }
        if (leaving && orderFade <= 0.0f && (orderWait += n) > totalLatency + 256)
        {
            orderNumber = s.order;
            order = ModuleOrder::fromNumber (orderNumber);
            orderWait = 0;
        }
        if (! leaving) orderWait = 0;
    }

    for (auto m : order.modules)
        switch (m)
        {
            case ModuleId::deNoise:  noise.process (x, n, s.noise); break;
            case ModuleId::squeak:   squeak.process (x, n, s.squeak); break;
            case ModuleId::body:     body.process (x, n, s.body); break;
            case ModuleId::eq:
                if (preAnalyzer != nullptr) preAnalyzer->push (x, 2, n);
                eq.process (x, n, s.eq);
                if (postAnalyzer != nullptr) postAnalyzer->push (x, 2, n);
                break;
            case ModuleId::compress: comp.process (x, n, s.comp); break;
            case ModuleId::saturate: sat.process (x, n, s.sat); break;
            case ModuleId::widen:    widen.process (x, n, s.widen); break;
            case ModuleId::chorus:   chorus.process (x, n, s.chorus); break;
            case ModuleId::delay:    delay.process (x, n, s.delay); break;
            case ModuleId::reverb:   reverb.process (x, n, s.reverb); break;
            case ModuleId::count:
            default: break;
        }
}

void Engine::process (float* left, float* right, int n, const EngineSettings& s) noexcept
{
    jassert (n <= kMaxChunk);
    float dryL[kMaxChunk], dryR[kMaxChunk];
    std::copy_n (left, n, dryL);
    std::copy_n (right, n, dryR);
    dryDelay.processChannel (0, dryL, n);
    dryDelay.processChannel (1, dryR, n);
    dryDelay.advance (n);

    if (fresh)
    {
        fresh = false;
        inputGain.setCurrentAndTarget (dbToGain (s.inputDb));
        outputGain.setCurrentAndTarget (dbToGain (s.outputDb));
        bypass.setCurrentAndTarget (s.bypass ? 1.0f : 0.0f);
        orderNumber = s.order;
        order = ModuleOrder::fromNumber (orderNumber);
    }
    inputGain.setTarget (dbToGain (s.inputDb));
    for (int i = 0; i < n; ++i)
    {
        const float g = inputGain.getNext();
        left[i] *= g;
        right[i] *= g;
    }
    float* x[2] { left, right };
    if (inputMeter != nullptr) inputMeter->push (x, 2, n);
    tuner.process (x, n, s.refPitch);

    mics.process (x, n, s.mics);
    runModules (x, n, s);
    limiter.process (x, n, s.limiterOn, s.limiterDb);

    // the last line of defence: should a part ever break, it starts again instead of staying silent for good
    float sum = 0.0f;
    for (int i = 0; i < n; ++i) sum += std::abs (left[i]) + std::abs (right[i]);
    if (! std::isfinite (sum))
    {
        std::fill_n (left, n, 0.0f);
        std::fill_n (right, n, 0.0f);
        reset();
    }

    outputGain.setTarget (dbToGain (s.outputDb));
    bypass.setTarget (s.bypass ? 1.0f : 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const float g = outputGain.getNext(), b = bypass.getNext();
        const float l = left[i] * g, r = right[i] * g;
        left[i]  = l + b * (dryL[i] - l);
        right[i] = r + b * (dryR[i] - r);
    }
}

} // namespace stag
