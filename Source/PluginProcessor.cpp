#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FactoryPresets.h"
#include "ui/Strip.h"
#include "ui/Style.h"

using namespace stag;

namespace
{
    const juce::Identifier kLocks { "locks" }, kProfile { "eqAnalysis" }, kNoise { "noiseProfile" };
    template <typename E> E pick (const st::params::Ref& r, int count) noexcept { return (E) juce::jlimit (0, count - 1, r.getInt()); }
}

void StAgProcessor::Refs::bind (juce::AudioProcessorValueTreeState& s)
{
    auto b = [&s] (Ref& r, const juce::String& id) { r.bind (s, id); };
    b (inGain, ids::inputGain);           b (source, ids::source);                b (shape, ids::shape);
    b (strings, ids::strings);            b (style, ids::style);                  b (refPitch, ids::refPitch);
    b (limiterOn, ids::limiterOn);        b (limiter, ids::limiter);              b (outGain, ids::outputGain);
    b (bypass, ids::bypass);              b (order, ids::order);
    b (micsOn, ids::micsOn);              b (micsBlend, ids::micsBlend);          b (micsAlign, ids::micsAlign);
    for (int i = 0; i < numMics; ++i)
    {
        auto& m = mics[(size_t) i];
        b (m.on, ids::mic (i, "on"));     b (m.model, ids::mic (i, "model"));     b (m.x, ids::mic (i, "x"));
        b (m.y, ids::mic (i, "y"));       b (m.dist, ids::mic (i, "dist"));       b (m.angle, ids::mic (i, "angle"));
        b (m.level, ids::mic (i, "level")); b (m.pan, ids::mic (i, "pan"));
    }
    b (noiseOn, ids::noiseOn);            b (noiseAmount, ids::noiseAmount);      b (noiseThreshold, ids::noiseThreshold);
    b (noiseRelease, ids::noiseRelease);  b (noiseListen, ids::noiseListen);
    b (squeakOn, ids::squeakOn);          b (squeakAmount, ids::squeakAmount);    b (squeakSense, ids::squeakSense);
    b (squeakLow, ids::squeakLow);        b (squeakHigh, ids::squeakHigh);        b (squeakListen, ids::squeakListen);
    b (bodyOn, ids::bodyOn);              b (bodyAmount, ids::bodyAmount);        b (bodySize, ids::bodySize);
    b (bodyWarmth, ids::bodyWarmth);      b (bodyBoom, ids::bodyBoom);
    b (eqOn, ids::eqOn);                  b (profileOn, ids::profileOn);          b (profileTarget, ids::profileTarget);
    b (profileBlend, ids::profileBlend);  b (profileSmooth, ids::profileSmooth);  b (manualOn, ids::manualOn);
    b (manualScale, ids::manualScale);
    for (int i = 0; i < limits::numBands; ++i)
    {
        auto& d = bands[(size_t) i];
        auto id = [i] (const char* x) { return ids::band (i, x); };
        b (d.used, id ("used"));          b (d.on, id ("on"));                    b (d.shape, id ("shape"));
        b (d.freq, id ("freq"));          b (d.gain, id ("gain"));                b (d.q, id ("q"));
        b (d.slope, id ("slope"));        b (d.place, id ("place"));              b (d.depth, id ("depth"));
        b (d.dynOn, id ("dyn_on"));       b (d.dynRange, id ("dyn_range"));       b (d.dynAuto, id ("dyn_auto"));
        b (d.dynThresh, id ("dyn_thresh")); b (d.dynAttack, id ("dyn_attack"));   b (d.dynRelease, id ("dyn_release"));
        b (d.dynSpectral, id ("dyn_spectral")); b (d.dynDensity, id ("dyn_density")); b (d.dynTilt, id ("dyn_tilt"));
    }
    b (compOn, ids::compOn);              b (compAmount, ids::compAmount);        b (compType, ids::compType);
    b (compAttack, ids::compAttack);      b (compRelease, ids::compRelease);      b (compLowCut, ids::compLowCut);
    b (compMix, ids::compMix);            b (compOutput, ids::compOutput);
    b (satOn, ids::satOn);                b (satDrive, ids::satDrive);            b (satType, ids::satType);
    b (satLowCut, ids::satLowCut);        b (satMix, ids::satMix);                b (satOutput, ids::satOutput);
    b (widenOn, ids::widenOn);            b (widenWidth, ids::widenWidth);        b (widenType, ids::widenType);
    b (widenTime, ids::widenTime);        b (widenLow, ids::widenLow);
    b (choOn, ids::chorusOn);             b (choMix, ids::chorusMix);             b (choRate, ids::chorusRate);
    b (choDepth, ids::chorusDepth);       b (choWidth, ids::chorusWidth);         b (choLow, ids::chorusLowCut);
    b (choHigh, ids::chorusHighCut);
    b (dlyOn, ids::delayOn);              b (dlyMix, ids::delayMix);              b (dlyType, ids::delayType);
    b (dlySync, ids::delaySync);          b (dlyTime, ids::delayTime);            b (dlyNote, ids::delayNote);
    b (dlyFeedback, ids::delayFeedback);  b (dlyPingPong, ids::delayPingPong);    b (dlyWidth, ids::delayWidth);
    b (dlyMod, ids::delayMod);            b (dlyDuck, ids::delayDuck);            b (dlyLow, ids::delayLowCut);
    b (dlyHigh, ids::delayHighCut);
    b (revOn, ids::reverbOn);             b (revMix, ids::reverbMix);             b (revType, ids::reverbType);
    b (revDecay, ids::reverbDecay);       b (revPre, ids::reverbPreDelay);        b (revSize, ids::reverbSize);
    b (revWidth, ids::reverbWidth);       b (revDuck, ids::reverbDuck);           b (revLow, ids::reverbLowCut);
    b (revHigh, ids::reverbHighCut);
}

//==============================================================================
StAgProcessor::StAgProcessor()
    : ProcessorBase (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true),
                     createParameterLayout())
{
    refs.bind (apvts);
    bypassParam = &param (ids::bypass);
    registerFactoryPresets (presets);
    style::applyTheme();                         // the family's graphite, warm white and purple
    st::Knob::setDoubleClickEntersValue (true);  // double-click types a value, Cmd-click resets
    ab.keepParameters = getSessionParameters();
    updateKeepParameters();
    engine.inputMeter = &inputMeter;
    engine.preAnalyzer = &preAnalyzer;
    engine.postAnalyzer = &postAnalyzer;
    startTimerHz (20);
}

StAgProcessor::~StAgProcessor()
{
    unregisterInstance();
    stopTimer();
}

bool StAgProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono && (out == mono || out == stereo)) || (in == stereo && out == stereo);
}

double StAgProcessor::getTailLengthSeconds() const
{
    double tail = 0.2;
    if (refs.revOn.getBool()) tail += (double) refs.revDecay.get() + refs.revPre.get() * 0.001;
    if (refs.dlyOn.getBool()) tail += 4.0;
    return tail;
}

//==============================================================================
bool StAgProcessor::isLocked (Lock l) const { return (((int) uiState.getProperty (kLocks, defaultLocks)) >> (int) l) & 1; }

void StAgProcessor::setLocked (Lock l, bool locked)
{
    const int now = (int) uiState.getProperty (kLocks, defaultLocks), bit = 1 << (int) l;
    uiState.setProperty (kLocks, locked ? now | bit : now & ~bit, nullptr);
    updateKeepParameters();
}

void StAgProcessor::updateKeepParameters()
{
    auto keep = getSessionParameters();
    for (int l = 0; l < (int) Lock::count; ++l)
        if (isLocked ((Lock) l)) keep.addArray (lockParameters ((Lock) l));
    presets.keepParameters = keep;
}

void StAgProcessor::restoreLearned (const juce::ValueTree& window)
{
    const auto values = juce::StringArray::fromTokens (window.getProperty (kProfile).toString(), " ", {});
    if (values.size() == profilebands::count)
    {
        ProfileCurve c;
        for (int b = 0; b < profilebands::count; ++b)
        {
            const float v = values[b].getFloatValue();
            c[(size_t) b] = std::isfinite (v) ? juce::jlimit (-120.0f, 24.0f, v) : -60.0f;
        }
        engine.eq.profile.setMeasured (c);
    }
    else engine.eq.profile.clearMeasured();
    engine.noise.setProfile (window.getProperty (kNoise).toString());
}

void StAgProcessor::clearAnalysis()
{
    engine.eq.profile.cancelAnalysis();
    engine.eq.profile.clearMeasured();
    uiState.removeProperty (kProfile, nullptr);
}

void StAgProcessor::setModuleOrder (const ModuleOrder& order)
{
    const int number = order.toNumber();
    if (number == refs.order.getInt()) return;
    undoManager.beginNewTransaction ("Effect order");
    auto& p = param (ids::order);
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.convertTo0to1 ((float) number));
    p.endChangeGesture();
}

void StAgProcessor::setStateInformation (const void* data, int size)
{
    ProcessorBase::setStateInformation (data, size);
    // a host may restore a session and bounce right away, so nothing that is heard waits for the message loop
    repairParameters();
    restoreLearned (copyUiState());              // (uiState itself follows later if this is the host's thread)
    if (! juce::MessageManager::existsAndIsCurrentThread()) return;
    updateKeepParameters();
    applyPendingChanges();
}

void StAgProcessor::stateRestored()
{
    repairParameters();                          // presets, too, are files that can be broken
    updateKeepParameters();
    restoreLearned (uiState);
    applyPendingChanges();
}

void StAgProcessor::repairParameters()
{
    for (auto* p : getParameters())
        if (! std::isfinite (p->getValue())) p->setValueNotifyingHost (p->getDefaultValue());
}

void StAgProcessor::applyPendingChanges()
{
    if (engine.eq.profile.takeFinished())
    {
        juce::StringArray values;
        for (auto v : engine.eq.profile.measured()) values.add (juce::String (v, 2));
        uiState.setProperty (kProfile, values.joinIntoString (" "), nullptr);
    }
    if (const auto learned = engine.noise.getProfile(); learned.isNotEmpty()) uiState.setProperty (kNoise, learned, nullptr);

    int latency = 0;
    {
        const juce::ScopedLock sl (configLock);
        if (! prepared) return;
        if (const bool wanted = readSettings().eq.needsSpectral(); wanted != engine.eq.isSpectral())
        {
            suspendProcessing (true);
            engine.setSpectral (wanted);
            suspendProcessing (false);
        }
        latency = engine.getLatencySamples();
    }
    if (latency != getLatencySamples()) setLatencySamples (latency);
}

//==============================================================================
BandParams StAgProcessor::readBand (int b) const noexcept
{
    const auto& r = refs.bands[(size_t) b];
    BandParams p;
    p.used = r.used.getBool();
    p.on = r.on.getBool();
    p.shape = pick<Shape> (r.shape, shapeNames.size());
    p.freq = r.freq.get();
    p.gain = r.gain.get();
    p.q = r.q.get();
    p.slope = r.slope.getInt();
    p.place = pick<Placement> (r.place, 5);
    p.depth = r.depth.get();
    p.dynOn = r.dynOn.getBool();
    p.dynRange = r.dynRange.get();
    p.dynAuto = r.dynAuto.getBool();
    p.threshold = r.dynThresh.get();
    p.attackMs = r.dynAttack.get();
    p.releaseMs = r.dynRelease.get();
    p.spectral = r.dynSpectral.getBool();
    p.density = r.dynDensity.get();
    p.tilt = r.dynTilt.getBool();
    return p;
}

EngineSettings StAgProcessor::readSettings() const noexcept
{
    EngineSettings s;
    const auto pct = [] (const st::params::Ref& r) { return r.get() * 0.01f; };

    s.inputDb = refs.inGain.get();
    s.outputDb = refs.outGain.get();
    s.limiterOn = refs.limiterOn.getBool();
    s.limiterDb = refs.limiter.get();
    s.bypass = refs.bypass.getBool();
    s.refPitch = refs.refPitch.get();
    s.order = juce::jlimit (0, ModuleOrder::variants - 1, refs.order.getInt());

    s.guitar.shape = pick<GuitarShape> (refs.shape, (int) GuitarShape::count);
    s.guitar.strings = pick<GuitarStrings> (refs.strings, 3);
    s.guitar.style = pick<GuitarStyle> (refs.style, 3);
    s.guitar.pluggedIn = isPluggedIn();

    s.mics.on = s.guitar.pluggedIn && refs.micsOn.getBool();
    s.mics.blend = pct (refs.micsBlend);
    s.mics.align = refs.micsAlign.getBool();
    s.mics.guitar = s.guitar;
    for (int i = 0; i < numMics; ++i)
    {
        const auto& r = refs.mics[(size_t) i];
        auto& m = s.mics.mics[(size_t) i];
        m.on = r.on.getBool();
        m.model = pick<MicModel> (r.model, (int) MicModel::count);
        m.x = r.x.get();
        m.y = r.y.get();
        m.distanceCm = r.dist.get();
        m.angle = r.angle.get();
        m.levelDb = r.level.get();
        m.pan = pct (r.pan);
    }

    s.noise.on = refs.noiseOn.getBool();
    s.noise.amount = pct (refs.noiseAmount);
    s.noise.thresholdDb = refs.noiseThreshold.get();
    s.noise.releaseMs = refs.noiseRelease.get();
    s.noise.listen = refs.noiseListen.getBool();

    s.squeak.on = refs.squeakOn.getBool();
    s.squeak.amount = pct (refs.squeakAmount);
    s.squeak.sense = pct (refs.squeakSense);
    s.squeak.lowHz = refs.squeakLow.get();
    s.squeak.highHz = juce::jmax (s.squeak.lowHz * 1.25f, refs.squeakHigh.get());
    s.squeak.listen = refs.squeakListen.getBool();
    s.squeak.guitar = s.guitar;

    s.body.on = refs.bodyOn.getBool();
    s.body.amount = pct (refs.bodyAmount);
    s.body.size = pct (refs.bodySize);
    s.body.warmth = pct (refs.bodyWarmth);
    s.body.boom = pct (refs.bodyBoom);
    s.body.guitar = s.guitar;

    s.eq.on = refs.eqOn.getBool();
    s.eq.manualOn = refs.manualOn.getBool();
    s.eq.scale = pct (refs.manualScale);
    s.eq.profile.on = refs.profileOn.getBool();
    s.eq.profile.target = juce::jlimit (0, profileNames.size() - 1, refs.profileTarget.getInt());
    s.eq.profile.blend = pct (refs.profileBlend);
    s.eq.profile.smooth = pct (refs.profileSmooth);
    for (int b = 0; b < limits::numBands; ++b) s.eq.bands[(size_t) b] = readBand (b);

    s.comp.on = refs.compOn.getBool();
    s.comp.type = pick<CompType> (refs.compType, 3);
    s.comp.amount = pct (refs.compAmount);
    s.comp.attack = pct (refs.compAttack);
    s.comp.release = pct (refs.compRelease);
    s.comp.lowCutHz = refs.compLowCut.get();
    s.comp.mix = pct (refs.compMix);
    s.comp.outputDb = refs.compOutput.get();
    s.comp.style = s.guitar.style;

    s.sat.on = refs.satOn.getBool();
    s.sat.type = pick<SatType> (refs.satType, 3);
    s.sat.drive = pct (refs.satDrive);
    s.sat.lowCutHz = refs.satLowCut.get();
    s.sat.mix = pct (refs.satMix);
    s.sat.outputDb = refs.satOutput.get();

    s.widen.on = refs.widenOn.getBool();
    s.widen.type = pick<WidenType> (refs.widenType, 2);
    s.widen.width = pct (refs.widenWidth);
    s.widen.timeMs = refs.widenTime.get();
    s.widen.monoBelowHz = refs.widenLow.get();

    s.chorus.on = refs.choOn.getBool();
    s.chorus.mix = pct (refs.choMix);
    s.chorus.rateHz = refs.choRate.get();
    s.chorus.depth = pct (refs.choDepth);
    s.chorus.width = pct (refs.choWidth);
    s.chorus.lowCutHz = refs.choLow.get();
    s.chorus.highCutHz = refs.choHigh.get();

    const double quarter = 60.0 / juce::jlimit (20.0, 400.0, bpm.load (std::memory_order_relaxed));
    const auto& values = getNoteValues();
    s.delay.on = refs.dlyOn.getBool();
    s.delay.type = pick<DelayType> (refs.dlyType, 3);
    s.delay.mix = pct (refs.dlyMix);
    s.delay.seconds = refs.dlyTime.get() * 0.001f;
    if (refs.dlySync.getBool())
    {
        double t = quarter * values[(size_t) juce::jlimit (0, (int) values.size() - 1, refs.dlyNote.getInt())].quarters;
        while (t > Delay::kMaxSeconds) t *= 0.5;             // stays musical
        s.delay.seconds = (float) t;
    }
    s.delay.feedback = pct (refs.dlyFeedback);
    s.delay.pingPong = refs.dlyPingPong.getBool();
    s.delay.width = pct (refs.dlyWidth);
    s.delay.mod = pct (refs.dlyMod);
    s.delay.duck = pct (refs.dlyDuck);
    s.delay.lowCutHz = refs.dlyLow.get();
    s.delay.highCutHz = refs.dlyHigh.get();

    s.reverb.on = refs.revOn.getBool();
    s.reverb.type = pick<ReverbType> (refs.revType, 3);
    s.reverb.mix = pct (refs.revMix);
    s.reverb.decay = refs.revDecay.get();
    s.reverb.preDelayMs = refs.revPre.get();
    s.reverb.size = pct (refs.revSize);
    s.reverb.width = pct (refs.revWidth);
    s.reverb.duck = pct (refs.revDuck);
    s.reverb.lowCutHz = refs.revLow.get();
    s.reverb.highCutHz = refs.revHigh.get();
    return s;
}

//==============================================================================
void StAgProcessor::prepareToPlay (double sampleRate, int)
{
    const juce::ScopedLock sl (configLock);
    prepareShell (sampleRate);
    engine.setOffline (isNonRealtime());
    engine.prepare (sampleRate, readSettings());
    prepared.store (true, std::memory_order_release);
    setLatencySamples (engine.getLatencySamples());
}

void StAgProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    const int ins = getMainBusNumInputChannels(), outs = getMainBusNumOutputChannels();
    if (buffer.getNumChannels() == 0 || ins == 0 || outs == 0) return;
    if (! prepared.load (std::memory_order_acquire))            // some hosts ask for sound before they prepare
    {
        buffer.clear();
        return;
    }
    engine.setOffline (isNonRealtime());

    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
            if (const auto b = position->getBpm(); b.hasValue() && *b > 0.0) bpm.store (*b, std::memory_order_relaxed);

    for (int start = 0; start < total; start += kMaxChunk)
    {
        const int n = juce::jmin (kMaxChunk, total - start);
        float l[kMaxChunk], r[kMaxChunk];
        std::copy_n (buffer.getReadPointer (0, start), n, l);
        std::copy_n (buffer.getReadPointer (ins > 1 && buffer.getNumChannels() > 1 ? 1 : 0, start), n, r);
        // a broken number from the host must not stay in the filters (36 dB over full scale is no guitar any more)
        for (int i = 0; i < n; ++i)
        {
            l[i] = std::isfinite (l[i]) ? juce::jlimit (-64.0f, 64.0f, l[i]) : 0.0f;
            r[i] = std::isfinite (r[i]) ? juce::jlimit (-64.0f, 64.0f, r[i]) : 0.0f;
        }
        engine.process (l, r, n, readSettings());
        if (outs > 1 && buffer.getNumChannels() > 1)
        {
            buffer.copyFrom (0, start, l, n);
            buffer.copyFrom (1, start, r, n);
        }
        else
        {
            for (int i = 0; i < n; ++i) l[i] = 0.5f * (l[i] + r[i]);
            buffer.copyFrom (0, start, l, n);
        }
    }
    outputMeter.push (buffer.getArrayOfReadPointers(), juce::jmin (2, outs, buffer.getNumChannels()), total);
}

//==============================================================================
juce::AudioProcessorEditor* StAgProcessor::createEditor() { return new StAgEditor (*this); }
std::unique_ptr<juce::Component> StAgProcessor::createStripView() { return std::make_unique<StripView> (*this); }
int StAgProcessor::getStripWidth (int height) const { return st::CardView::widthFor (height, 1.1f, 5); }

st::InstanceRegistry::Card StAgProcessor::getCard() const
{
    return { "AG", "M1.70 16.30C-0.14 14.46 -0.49 12.41 1.21 10.71C2.62 9.30 3.75 10.43 4.88 9.30C5.59 8.59 5.31 8.17 6.01 7.46C7.07 6.40 8.56 6.75 9.90 8.10C11.25 9.44 11.60 10.93 10.54 11.99C9.83 12.69 9.41 12.41 8.70 13.12C7.57 14.25 8.70 15.38 7.29 16.79C5.59 18.49 3.54 18.14 1.70 16.30ZM6.65 11.35L15.14 2.86M13.51 2.65L15.35 0.81M15.35 4.49L17.19 2.65M3.47 12.98L5.02 14.53", juce::String ("acoustic guitar ") + (isPluggedIn() ? "plugged in" : "mic'd up") };
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StAgProcessor(); }
