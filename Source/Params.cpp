#include "Params.h"
#include "Guitar.h"

namespace stag
{

using namespace st::params;

//==============================================================================
const char* micName (MicModel m)
{
    static const char* names[] = { "Small 84", "Small 451", "Small 81", "Large 87", "Large 414", "Tube 67", "Ribbon 121", "Dynamic 57" };
    return names[juce::jlimit (0, (int) MicModel::count - 1, (int) m)];
}

const char* micCharacter (MicModel m)
{
    static const char* names[] = { "Natural", "Crisp", "Even", "Full", "Open", "Warm", "Smooth", "Punchy" };
    return names[juce::jlimit (0, (int) MicModel::count - 1, (int) m)];
}

const char* moduleName (ModuleId m)
{
    static const char* names[] = { "De-Noise", "Squeak", "Body", "EQ", "Compress", "Saturate", "Widen", "Chorus", "Delay", "Reverb" };
    return names[juce::jlimit (0, kNumModules - 1, (int) m)];
}

juce::String moduleSwitch (ModuleId m)
{
    const juce::String all[] = { ids::noiseOn, ids::squeakOn, ids::bodyOn, ids::eqOn, ids::compOn, ids::satOn, ids::widenOn, ids::chorusOn, ids::delayOn, ids::reverbOn };
    return all[juce::jlimit (0, kNumModules - 1, (int) m)];
}

juce::String moduleAmount (ModuleId m)
{
    const juce::String all[] = { ids::noiseAmount, ids::squeakAmount, ids::bodyAmount, ids::manualScale, ids::compAmount, ids::satDrive, ids::widenWidth,
                                 ids::chorusMix, ids::delayMix, ids::reverbMix };
    return all[juce::jlimit (0, kNumModules - 1, (int) m)];
}

ModuleOrder ModuleOrder::fromNumber (int number) noexcept
{
    ModuleOrder o;
    auto left = o.modules;
    int n = juce::jlimit (0, variants - 1, number), weight = variants;
    for (int place = 0; place < kNumModules; ++place)
    {
        weight /= kNumModules - place;
        const int pick = n / weight;
        n %= weight;
        o.modules[(size_t) place] = left[(size_t) pick];
        for (int i = pick; i + 1 < kNumModules - place; ++i) left[(size_t) i] = left[(size_t) i + 1];
    }
    return o;
}

int ModuleOrder::toNumber() const noexcept
{
    int n = 0, weight = variants;
    for (int place = 0; place < kNumModules; ++place)
    {
        weight /= kNumModules - place;
        int smaller = 0;
        for (int i = place + 1; i < kNumModules; ++i) if (modules[(size_t) i] < modules[(size_t) place]) ++smaller;
        n += smaller * weight;
    }
    return n;
}

int ModuleOrder::placeOf (ModuleId m) const noexcept
{
    for (int i = 0; i < kNumModules; ++i) if (modules[(size_t) i] == m) return i;
    return -1;
}

void ModuleOrder::move (ModuleId m, int place) noexcept
{
    int at = placeOf (m);
    if (at < 0) return;
    place = juce::jlimit (0, kNumModules - 1, place);
    for (; at < place; ++at) std::swap (modules[(size_t) at], modules[(size_t) at + 1]);
    for (; at > place; --at) std::swap (modules[(size_t) at], modules[(size_t) at - 1]);
}

juce::String ModuleOrder::toText() const
{
    juce::StringArray names;
    for (auto m : modules) names.add (moduleName (m));
    return names.joinIntoString (", ");
}

const std::vector<NoteValue>& getNoteValues()
{
    static const std::vector<NoteValue> values {
        { "1/32", 0.125f }, { "1/16T", 1.0f / 6.0f }, { "1/16", 0.25f }, { "1/16D", 0.375f }, { "1/8T", 1.0f / 3.0f }, { "1/8", 0.5f },
        { "1/8D", 0.75f }, { "1/4T", 2.0f / 3.0f }, { "1/4", 1.0f }, { "1/4D", 1.5f }, { "1/2T", 4.0f / 3.0f }, { "1/2", 2.0f },
        { "1/2D", 3.0f }, { "1 bar", 4.0f }, { "2 bars", 8.0f }, { "4 bars", 16.0f } };
    return values;
}

juce::StringArray getNoteValueNames()
{
    juce::StringArray names;
    for (auto& v : getNoteValues()) names.add (v.name);
    return names;
}

//==============================================================================
const char* lockName (Lock l)
{
    switch (l)
    {
        case Lock::input:   return "Input gain";
        case Lock::source:  return "Plugged in / Mic'd up";
        case Lock::guitar:  return "Guitar and reference pitch";
        case Lock::mics:    return "Virtual mics";
        case Lock::limiter: return "Limiter";
        case Lock::output:  return "Output gain";
        case Lock::count:
        default:            return "";
    }
}

juce::StringArray lockParameters (Lock l)
{
    switch (l)
    {
        case Lock::input:   return { ids::inputGain };
        case Lock::source:  return { ids::source };
        case Lock::guitar:  return { ids::shape, ids::strings, ids::style, ids::refPitch };
        case Lock::mics:
        {
            juce::StringArray a { ids::micsOn, ids::micsBlend, ids::micsAlign };
            for (int m = 0; m < numMics; ++m)
                for (auto* s : { "on", "model", "x", "y", "dist", "angle", "level", "pan" }) a.add (ids::mic (m, s));
            return a;
        }
        case Lock::limiter: return { ids::limiterOn, ids::limiter };
        case Lock::output:  return { ids::outputGain };
        case Lock::count:
        default: return {};
    }
}

juce::StringArray getSessionParameters() { return { ids::noiseListen, ids::squeakListen, ids::bypass }; }

//==============================================================================
namespace
{
    float number (const juce::String& s, LoneComma lone = LoneComma::decimal) { return plainNumbers (s, lone).retainCharacters ("-+.0123456789").getFloatValue(); }

    juce::AudioParameterFloatAttributes whole (const juce::String& unit, bool plus = true, int decimals = 0)
    {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([unit, plus, decimals] (float v, int)
            {
                auto text = decimals > 0 ? juce::String (v, decimals) : juce::String (juce::roundToInt (v));
                if (text.getFloatValue() == 0.0f) text = text.trimCharactersAtStart ("-");      // never "-0.0"
                return (plus && text.getFloatValue() > 0.0f ? "+" : "") + text + (unit.isNotEmpty() ? " " + unit : juce::String());
            })
            .withValueFromStringFunction ([] (const juce::String& s) { return number (s); })
            .withLabel (unit);
    }

    juce::AudioParameterFloatAttributes panText()
    {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int)
            {
                const int p = juce::roundToInt (v);
                return p == 0 ? juce::String ("C") : juce::String (std::abs (p)) + (p < 0 ? "L" : "R");
            })
            .withValueFromStringFunction ([] (const juce::String& s)
            {
                const auto t = s.trim().toLowerCase();
                if (t.startsWithChar ('c')) return 0.0f;
                const float v = number (t);
                return t.endsWithChar ('l') ? -std::abs (v) : v;
            });
    }

    juce::AudioParameterFloatAttributes degrees()
    {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v)) + juce::String::charToString (0x00b0); })
            .withValueFromStringFunction ([] (const juce::String& s) { return number (s); });
    }

    juce::AudioParameterFloatAttributes seconds()
    {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return juce::String (v, v < 10.0f ? 2 : 1) + " s"; })
            .withValueFromStringFunction ([] (const juce::String& s) { return s.trim().endsWithIgnoreCase ("ms") ? number (s, LoneComma::group) * 0.001f : number (s); })
            .withLabel ("s");
    }

    juce::AudioParameterFloatAttributes refHz()
    {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " Hz"; })
            .withValueFromStringFunction ([] (const juce::String& s) { return number (s); })
            .withLabel ("Hz");
    }

    juce::AudioParameterFloatAttributes lowCutHz()
    {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return v <= 20.5f ? juce::String ("Off") : formatHz (v); })
            .withValueFromStringFunction ([] (const juce::String& s) { return s.containsIgnoreCase ("off") ? 20.0f : parseHz (s); })
            .withLabel ("Hz");
    }

    juce::AudioParameterFloatAttributes highCutHz()
    {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return v >= 19900.0f ? juce::String ("Off") : formatHz (v); })
            .withValueFromStringFunction ([] (const juce::String& s) { return s.containsIgnoreCase ("off") ? 20000.0f : parseHz (s); })
            .withLabel ("Hz");
    }

    using Group = juce::AudioProcessorParameterGroup;
    std::unique_ptr<Group> group (const char* id, const char* name) { return std::make_unique<Group> (id, name, " | "); }

    std::unique_ptr<juce::AudioParameterFloat> percent (const juce::String& id, const juce::String& name, float def, bool bipolar = false)
    {
        return makeFloat (id, name, linear (bipolar ? -100.0f : 0.0f, 100.0f, 0.1f), def, percentAttributes (bipolar));
    }

    std::unique_ptr<juce::AudioParameterFloat> gain (const juce::String& id, const juce::String& name, float range, float def = 0.0f)
    {
        return makeFloat (id, name, linear (-range, range, 0.01f), def, dbAttributes (1));
    }

}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    {
        auto g = group ("global", "Global");
        g->addChild (gain (ids::inputGain, "Input Gain", 24.0f));
        g->addChild (makeChoice (ids::source, "Source", { "Plugged In", "Mic'd Up" }, 0));
        g->addChild (makeChoice (ids::shape, "Guitar Shape", guitarShapeNames, 0));
        g->addChild (makeChoice (ids::strings, "Guitar Strings", guitarStringNames, 0));
        g->addChild (makeChoice (ids::style, "Playing Style", guitarStyleNames, 0));
        g->addChild (makeFloat (ids::refPitch, "Reference Pitch", linear (limits::refPitchMin, limits::refPitchMax, 0.1f), 440.0f, refHz()));
        g->addChild (makeBool (ids::limiterOn, "Limiter", true));
        g->addChild (makeFloat (ids::limiter, "Limiter Ceiling", linear (-12.0f, 0.0f, 0.01f), 0.0f, dbAttributes (1)));
        g->addChild (gain (ids::outputGain, "Output Gain", 24.0f));
        g->addChild (makeBool (ids::bypass, "Bypass", false));
        g->addChild (makeFloat (ids::order, "Effect Order", linear (0.0f, (float) (ModuleOrder::variants - 1), 1.0f), 0.0f,
                                juce::AudioParameterFloatAttributes()
                                    .withStringFromValueFunction ([] (float v, int) { return ModuleOrder::fromNumber (juce::roundToInt (v)).toText(); })
                                    .withValueFromStringFunction ([] (const juce::String& t) { return number (t); })
                                    .withAutomatable (false)));
        layout.add (std::move (g));
    }
    {
        auto g = group ("mics", "Virtual Mics");
        g->addChild (makeBool (ids::micsOn, "Virtual Mics", false));
        g->addChild (percent (ids::micsBlend, "Pickup / Mics", 70.0f));
        g->addChild (makeBool (ids::micsAlign, "Align Phase", true));
        juce::StringArray models;
        for (int i = 0; i < (int) MicModel::count; ++i) models.add (micName ((MicModel) i));
        for (int m = 0; m < numMics; ++m)
        {
            const bool body = m == bodyMic;
            const juce::String n = body ? "Body Mic " : "Strings Mic ";
            auto id = [m] (const char* s) { return ids::mic (m, s); };
            g->addChild (makeBool (id ("on"), n + "On", true));
            g->addChild (makeChoice (id ("model"), n + "Model", models, body ? (int) MicModel::ribbon121 : (int) MicModel::small84));
            g->addChild (makeFloat (id ("x"), n + "Position", linear (limits::micXMin, limits::micXMax, 0.001f), body ? 0.17f : 1.1f, whole ("", false, 3)));
            g->addChild (makeFloat (id ("y"), n + "Side", linear (limits::micYMin, limits::micYMax, 0.001f), body ? 0.19f : -0.129f, whole ("", true, 3)));
            g->addChild (makeFloat (id ("dist"), n + "Distance", skewed (limits::micNear, limits::micFar, 30.0f), body ? 40.0f : 24.0f, whole ("cm", false)));
            g->addChild (makeFloat (id ("angle"), n + "Angle", linear (-90.0f, 90.0f, 1.0f), body ? -10.0f : 15.0f, degrees()));
            g->addChild (makeFloat (id ("level"), n + "Level", linear (-24.0f, 8.0f, 0.01f), body ? -3.0f : 0.0f, dbAttributes (1)));
            g->addChild (makeFloat (id ("pan"), n + "Pan", linear (-100.0f, 100.0f, 1.0f), body ? -25.0f : 20.0f, panText()));
        }
        layout.add (std::move (g));
    }
    {
        auto g = group ("denoise", "De-Noise");
        g->addChild (makeBool (ids::noiseOn, "De-Noise", true));
        g->addChild (percent (ids::noiseAmount, "De-Noise Amount", 0.0f));
        g->addChild (makeFloat (ids::noiseThreshold, "De-Noise Threshold", linear (-90.0f, -20.0f, 0.1f), -55.0f, dbAttributes (1)));
        g->addChild (makeFloat (ids::noiseRelease, "De-Noise Release", skewed (5.0f, 500.0f, 80.0f), 80.0f, msAttributes()));
        g->addChild (makeBool (ids::noiseListen, "De-Noise Listen", false));
        layout.add (std::move (g));
    }
    {
        auto g = group ("squeak", "Squeak");
        g->addChild (makeBool (ids::squeakOn, "Squeak", true));
        g->addChild (percent (ids::squeakAmount, "Squeak Amount", 0.0f));
        g->addChild (percent (ids::squeakSense, "Squeak Sensitivity", 50.0f));
        g->addChild (makeFloat (ids::squeakLow, "Squeak Low", logarithmic (500.0f, 6000.0f), 1600.0f, hzAttributes()));
        g->addChild (makeFloat (ids::squeakHigh, "Squeak High", logarithmic (3000.0f, 18000.0f), 9000.0f, hzAttributes()));
        g->addChild (makeBool (ids::squeakListen, "Squeak Listen", false));
        layout.add (std::move (g));
    }
    {
        auto g = group ("body", "Body");
        g->addChild (makeBool (ids::bodyOn, "Body", true));
        g->addChild (percent (ids::bodyAmount, "Body Amount", 0.0f));
        g->addChild (percent (ids::bodySize, "Body Size", 50.0f));
        g->addChild (percent (ids::bodyWarmth, "Body Warmth", 0.0f, true));
        g->addChild (percent (ids::bodyBoom, "Body Tame Boom", 0.0f));
        layout.add (std::move (g));
    }
    {
        auto g = group ("eq", "EQ");
        g->addChild (makeBool (ids::eqOn, "EQ", true));
        g->addChild (makeBool (ids::profileOn, "EQ Profile", true));
        g->addChild (makeChoice (ids::profileTarget, "EQ Profile Target", profileNames, 0));
        g->addChild (percent (ids::profileBlend, "EQ Profile Blend", 70.0f));
        g->addChild (percent (ids::profileSmooth, "EQ Profile Smooth", 40.0f));
        g->addChild (makeBool (ids::manualOn, "EQ Manual", true));
        g->addChild (makeFloat (ids::manualScale, "EQ Gain Scale", linear (0.0f, 200.0f, 0.1f), 100.0f, percentAttributes (false)));
        layout.add (std::move (g));
    }
    for (int b = 0; b < limits::numBands; ++b)
    {
        const auto n = "Band " + juce::String (b + 1) + " ";
        auto id = [b] (const char* s) { return ids::band (b, s); };
        auto g = std::make_unique<Group> ("band" + juce::String (b + 1), "Band " + juce::String (b + 1), " | ");
        g->addChild (makeBool (id ("used"), n + "Used", false));
        g->addChild (makeBool (id ("on"), n + "On", true));
        g->addChild (makeChoice (id ("shape"), n + "Shape", shapeNames, 0));
        g->addChild (makeFloat (id ("freq"), n + "Frequency", logarithmic (20.0f, 20000.0f), 1000.0f, hzAttributes()));
        g->addChild (makeFloat (id ("gain"), n + "Gain", linear (-24.0f, 24.0f, 0.01f), 0.0f, dbAttributes (1)));
        g->addChild (makeFloat (id ("q"), n + "Q", logarithmic (0.1f, 30.0f), 1.0f, whole ("", false, 2)));
        g->addChild (makeChoice (id ("slope"), n + "Slope", slopeNames, 1));
        g->addChild (makeChoice (id ("place"), n + "Stereo Placement", placementNames, 0));
        g->addChild (percent (id ("depth"), n + "Depth", 0.0f));
        g->addChild (makeBool (id ("dyn_on"), n + "Dynamics", true));
        g->addChild (makeFloat (id ("dyn_range"), n + "Dynamic Range", linear (-24.0f, 24.0f, 0.01f), 0.0f, dbAttributes (1)));
        g->addChild (makeBool (id ("dyn_auto"), n + "Auto Threshold", true));
        g->addChild (makeFloat (id ("dyn_thresh"), n + "Threshold", linear (-80.0f, 0.0f, 0.01f), -30.0f, dbAttributes (1)));
        g->addChild (makeFloat (id ("dyn_attack"), n + "Attack", skewed (0.1f, 500.0f, 15.0f, 0.01f), 10.0f, msAttributes()));
        g->addChild (makeFloat (id ("dyn_release"), n + "Release", skewed (5.0f, 3000.0f, 200.0f, 0.1f), 150.0f, msAttributes()));
        g->addChild (makeBool (id ("dyn_spectral"), n + "Spectral Dynamics", false));
        g->addChild (percent (id ("dyn_density"), n + "Spectral Density", 50.0f));
        g->addChild (makeBool (id ("dyn_tilt"), n + "Spectral Tilt", true));
        layout.add (std::move (g));
    }
    {
        auto g = group ("compress", "Compress");
        g->addChild (makeBool (ids::compOn, "Compress", true));
        g->addChild (percent (ids::compAmount, "Compress Amount", 0.0f));
        g->addChild (makeChoice (ids::compType, "Compress Type", { "Smooth", "Punch", "Multi" }, 0));
        g->addChild (percent (ids::compAttack, "Compress Attack", 50.0f));
        g->addChild (percent (ids::compRelease, "Compress Release", 50.0f));
        g->addChild (makeFloat (ids::compLowCut, "Compress Detector Low Cut", logarithmic (20.0f, 500.0f), 90.0f, lowCutHz()));
        g->addChild (percent (ids::compMix, "Compress Mix", 100.0f));
        g->addChild (gain (ids::compOutput, "Compress Output", 12.0f));
        layout.add (std::move (g));
    }
    {
        auto g = group ("saturate", "Saturate");
        g->addChild (makeBool (ids::satOn, "Saturate", true));
        g->addChild (percent (ids::satDrive, "Saturate Drive", 0.0f));
        g->addChild (makeChoice (ids::satType, "Saturate Type", { "Tape", "Tube", "Edge" }, 0));
        g->addChild (makeFloat (ids::satLowCut, "Saturate Low Cut", logarithmic (20.0f, 2000.0f), 20.0f, lowCutHz()));
        g->addChild (percent (ids::satMix, "Saturate Mix", 100.0f));
        g->addChild (gain (ids::satOutput, "Saturate Output", 12.0f));
        layout.add (std::move (g));
    }
    {
        auto g = group ("widen", "Widen");
        g->addChild (makeBool (ids::widenOn, "Widen", true));
        g->addChild (percent (ids::widenWidth, "Widen Width", 0.0f));
        g->addChild (makeChoice (ids::widenType, "Widen Type", { "Natural", "Doubled" }, 0));
        g->addChild (makeFloat (ids::widenTime, "Widen Time", linear (4.0f, 40.0f, 0.1f), 14.0f, msAttributes()));
        g->addChild (makeFloat (ids::widenLow, "Widen Mono Below", logarithmic (20.0f, 1000.0f), 150.0f, lowCutHz()));
        layout.add (std::move (g));
    }
    {
        auto g = group ("chorus", "Chorus");
        g->addChild (makeBool (ids::chorusOn, "Chorus", false));
        g->addChild (percent (ids::chorusMix, "Chorus Mix", 20.0f));
        g->addChild (makeFloat (ids::chorusRate, "Chorus Rate", logarithmic (0.05f, 8.0f), 0.6f, whole ("Hz", false, 2)));
        g->addChild (percent (ids::chorusDepth, "Chorus Depth", 40.0f));
        g->addChild (percent (ids::chorusWidth, "Chorus Width", 80.0f));
        g->addChild (makeFloat (ids::chorusLowCut, "Chorus Low Cut", logarithmic (20.0f, 2000.0f), 150.0f, lowCutHz()));
        g->addChild (makeFloat (ids::chorusHighCut, "Chorus High Cut", logarithmic (1000.0f, 20000.0f), 20000.0f, highCutHz()));
        layout.add (std::move (g));
    }
    {
        auto g = group ("delay", "Delay");
        const auto notes = getNoteValueNames();
        g->addChild (makeBool (ids::delayOn, "Delay", false));
        g->addChild (percent (ids::delayMix, "Delay Mix", 12.0f));
        g->addChild (makeChoice (ids::delayType, "Delay Type", { "Clean", "Analog", "Tape" }, 1));
        g->addChild (makeBool (ids::delaySync, "Delay Sync", true));
        g->addChild (makeFloat (ids::delayTime, "Delay Time", skewed (1.0f, 2000.0f, 350.0f), 350.0f, msAttributes()));
        g->addChild (makeChoice (ids::delayNote, "Delay Note", notes, notes.indexOf ("1/8D")));
        g->addChild (percent (ids::delayFeedback, "Delay Feedback", 25.0f));
        g->addChild (makeBool (ids::delayPingPong, "Delay Ping-Pong", false));
        g->addChild (percent (ids::delayWidth, "Delay Width", 60.0f));
        g->addChild (percent (ids::delayMod, "Delay Modulation", 15.0f));
        g->addChild (percent (ids::delayDuck, "Delay Duck", 0.0f));
        g->addChild (makeFloat (ids::delayLowCut, "Delay Low Cut", logarithmic (20.0f, 2000.0f), 180.0f, lowCutHz()));
        g->addChild (makeFloat (ids::delayHighCut, "Delay High Cut", logarithmic (1000.0f, 20000.0f), 6000.0f, highCutHz()));
        layout.add (std::move (g));
    }
    {
        auto g = group ("reverb", "Reverb");
        g->addChild (makeBool (ids::reverbOn, "Reverb", false));
        g->addChild (percent (ids::reverbMix, "Reverb Mix", 20.0f));
        g->addChild (makeChoice (ids::reverbType, "Reverb Type", { "Room", "Plate", "Hall" }, 0));
        g->addChild (makeFloat (ids::reverbDecay, "Reverb Decay", logarithmic (0.1f, 20.0f), 1.6f, seconds()));
        g->addChild (makeFloat (ids::reverbPreDelay, "Reverb Pre-Delay", skewed (0.0f, 250.0f, 40.0f), 15.0f, msAttributes()));
        g->addChild (percent (ids::reverbSize, "Reverb Size", 50.0f));
        g->addChild (percent (ids::reverbWidth, "Reverb Width", 100.0f));
        g->addChild (percent (ids::reverbDuck, "Reverb Duck", 0.0f));
        g->addChild (makeFloat (ids::reverbLowCut, "Reverb Low Cut", logarithmic (20.0f, 2000.0f), 150.0f, lowCutHz()));
        g->addChild (makeFloat (ids::reverbHighCut, "Reverb High Cut", logarithmic (1000.0f, 20000.0f), 9000.0f, highCutHz()));
        layout.add (std::move (g));
    }
    return layout;
}

} // namespace stag
