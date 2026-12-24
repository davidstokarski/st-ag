// The whole plug-in as a host sees it: layouts, block sizes, rates, latency, state, presets, A / B, undo, broken input, changes
// while it plays, memory, CPU. How a part sounds is tested in its own file.
#include "Harness.h"
#include "Guitar.h"
#include "FrozenParameters.h"
#include <ui/Strip.h>
#include <atomic>
#include <thread>

#if JUCE_MAC
#include <pthread.h>
/** The system allocator calls this for every allocation and release, if it is set. */
extern "C" void (*malloc_logger) (uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t);
#endif

using namespace stag;
using test::check;
using test::set;
using test::setBand;

namespace
{
using Audio = juce::AudioBuffer<float>;
constexpr int kOrder = (int) ModuleId::count;

juce::String num (double v, int decimals = 2) { return juce::String (v, decimals); }
float raw (StAgProcessor& p, const juce::String& id) { return p.apvts.getRawParameterValue (id)->load(); }

/** Calls the processor the way JUCE's plug-in wrappers do: under the callback lock, silence while suspended. */
void hostBlock (StAgProcessor& p, Audio& b)
{
    juce::MidiBuffer midi;
    const juce::ScopedLock sl (p.getCallbackLock());
    if (p.isSuspended()) b.clear(); else p.processBlock (b, midi);
}

struct Result
{
    bool finite = true;
    float peak = 0.0f;
    double sum = 0.0;
    juce::int64 count = 0;
    void add (const Audio& b, int channels)
    {
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float v = b.getSample (c, i);
                if (! std::isfinite (v)) { finite = false; continue; }
                peak = juce::jmax (peak, std::abs (v));
                sum += (double) v * v;
                ++count;
            }
    }
    float rmsDb() const { return juce::Decibels::gainToDecibels ((float) std::sqrt (sum / (double) juce::jmax ((juce::int64) 1, count)), -200.0f); }
};

Result play (StAgProcessor& p, TestGuitar& guitar, int blocks, int blockSize = 512, float level = 1.0f)
{
    Result r;
    Audio b (juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), blockSize);
    for (int k = 0; k < blocks; ++k)
    {
        guitar.render (b, p.getSampleRateOrDefault());
        b.applyGain (level);
        hostBlock (p, b);
        r.add (b, p.getMainBusNumOutputChannels());
    }
    return r;
}

/** The output for `samples` samples of the test guitar, rendered in blocks of `blockSize`. */
Audio render (StAgProcessor& p, int samples, int blockSize, int seed = 1)
{
    TestGuitar guitar (seed);
    Audio all (2, samples);
    guitar.render (all, p.getSampleRateOrDefault());
    for (int start = 0; start < samples; start += blockSize)
    {
        Audio part (all.getArrayOfWritePointers(), 2, start, juce::jmin (blockSize, samples - start));
        hostBlock (p, part);
    }
    return all;
}

/** Level of the difference, relative to a (dB). */
float differenceDb (const Audio& a, const Audio& b, int from = 0)
{
    double d = 0.0, s = 0.0;
    for (int c = 0; c < 2; ++c)
        for (int i = from; i < a.getNumSamples(); ++i)
        {
            const double x = a.getSample (c, i), y = b.getSample (c, i);
            d += (x - y) * (x - y);
            s += x * x;
        }
    return (float) (10.0 * std::log10 ((d + 1.0e-20) / (s + 1.0e-20)));
}

std::unique_ptr<StAgProcessor> make (double fs = 48000.0, int blockSize = 512, juce::AudioChannelSet in = juce::AudioChannelSet::stereo(),
                                     juce::AudioChannelSet out = juce::AudioChannelSet::stereo())
{
    auto p = std::make_unique<StAgProcessor>();
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (in);
    l.outputBuses.add (out);
    if (! p->setBusesLayout (l)) return {};
    p->setRateAndBufferSizeDetails (fs, blockSize);
    p->prepareToPlay (fs, blockSize);
    return p;
}

void everythingOn (StAgProcessor& p)
{
    test::designState (p);
    set (p, ids::chorusOn, 1);
    set (p, ids::bodyBoom, 50);
    setBand (p, 1, "dyn_range", -4);
    p.applyPendingChanges();
}

bool latencyIsRight (StAgProcessor& p)
{
    return p.getLatencySamples() == p.getEngine().getLatencySamples() && p.getEngine().eq.isSpectral() == p.readSettings().eq.needsSpectral();
}

void randomise (StAgProcessor& p, juce::Random& rng)
{
    for (auto* prm : p.getParameters()) prm->setValueNotifyingHost (rng.nextFloat());
    for (auto& id : { ids::bypass, ids::noiseListen, ids::squeakListen }) set (p, id, 0.0f);
}

/** Position 0..1 of what a parameter means (hosts may leave a switch at 0.3: that is off). */
float position (StAgProcessor& p, int index)
{
    auto* prm = dynamic_cast<juce::RangedAudioParameter*> (p.getParameters()[index]);
    return prm != nullptr ? prm->convertTo0to1 (prm->convertFrom0to1 (prm->getValue())) : 0.0f;
}

/** A parameter in the words of the frozen list. */
juce::String describe (juce::RangedAudioParameter& p)
{
    auto n = [] (float v) { return juce::String (std::abs (v) < 5.0e-5f ? 0.0f : v, 3); };
    juce::String choices;
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (&p)) choices = c->choices.joinIntoString ("|");
    if (dynamic_cast<juce::AudioParameterBool*> (&p) != nullptr) choices = "off|on";
    return p.paramID + ";" + p.getName (100) + ";" + n (p.convertFrom0to1 (0.0f)) + ";" + (choices.isEmpty() ? n (p.convertFrom0to1 (0.5f)) : juce::String()) + ";"
           + n (p.convertFrom0to1 (1.0f)) + ";" + n (p.convertFrom0to1 (p.getDefaultValue())) + ";" + choices;
}
}

//==============================================================================
static test::Suite frozenSuite ("processor: frozen parameters", []
{
    StAgProcessor p;
    const int known = (int) std::size (frozen::parameters);
    for (int i = 0; i < p.getParameters().size(); ++i)
    {
        auto* prm = dynamic_cast<juce::RangedAudioParameter*> (p.getParameters()[i]);
        if (prm == nullptr) { check (false, "parameter " + juce::String (i) + " has no range"); continue; }
        const auto now = describe (*prm);
        if (i >= known) check (false, "new parameter, append it to FrozenParameters.h:\n    \"" + now + "\",");
        else check (now == frozen::parameters[i], "parameter " + juce::String (i) + " should be\n    " + frozen::parameters[i] + "\nit now is\n    " + now);
    }
    check (p.getParameters().size() >= known, "no parameter is missing");
});

static test::Suite identity ("processor: identity and layouts", []
{
    StAgProcessor p;
    check (p.getName() == "ST AG", "the name is ST AG");
    check (p.getBypassParameter() == &p.param (ids::bypass), "the host's bypass is our Bypass");
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    for (auto [in, out] : { std::pair (mono, mono), std::pair (mono, stereo), std::pair (stereo, stereo) })
    {
        auto q = make (48000.0, 512, in, out);
        const auto what = in.getDescription() + " to " + out.getDescription();
        check (q != nullptr, what + " is accepted");
        if (q == nullptr) continue;
        everythingOn (*q);
        TestGuitar guitar;
        const auto r = play (*q, guitar, 60);
        check (r.finite && r.peak < 2.0f && r.rmsDb() > -45.0f, what + ": sound, peak " + num (r.peak) + ", " + num (r.rmsDb(), 1) + " dB");
    }
    check (make (48000.0, 512, stereo, mono) == nullptr && make (48000.0, 512, juce::AudioChannelSet::create5point1(), juce::AudioChannelSet::create5point1()) == nullptr, "nothing else");
});

static test::Suite typedCommas ("processor: typed decimal commas", []
{
    StAgProcessor p;
    // also in the texts that only this plug-in reads
    auto typed = [&] (const juce::String& id, const char* text) { auto& prm = p.param (id); return prm.convertFrom0to1 (prm.getValueForText (text)); };
    check (std::abs (typed (ids::reverbDecay, "2,5 s") - 2.5f) < 0.01f
           && std::abs (typed (ids::reverbDecay, "1,200 ms") - 1.2f) < 0.01f
           && std::abs (typed (ids::chorusRate, "1,5 Hz") - 1.5f) < 0.01f
           && std::abs (typed (ids::refPitch, "442,5") - 442.5f) < 0.06f
           && std::abs (typed (ids::outputGain, "3,5") - 3.5f) < 0.01f, "typed values take a decimal comma");
});

static test::Suite blockSizes ("processor: block sizes", []
{
    Audio reference;
    for (int bs : { 64, 1, 63, 333, 2048 })
    {
        auto p = make (48000.0, bs);
        everythingOn (*p);
        p->setNonRealtime (true);               // the virtual mics are waited for, so runs can be compared
        const auto out = render (*p, 24000, bs);
        Result r;
        r.add (out, 2);
        check (r.finite && r.peak < 2.0f, "block size " + juce::String (bs) + ": finite and bounded, peak " + num (r.peak));
        if (bs == 64) { reference = out; continue; }
        // the chunks fall elsewhere, so moving parts (dynamics, modulation) differ a little
        const float d = differenceDb (reference, out);
        check (d < -35.0f, "block size " + juce::String (bs) + " sounds like 64 (difference " + num (d, 1) + " dB)");
    }
    auto p = make (48000.0, 256);
    everythingOn (*p);
    TestGuitar guitar;
    juce::Random rng (3);
    bool ok = true;
    for (int i = 0; i < 150; ++i) { const auto r = play (*p, guitar, 1, rng.nextInt (900)); ok = ok && r.finite && r.peak < 2.0f; }
    check (ok, "changing, empty and too large blocks");
});

static test::Suite sampleRates ("processor: sample rates", []
{
    for (double fs : { 22050.0, 44100.0, 88200.0, 96000.0, 192000.0 })
    {
        auto p = make (fs, 512);
        everythingOn (*p);
        TestGuitar guitar;
        const auto r = play (*p, guitar, (int) (0.7 * fs / 512.0));
        check (r.finite && r.peak < 2.0f && r.rmsDb() > -45.0f, num (fs, 0) + " Hz: peak " + num (r.peak) + ", " + num (r.rmsDb(), 1) + " dB");
        check (latencyIsRight (*p), num (fs, 0) + " Hz: latency");
    }
});

static test::Suite latencySuite ("processor: latency", []
{
    // the same for everything that can be switched, except spectral dynamics
    auto p = make();
    TestGuitar guitar;
    const int base = p->getLatencySamples();
    everythingOn (*p);
    check (p->getLatencySamples() == base, "all effects on: " + juce::String (p->getLatencySamples()) + " samples instead of " + juce::String (base));
    check (base > 0 && base < 480, "below 10 ms: " + juce::String (base) + " samples");
    setBand (*p, 3, "dyn_spectral", 1);
    p->applyPendingChanges();
    check (p->getLatencySamples() > base && latencyIsRight (*p), "spectral dynamics: " + juce::String (p->getLatencySamples()) + " samples");
    const int spectral = p->getLatencySamples();
    setBand (*p, 2, "freq", 5000);
    set (*p, ids::eqOn, 0);
    p->applyPendingChanges();
    check (latencyIsRight (*p), "EQ off");
    setBand (*p, 3, "dyn_spectral", 0);
    set (*p, ids::eqOn, 1);
    p->applyPendingChanges();
    check (p->getLatencySamples() == base && latencyIsRight (*p), "and back again");
    std::cout << "    " << base << " samples (" << num (base / 48.0, 2) << " ms), with spectral dynamics " << spectral << "\n";

    // what is reported is what happens: nothing set up, with and without the spectral stage, and bypassed
    for (int way = 0; way < 3; ++way)
    {
        auto q = make();
        if (way > 0) { everythingOn (*q); setBand (*q, 3, "dyn_spectral", 1); }
        if (way > 0) for (int m = 0; m < kOrder; ++m) if ((ModuleId) m != ModuleId::eq || way == 2) set (*q, moduleSwitch ((ModuleId) m), 0.0f);
        if (way == 1) { set (*q, ids::micsOn, 0); for (int b = 0; b < limits::numBands; ++b) { setBand (*q, b, "gain", 0); setBand (*q, b, "dyn_range", b == 3 ? -0.01f : 0.0f); setBand (*q, b, "depth", 0); setBand (*q, b, "shape", 0); } set (*q, ids::profileOn, 0); }
        if (way == 2) set (*q, ids::bypass, 1);
        q->applyPendingChanges();
        TestGuitar g (5);
        Audio in (2, 48000), out;
        g.render (in, 48000.0);
        out.makeCopyOf (in);
        for (int k = 0; k + 512 <= 48000; k += 512) { Audio part (out.getArrayOfWritePointers(), 2, k, 512); hostBlock (*q, part); }
        const int late = q->getLatencySamples(), n = 36000;
        Audio a (2, n), b (2, n);
        for (int c = 0; c < 2; ++c) { a.copyFrom (c, 0, in, c, 10000 - late, n); b.copyFrom (c, 0, out, c, 10000, n); }
        const char* names[] = { "a new instance", "spectral dynamics that do nothing", "bypassed" };
        check (differenceDb (a, b) < -60.0f, juce::String (names[way]) + " is the input, " + juce::String (late) + " samples later (" + num (differenceDb (a, b), 1) + " dB)");
    }
});

static test::Suite states ("processor: state round trip", []
{
    juce::Random rng (21);
    for (int round = 0; round < 4; ++round)
    {
        StAgProcessor a;
        if (round > 0) randomise (a, rng);
        a.uiState.setProperty ("card", round, nullptr);
        juce::MemoryBlock saved;
        a.getStateInformation (saved);
        auto b = make();
        randomise (*b, rng);
        b->setStateInformation (saved.getData(), (int) saved.getSize());
        int wrong = 0;
        for (int i = 0; i < a.getParameters().size(); ++i) if (std::abs (position (a, i) - position (*b, i)) > 2.0e-5f) ++wrong;
        check (wrong == 0, "every parameter comes back, round " + juce::String (round) + ", wrong: " + juce::String (wrong));
        check (a.getModuleOrder().toNumber() == b->getModuleOrder().toNumber(), "the order of the effects comes back exactly");
        check ((int) b->uiState.getProperty ("card") == round && latencyIsRight (*b), "the window's state and the latency");
    }
    // what was learned belongs to the session, not to presets
    StAgProcessor a;
    test::designState (a);
    juce::MemoryBlock saved;
    a.getStateInformation (saved);
    auto b = make();
    check (! b->getEngine().eq.profile.hasMeasured(), "a new instance knows no guitar");
    b->setStateInformation (saved.getData(), (int) saved.getSize());
    check (b->getEngine().eq.profile.hasMeasured(), "the analysis comes back with the session");
    const auto x = a.getEngine().eq.profile.measured(), y = b->getEngine().eq.profile.measured();
    float worst = 0.0f;
    for (size_t i = 0; i < x.size(); ++i) worst = juce::jmax (worst, std::abs (x[i] - y[i]));
    check (worst < 0.02f, "unchanged");
    // hosts do it on a thread of their own, too, and may bounce before the message thread has heard of it
    auto c = make();
    bool atOnce = false;
    std::thread ([&] { c->setStateInformation (saved.getData(), (int) saved.getSize()); atOnce = c->getEngine().eq.profile.hasMeasured(); }).join();
    check (atOnce && ! c->uiState.hasProperty ("eqAnalysis"), "at once on a thread of the host's, which leaves the window's state to the message thread");
    b->presets.loadPreset (1);
    check (b->getEngine().eq.profile.hasMeasured(), "a preset leaves it alone");
    b->clearAnalysis();
    check (! b->getEngine().eq.profile.hasMeasured() && ! b->uiState.hasProperty ("eqAnalysis"), "and it can be taken away");
});

static test::Suite locks ("processor: locks", []
{
    auto p = make();
    set (*p, ids::source, 1);  set (*p, ids::shape, 4);  set (*p, ids::inputGain, 5);  set (*p, ids::outputGain, -3);
    p->presets.loadPreset (1);
    check (raw (*p, ids::source) > 0.5f && raw (*p, ids::shape) > 3.5f && std::abs (raw (*p, ids::inputGain) - 5.0f) < 0.01f, "what the guitar is stays when a preset loads");
    check (std::abs (raw (*p, ids::outputGain)) < 0.01f, "the output belongs to the preset");
    p->setLocked (Lock::output, true);
    p->setLocked (Lock::source, false);
    set (*p, ids::outputGain, -3);
    p->presets.loadPreset (2);
    check (std::abs (raw (*p, ids::outputGain) + 3.0f) < 0.01f && raw (*p, ids::source) < 0.5f, "until it is locked, and the source is not any more");
    juce::MemoryBlock m;
    p->getStateInformation (m);
    auto q = make();
    q->setStateInformation (m.getData(), (int) m.getSize());
    check (q->isLocked (Lock::output) && ! q->isLocked (Lock::source), "locks are saved with the session");
});

static test::Suite brokenStates ("processor: broken and foreign sessions", []
{
    StAgProcessor donor;
    test::designState (donor);
    juce::MemoryBlock good;
    donor.getStateInformation (good);
    auto load = [&] (const juce::String& what, const std::function<void (juce::XmlElement& parameters, juce::XmlElement& root)>& edit)
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (good.getData(), (int) good.getSize());
        edit (*xml->getChildByName ("STATE"), *xml);
        juce::MemoryBlock m;
        juce::AudioProcessor::copyXmlToBinary (*xml, m);
        auto p = make();
        p->setStateInformation (m.getData(), (int) m.getSize());
        bool legal = true;
        for (auto* prm : p->getParameters()) legal = legal && prm->getValue() >= 0.0f && prm->getValue() <= 1.0f;
        TestGuitar guitar;
        const auto r = play (*p, guitar, 30);
        check (legal && r.finite && r.peak < 4.0f && latencyIsRight (*p), what + ": legal values, finite sound, peak " + num (r.peak));
        return p;
    };
    load ("values out of range", [] (juce::XmlElement& s, juce::XmlElement&) { int i = 0; for (auto* e : s.getChildWithTagNameIterator ("PARAM")) e->setAttribute ("value", i++ % 2 ? "9e9" : "-500"); });
    load ("nan and words", [] (juce::XmlElement& s, juce::XmlElement&) { const char* junk[] = { "nan", "inf", "-inf", "abc", "" }; int i = 0; for (auto* e : s.getChildWithTagNameIterator ("PARAM")) e->setAttribute ("value", junk[i++ % 5]); });
    auto p = load ("a session of a later version", [] (juce::XmlElement& s, juce::XmlElement& root)
    {
        root.setAttribute ("version", "99.0");
        auto* e = s.createNewChildElement ("PARAM");
        e->setAttribute ("id", "b9_used");
        e->setAttribute ("value", 1);
        root.createNewChildElement ("SOMETHING");
    });
    check (std::abs (raw (*p, "b4_gain") - 3.4f) < 0.01f, "what is known is read");
    for (auto text : { "1 2 3", "nan nan", "x" })
    {
        p->uiState.setProperty ("eqAnalysis", juce::String (text), nullptr);
        p->stateRestored();
        check (! p->getEngine().eq.profile.hasMeasured(), "a broken analysis is dropped");
    }
    const float before = raw (*p, "b4_gain");
    juce::Random rng (5);
    juce::MemoryBlock noise ((size_t) 4000);
    for (size_t i = 0; i < noise.getSize(); ++i) noise[i] = (char) rng.nextInt (256);
    p->setStateInformation (noise.getData(), (int) noise.getSize());
    p->setStateInformation (good.getData(), (int) good.getSize() / 2);
    p->setStateInformation (nullptr, 0);
    check (std::abs (raw (*p, "b4_gain") - before) < 1.0e-4f, "noise, half a session and nothing change nothing");
});

//==============================================================================
namespace
{
/** One half of the factory presets (two suites, so they can run side by side). */
void checkPresets (int half)
{
    auto p = make();
    const auto& list = p->presets.getPresets();
    juce::StringArray names, categories;
    int factory = 0;
    for (int i = 0; i < (int) list.size(); ++i)
    {
        const auto& preset = list[(size_t) i];
        if (! preset.isFactory) continue;
        const auto name = preset.name;
        check (! names.contains (name), "the name is there once: " + name);
        names.add (name);
        categories.addIfNotAlreadyThere (preset.category);
        if (++factory % 2 != half) continue;
        check (p->presets.loadPreset (i) && p->presets.getCurrentName() == name && ! p->presets.isModified(), name + " loads and is shown as it is");
        bool legal = true;
        for (auto* prm : p->getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm); r != nullptr && ! p->presets.keepParameters.contains (r->paramID))
                if (const auto v = preset.state.getChildWithProperty ("id", r->paramID)["value"]; ! v.isVoid())
                    legal = legal && std::abs ((float) v - r->convertFrom0to1 (r->getValue())) <= 0.006f * juce::jmax (1.0f, std::abs ((float) v));
        check (legal, name + ": every value is in range");
        juce::String shown;
        for (int source = 0; source < 2; ++source)
        {
            set (*p, ids::source, (float) source);
            p->applyPendingChanges();
            TestGuitar guitar, same;
            Audio b (2, 512);
            for (int k = 0; k < 100; ++k) same.render (b, 48000.0);
            play (*p, guitar, 100);
            Result in, out;
            for (int k = 0; k < 170; ++k) { same.render (b, 48000.0); in.add (b, 2); }
            out = play (*p, guitar, 170);
            const float change = out.rmsDb() - in.rmsDb();
            shown << (source == 0 ? "  plugged in " : "  mic'd up ") << num (change, 1).paddedLeft (' ', 5) << " dB, peak " << num (out.peak);
            check (out.finite && out.peak <= 1.0f, name + ": no overs, peak " + num (out.peak));
            check (std::abs (change) < 3.5f, name + ": about as loud as the input (" + num (change, 1) + " dB)");
        }
        set (*p, ids::source, 0.0f);
        std::cout << "    " << name.paddedRight (' ', 26) << shown << "\n";
    }
    check (factory >= 25 && list.front().name == "Init" && categories.size() >= 6, juce::String (factory) + " factory presets in " + categories.joinIntoString (", "));
}
}
static test::Suite presetsOne ("processor: presets 1", [] { checkPresets (0); });
static test::Suite presetsTwo ("processor: presets 2", [] { checkPresets (1); });

static test::Suite presetFiles ("processor: user presets", []
{
    auto p = make();
    if (! test::homeIsScratch()) { std::cout << "  left out: it would write into " << p->presets.getUserDirectory().getFullPathName() << "\n"; return; }
    test::designState (*p);
    auto order = p->getModuleOrder();
    order.move (ModuleId::reverb, 2);
    p->setModuleOrder (order);
    check (p->presets.saveUserPreset ("Saved by the tests"), "a user preset is saved");
    const int index = p->presets.getCurrentIndex(), number = order.toNumber();
    p->setModuleOrder (ModuleOrder());
    setBand (*p, 3, "gain", -7);
    check (p->presets.isModified(), "a change is noticed");
    check (p->presets.loadPreset (index) && p->getModuleOrder().toNumber() == number && std::abs (raw (*p, "b4_gain") - 3.4f) < 0.01f, "it loads as it was, with its order");
    p->presets.getPresets()[(size_t) index].file.deleteFile();
    p->presets.rescanUserPresets();
});

static test::Suite abSuite ("processor: A / B and undo", []
{
    auto p = make();
    test::designState (*p);
    p->ab.toggle();
    auto order = p->getModuleOrder();
    order.move (ModuleId::delay, 0);
    p->setModuleOrder (order);
    setBand (*p, 3, "dyn_spectral", 1);
    p->applyPendingChanges();
    const int lateB = p->getLatencySamples();
    p->ab.toggle();
    p->applyPendingChanges();
    check (p->getModuleOrder().toNumber() == 0 && p->getLatencySamples() < lateB && latencyIsRight (*p), "A is as it was, with its latency");
    p->ab.toggle();
    st::pumpMessages (0.15);                       // without help: the timer
    check (p->getModuleOrder().toNumber() == order.toNumber() && p->getLatencySamples() == lateB, "B is as it was, with its latency");

    auto q = make();
    test::designState (*q);
    q->apvts.copyState();
    q->undoManager.clearUndoHistory();
    auto o = q->getModuleOrder();
    o.move (ModuleId::eq, 9);
    q->setModuleOrder (o);
    q->apvts.copyState();
    check (q->undoManager.undo() && q->getModuleOrder().toNumber() == 0, "undo takes a new order back");
    check (q->undoManager.redo() && q->getModuleOrder().toNumber() == o.toNumber(), "redo brings it again");
});

static test::Suite orders ("processor: any order of the effects", []
{
    auto p = make();
    everythingOn (*p);
    TestGuitar guitar;
    play (*p, guitar, 60);
    juce::Random rng (8);
    // a new order must not click: the largest step between two samples stays like that of the music itself
    auto largestStep = [&] (int blocks)
    {
        float step = 0.0f, last = 0.0f;
        bool first = true;
        Audio b (2, 512);
        for (int k = 0; k < blocks; ++k)
        {
            guitar.render (b, 48000.0);
            hostBlock (*p, b);
            for (int i = 0; i < 512; ++i) { const float v = b.getSample (0, i); if (! first) step = juce::jmax (step, std::abs (v - last)); last = v; first = false; }
        }
        return step;
    };
    const float normal = largestStep (200);
    float worst = 0.0f;
    bool ok = true;
    for (int i = 0; i < 25; ++i)
    {
        p->setModuleOrder (ModuleOrder::fromNumber (rng.nextInt (ModuleOrder::variants)));
        worst = juce::jmax (worst, largestStep (8));
        const auto r = play (*p, guitar, 2);
        ok = ok && r.finite && r.peak < 2.0f;
    }
    check (ok, "finite and bounded in 25 orders");
    check (worst < 1.6f * normal, "no clicks: largest step " + num (worst, 3) + ", the music's own " + num (normal, 3));
});

static test::Suite randomSuite ("processor: random setups", []
{
    auto p = make();
    juce::Random rng (77);
    TestGuitar guitar;
    bool finite = true;
    float loudest = 0.0f;
    for (int i = 0; i < 120; ++i)
    {
        randomise (*p, rng);
        set (*p, ids::limiterOn, 1);
        p->applyPendingChanges();
        play (*p, guitar, 8);
        const auto r = play (*p, guitar, 8);
        const float over = juce::Decibels::gainToDecibels (r.peak) - raw (*p, ids::limiter) - raw (*p, ids::outputGain);
        finite = finite && r.finite;
        loudest = juce::jmax (loudest, over);
        check (over < 0.6f, "setup " + juce::String (i) + ": the limiter holds, over by " + num (over, 1) + " dB");
    }
    for (int i = 0; i < 400; ++i)
    {
        for (int k = 0; k < 12; ++k) p->getParameters()[rng.nextInt (p->getParameters().size())]->setValueNotifyingHost (rng.nextFloat());
        if (i % 9 == 0) p->applyPendingChanges();
        finite = finite && play (*p, guitar, 1, 1 + rng.nextInt (700)).finite;
    }
    check (finite, "always finite");
    // and it recovers: back to nothing, the sound is the input again
    for (int l = 0; l < (int) Lock::count; ++l) p->setLocked ((Lock) l, false);
    set (*p, ids::bypass, 0);  set (*p, ids::noiseListen, 0);  set (*p, ids::squeakListen, 0);
    p->presets.loadPreset (0);
    p->applyPendingChanges();
    play (*p, guitar, 900);                        // a long hall rings out
    TestGuitar g (9);
    Audio in (2, 20480), out;
    g.render (in, 48000.0);
    out.makeCopyOf (in);
    for (int k = 0; k < 40; ++k) { Audio part (out.getArrayOfWritePointers(), 2, k * 512, 512); hostBlock (*p, part); }
    const int late = p->getLatencySamples(), n = 20480 - 4096 - late;
    Audio a (2, n), b (2, n);
    for (int c = 0; c < 2; ++c) { a.copyFrom (c, 0, in, c, 4096, n); b.copyFrom (c, 0, out, c, 4096 + late, n); }
    check (differenceDb (a, b) < -70.0f, "Init after all that: the input again (" + num (differenceDb (a, b), 1) + " dB)");
    std::cout << "    most above the ceiling " << num (loudest, 2) << " dB\n";
});

static test::Suite threads ("processor: changes while it plays", []
{
    auto p = make (48000.0, 128);
    test::designState (*p);
    std::atomic<bool> stop { false }, finite { true };
    std::atomic<int> blocks { 0 };
    std::thread audio ([&]
    {
        TestGuitar guitar;
        juce::Random rng (1);
        while (! stop.load())
        {
            if (! play (*p, guitar, 1, 1 + rng.nextInt (256)).finite) finite = false;
            if (rng.nextInt (50) == 0) p->reset();
            ++blocks;
        }
    });
    juce::Random rng (2);
    std::vector<juce::MemoryBlock> sessions (4);
    for (auto& s : sessions) { StAgProcessor d; randomise (d, rng); d.getStateInformation (s); }
    const auto end = juce::Time::getMillisecondCounterHiRes() + 4000.0;
    int rounds = 0;
    while (juce::Time::getMillisecondCounterHiRes() < end)
    {
        switch (rng.nextInt (9))
        {
            case 0: { auto& s = sessions[(size_t) rng.nextInt (4)]; p->setStateInformation (s.getData(), (int) s.getSize()); break; }
            case 1: p->presets.loadPreset (rng.nextInt ((int) p->presets.getPresets().size())); break;
            case 2: p->ab.toggle(); break;
            case 3: p->setModuleOrder (ModuleOrder::fromNumber (rng.nextInt (ModuleOrder::variants))); break;
            case 4: setBand (*p, rng.nextInt (8), "dyn_spectral", (float) rng.nextInt (2)); break;
            case 5: set (*p, ids::mic (rng.nextInt (2), "x"), rng.nextFloat()); break;
            case 6: { juce::MemoryBlock m; p->getStateInformation (m); break; }
            case 7: if (rng.nextBool()) p->startAnalysis(); else p->clearAnalysis(); break;
            default: p->undoManager.undo(); break;
        }
        st::pumpMessages (0.004);
        ++rounds;
    }
    stop = true;
    audio.join();
    st::pumpMessages (0.15);
    check (finite.load() && blocks > 100 && rounds > 50, juce::String (rounds) + " changes over " + juce::String (blocks.load()) + " blocks, always finite");
    check (latencyIsRight (*p), "the latency is right at the end");
});

static test::Suite brokenInput ("processor: broken input", []
{
    auto p = make();
    everythingOn (*p);
    TestGuitar guitar;
    play (*p, guitar, 20);
    for (float bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1.0e30f })
    {
        Audio b (2, 512);
        guitar.render (b, 48000.0);
        b.setSample (0, 100, bad);
        b.setSample (1, 300, -bad);
        hostBlock (*p, b);
        Result r;
        r.add (b, 2);
        check (r.finite && r.peak < 2.0f, "one bad sample goes in (" + juce::String (bad) + "), none comes out: peak " + num (r.peak));
        play (*p, guitar, 400);
        const auto after = play (*p, guitar, 60);
        check (after.finite && after.rmsDb() > -45.0f && after.rmsDb() < -8.0f, "and the sound goes on (" + num (after.rmsDb(), 1) + " dB)");
    }
    Audio b (2, 512);
    for (int k = 0; k < 1500; ++k) { b.clear(); hostBlock (*p, b); }
    check (b.getMagnitude (0, 512) < 1.0e-5f, "silence becomes silent: " + num (juce::Decibels::gainToDecibels (b.getMagnitude (0, 512), -300.0f), 0) + " dB");
});

static test::Suite instances ("processor: two instances and preparing again", []
{
    auto alone = make();
    everythingOn (*alone);
    alone->setNonRealtime (true);
    alone->prepareToPlay (48000.0, 512);
    const auto expected = render (*alone, 24000, 512);

    auto a = make();
    auto b = make (96000.0, 333);
    everythingOn (*a);
    a->setNonRealtime (true);
    a->prepareToPlay (48000.0, 512);
    juce::Random rng (4);
    TestGuitar theirs;
    TestGuitar ours (1);
    Audio got (2, 24000);
    ours.render (got, 48000.0);
    for (int k = 0; k < 24000; k += 512)
    {
        randomise (*b, rng);
        b->applyPendingChanges();
        play (*b, theirs, 1, 333);
        Audio part (got.getArrayOfWritePointers(), 2, k, juce::jmin (512, 24000 - k));
        hostBlock (*a, part);
    }
    check (differenceDb (expected, got) < -100.0f, "what another instance does changes nothing here (" + num (differenceDb (expected, got), 1) + " dB)");
    for (double fs : { 44100.0, 192000.0, 48000.0 }) { a->releaseResources(); a->setRateAndBufferSizeDetails (fs, 128); a->prepareToPlay (fs, 128); TestGuitar g; play (*a, g, 20, 128); }
    a->setRateAndBufferSizeDetails (48000.0, 512);
    a->prepareToPlay (48000.0, 512);
    const auto again = render (*a, 24000, 512);
    check (differenceDb (expected, again) < -60.0f, "prepared again it sounds like a fresh one (" + num (differenceDb (expected, again), 1) + " dB)");

    StAgProcessor early;                            // a host may ask for sound before anything else
    Audio s (2, 64);
    s.clear();
    juce::MidiBuffer midi;
    early.processBlock (s, midi);
    early.applyPendingChanges();
    early.reset();
    check (s.getMagnitude (0, 64) < 1.0e-6f, "a block before prepareToPlay does no harm");
});

#if JUCE_MAC
namespace
{
    // (no thread_local here: its first use on a thread allocates, which would call this again and again)
    std::atomic<bool> watched { false };
    std::atomic<int> allocations { 0 };
    pthread_t watchedThread {};
    void countAllocation (uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t)
    {
        if (watched.load() && pthread_equal (pthread_self(), watchedThread) != 0) ++allocations;
    }
}
#endif

static test::Suite realTime ("processor: no memory on the audio thread", []
{
   #if JUCE_MAC
    auto p = make();
    everythingOn (*p);
    TestGuitar guitar;
    play (*p, guitar, 10);
    Audio b (2, 512);
    juce::Random rng (6);
    juce::MidiBuffer midi;
    watchedThread = pthread_self();
    malloc_logger = countAllocation;
    watched = true;
    { juce::HeapBlock<char> probe ((size_t) rng.nextInt ({ 100, 200 })); asm volatile ("" : : "r" (probe.get()) : "memory"); }
    const int seen = allocations.exchange (0);
    for (int k = 0; k < 300; ++k)
    {
        watched = false;
        guitar.render (b, 48000.0);
        for (int i = 0; i < 4; ++i)                 // automation of anything that does not change the latency
            if (auto* prm = dynamic_cast<juce::RangedAudioParameter*> (p->getParameters()[rng.nextInt (p->getParameters().size())]); ! prm->paramID.endsWith ("dyn_spectral"))
                prm->setValueNotifyingHost (rng.nextFloat());
        if (k == 50) p->startAnalysis();
        watched = true;
        p->processBlock (b, midi);
        if (k % 60 == 0) p->reset();
    }
    watched = false;
    malloc_logger = nullptr;
    check (seen > 0, "(the counter works)");
    check (allocations.load() == 0, "processBlock asked for or released memory " + juce::String (allocations.load()) + " times in 300 blocks");
   #else
    std::cout << "  (checked on macOS)\n";
   #endif
});

static test::Suite cpu ("processor: CPU", []
{
    auto print = [] (const juce::String& what, const std::function<void (StAgProcessor&)>& setup)
    {
        auto p = make();
        setup (*p);
        p->applyPendingChanges();
        TestGuitar guitar;
        Audio source (2, 512 * 64), b (2, 512);
        guitar.render (source, 48000.0);
        double ms = 0.0, worst = 0.0;
        const int blocks = 600;
        juce::MidiBuffer midi;
        for (int k = -60; k < blocks; ++k)
        {
            for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, source, c, 512 * ((k + 60) % 64), 512);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            p->processBlock (b, midi);
            const auto t = juce::Time::getMillisecondCounterHiRes() - t0;
            if (k >= 0) { ms += t; worst = juce::jmax (worst, t); }
        }
        const double percent = 100.0 * ms / (blocks * 512 / 48.0);
        std::cout << "    " << what.paddedRight (' ', 46) << num (percent) << " % of one core, slowest block " << num (worst) << " ms of 10.67\n";
        check (percent < 30.0, what + " runs in real time with room");
    };
    print ("a new instance", [] (StAgProcessor&) {});
    print ("the approved design", [] (StAgProcessor& p) { test::designState (p); });
    print ("everything on", [] (StAgProcessor& p) { everythingOn (p); });
    print ("everything on, with spectral dynamics", [] (StAgProcessor& p) { everythingOn (p); setBand (p, 3, "dyn_spectral", 1); });
});

//==============================================================================
static test::Suite windowSuite ("processor: window opens and closes", []
{
    auto p = make();
    test::designState (*p);
    for (int i = 0; i < 4; ++i)
    {
        p->uiState.setProperty ("view", i % 2, nullptr);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        check (dynamic_cast<StAgEditor*> (ed.get()) != nullptr && ed->getWidth() > 0, "the window opens");
        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::Graphics g (img);
        ed->paintEntireComponent (g, true);
        p->presets.loadPreset (i + 1);
        st::pumpMessages (0.05);
    }
    p.reset();
    st::pumpMessages (0.05);
});
