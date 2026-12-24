#pragma once
#include "Params.h"
#include "dsp/Engine.h"

class StAgProcessor : public st::ProcessorBase, private juce::Timer
{
public:
    StAgProcessor();
    ~StAgProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    double getTailLengthSeconds() const override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    std::unique_ptr<juce::Component> createStripView() override;
    int getStripWidth (int height) const override;
    st::InstanceRegistry::Card getCard() const override;

    stag::Engine& getEngine() noexcept { return engine; }
    const stag::Engine& getEngine() const noexcept { return engine; }
    double getSampleRateOrDefault() const noexcept { return getSampleRate() > 0.0 ? getSampleRate() : 48000.0; }
    double getBpm() const noexcept { return bpm.load(); }

    /** The settings the parameters describe right now (also used by the displays). Any thread. */
    stag::EngineSettings readSettings() const noexcept;
    stag::BandParams readBand (int band) const noexcept;
    bool isPluggedIn() const noexcept { return refs.source.getInt() == 0; }

    /** The order of the ten effects. */
    stag::ModuleOrder getModuleOrder() const noexcept { return stag::ModuleOrder::fromNumber (refs.order.getInt()); }
    void setModuleOrder (const stag::ModuleOrder&);

    /** Locks: groups of settings that loading a preset leaves alone. Saved with the session. */
    bool isLocked (stag::Lock) const;
    void setLocked (stag::Lock, bool);

    /** The analysis behind the EQ profile. It belongs to the session (this guitar, this recording), never to a preset. */
    void startAnalysis()  { engine.eq.profile.startAnalysis(); }
    void cancelAnalysis() { engine.eq.profile.cancelAnalysis(); }
    void clearAnalysis();

    /** Applies a pending change of latency and stores what has been learned (normally done by a timer). Message thread. */
    void applyPendingChanges();
    void setStateInformation (const void*, int) override;
    void stateRestored() override;

private:
    stag::Engine engine;
    juce::AudioProcessorParameter* bypassParam = nullptr;

    struct Refs
    {
        using Ref = st::params::Ref;
        Ref inGain, source, shape, strings, style, refPitch, limiterOn, limiter, outGain, bypass, order;
        Ref micsOn, micsBlend, micsAlign;
        struct Mic { Ref on, model, x, y, dist, angle, level, pan; };
        std::array<Mic, stag::numMics> mics;
        Ref noiseOn, noiseAmount, noiseThreshold, noiseRelease, noiseListen;
        Ref squeakOn, squeakAmount, squeakSense, squeakLow, squeakHigh, squeakListen;
        Ref bodyOn, bodyAmount, bodySize, bodyWarmth, bodyBoom;
        Ref eqOn, profileOn, profileTarget, profileBlend, profileSmooth, manualOn, manualScale;
        struct Band { Ref used, on, shape, freq, gain, q, slope, place, depth, dynOn, dynRange, dynAuto, dynThresh, dynAttack, dynRelease, dynSpectral, dynDensity, dynTilt; };
        std::array<Band, stag::limits::numBands> bands;
        Ref compOn, compAmount, compType, compAttack, compRelease, compLowCut, compMix, compOutput;
        Ref satOn, satDrive, satType, satLowCut, satMix, satOutput;
        Ref widenOn, widenWidth, widenType, widenTime, widenLow;
        Ref choOn, choMix, choRate, choDepth, choWidth, choLow, choHigh;
        Ref dlyOn, dlyMix, dlyType, dlySync, dlyTime, dlyNote, dlyFeedback, dlyPingPong, dlyWidth, dlyMod, dlyDuck, dlyLow, dlyHigh;
        Ref revOn, revMix, revType, revDecay, revPre, revSize, revWidth, revDuck, revLow, revHigh;
        void bind (juce::AudioProcessorValueTreeState&);
    } refs;

    juce::CriticalSection configLock;                        // prepareToPlay against applyPendingChanges
    std::atomic<bool> prepared { false };
    std::atomic<double> bpm { 120.0 };

    void updateKeepParameters();
    void restoreLearned (const juce::ValueTree& window);
    void repairParameters();
    void timerCallback() override { applyPendingChanges(); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StAgProcessor)
};
