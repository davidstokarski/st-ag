#pragma once
#include <st_shell/st_shell.h>

namespace stag
{

/** Parameter IDs. Permanent: never rename them after a release (sessions and presets depend on them). */
namespace ids
{
    // The strip
    inline const juce::String inputGain  = "in_gain";
    inline const juce::String source     = "source";          // Plugged In, Mic'd Up
    inline const juce::String shape      = "guitar_shape";
    inline const juce::String strings    = "guitar_strings";
    inline const juce::String style      = "guitar_style";
    inline const juce::String refPitch   = "ref_pitch";       // Hz of A4 (tuner)
    inline const juce::String limiterOn  = "lim_on";
    inline const juce::String limiter    = "lim_ceiling";
    inline const juce::String outputGain = "out_gain";
    inline const juce::String bypass     = "bypass";
    /** The order of the ten effects, as one number (see ModuleOrder). */
    inline const juce::String order      = "fx_order";

    // Virtual mics (plugged in only)
    inline const juce::String micsOn    = "vm_on";
    inline const juce::String micsBlend = "vm_blend";         // 0 = pickup, 100 = mics
    inline const juce::String micsAlign = "vm_align";
    /** mic 0 = strings, 1 = body. Suffixes: on, model, x, y, dist, angle, level, pan */
    inline juce::String mic (int mic, const juce::String& suffix) { return "vm" + juce::String (mic + 1) + "_" + suffix; }

    // De-Noise
    inline const juce::String noiseOn        = "noise_on";
    inline const juce::String noiseAmount    = "noise_amount";
    inline const juce::String noiseThreshold = "noise_threshold";
    inline const juce::String noiseRelease   = "noise_release";
    inline const juce::String noiseListen    = "noise_listen";      // session only
    // Squeak
    inline const juce::String squeakOn     = "squeak_on";
    inline const juce::String squeakAmount = "squeak_amount";
    inline const juce::String squeakSense  = "squeak_sense";
    inline const juce::String squeakLow    = "squeak_low";
    inline const juce::String squeakHigh   = "squeak_high";
    inline const juce::String squeakListen = "squeak_listen";       // session only
    // Body
    inline const juce::String bodyOn     = "body_on";
    inline const juce::String bodyAmount = "body_amount";
    inline const juce::String bodySize   = "body_size";
    inline const juce::String bodyWarmth = "body_warmth";
    inline const juce::String bodyBoom   = "body_boom";

    // EQ. Two layers that both apply: the profile (from the analysis) and the manual bands on top of it
    inline const juce::String eqOn          = "eq_on";
    inline const juce::String profileOn     = "prof_on";
    inline const juce::String profileTarget = "prof_target";
    inline const juce::String profileBlend  = "prof_blend";
    inline const juce::String profileSmooth = "prof_smooth";
    inline const juce::String manualOn      = "man_on";
    inline const juce::String manualScale   = "man_scale";
    /** Full ID: "b<n>_<suffix>", n = 1..8 */
    inline const juce::StringArray bandSuffixes { "used", "on", "shape", "freq", "gain", "q", "slope", "place", "depth",
                                                  "dyn_on", "dyn_range", "dyn_auto", "dyn_thresh", "dyn_attack", "dyn_release",
                                                  "dyn_spectral", "dyn_density", "dyn_tilt" };
    inline juce::String band (int band, const juce::String& suffix) { return "b" + juce::String (band + 1) + "_" + suffix; }

    // Compress
    inline const juce::String compOn      = "comp_on";
    inline const juce::String compAmount  = "comp_amount";
    inline const juce::String compType    = "comp_type";
    inline const juce::String compAttack  = "comp_attack";
    inline const juce::String compRelease = "comp_release";
    inline const juce::String compLowCut  = "comp_lowcut";          // of the detector
    inline const juce::String compMix     = "comp_mix";
    inline const juce::String compOutput  = "comp_output";
    // Saturate
    inline const juce::String satOn     = "sat_on";
    inline const juce::String satDrive  = "sat_drive";
    inline const juce::String satType   = "sat_type";
    inline const juce::String satLowCut = "sat_lowcut";
    inline const juce::String satMix    = "sat_mix";
    inline const juce::String satOutput = "sat_output";
    // Widen
    inline const juce::String widenOn    = "widen_on";
    inline const juce::String widenWidth = "widen_width";
    inline const juce::String widenType  = "widen_type";
    inline const juce::String widenTime  = "widen_time";
    inline const juce::String widenLow   = "widen_low";             // everything below stays in the middle
    // Chorus
    inline const juce::String chorusOn      = "cho_on";
    inline const juce::String chorusMix     = "cho_mix";
    inline const juce::String chorusRate    = "cho_rate";
    inline const juce::String chorusDepth   = "cho_depth";
    inline const juce::String chorusWidth   = "cho_width";
    inline const juce::String chorusLowCut  = "cho_lowcut";
    inline const juce::String chorusHighCut = "cho_highcut";
    // Delay
    inline const juce::String delayOn       = "dly_on";
    inline const juce::String delayMix      = "dly_mix";
    inline const juce::String delayType     = "dly_type";
    inline const juce::String delaySync     = "dly_sync";
    inline const juce::String delayTime     = "dly_time";
    inline const juce::String delayNote     = "dly_note";
    inline const juce::String delayFeedback = "dly_feedback";
    inline const juce::String delayPingPong = "dly_pingpong";
    inline const juce::String delayWidth    = "dly_width";
    inline const juce::String delayMod      = "dly_mod";
    inline const juce::String delayDuck     = "dly_duck";
    inline const juce::String delayLowCut   = "dly_lowcut";
    inline const juce::String delayHighCut  = "dly_highcut";
    // Reverb
    inline const juce::String reverbOn       = "rev_on";
    inline const juce::String reverbMix      = "rev_mix";
    inline const juce::String reverbType     = "rev_type";
    inline const juce::String reverbDecay    = "rev_decay";
    inline const juce::String reverbPreDelay = "rev_predelay";
    inline const juce::String reverbSize     = "rev_size";
    inline const juce::String reverbWidth    = "rev_width";
    inline const juce::String reverbDuck     = "rev_duck";
    inline const juce::String reverbLowCut   = "rev_lowcut";
    inline const juce::String reverbHighCut  = "rev_highcut";
}

//==============================================================================
// Choices. Their order is permanent, new ones go to the end.
enum class Source { pluggedIn, micdUp };
enum class GuitarShape { dreadnought, concert, jumbo, parlor, classical, count };
enum class GuitarStrings { steel, nylon, twelve };
enum class GuitarStyle { strum, fingers, pick };
enum class CompType { smooth, punch, multi };
enum class SatType { tape, tube, edge };
enum class WidenType { natural, doubled };
enum class DelayType { clean, analog, tape };
enum class ReverbType { room, plate, hall };
enum class Placement { stereo, left, right, mid, side };
using Shape = st::dsp::EqShape;

/** The eight microphones. Named by type and a number, never by a maker. */
enum class MicModel { small84, small451, small81, large87, large414, tube67, ribbon121, dynamic57, count };
const char* micName (MicModel);          // "Small 84"
const char* micCharacter (MicModel);     // "Natural"
/** Which microphone a virtual mic is: 0 listens to the strings, 1 to the body. */
enum MicSlot { stringsMic, bodyMic, numMics };

/** The ten effects in their factory order. */
enum class ModuleId { deNoise, squeak, body, eq, compress, saturate, widen, chorus, delay, reverb, count };
constexpr int kNumModules = (int) ModuleId::count;
const char* moduleName (ModuleId);
/** The switch and the one control on the closed card. */
juce::String moduleSwitch (ModuleId);
juce::String moduleAmount (ModuleId);

/** The order of the ten effects. One number from 0 to 10! - 1 stands for each arrangement (0 = factory order), so the order is
    a single parameter: it travels with presets, undo and A/B like any other setting. */
struct ModuleOrder
{
    static constexpr int variants = 3628800;
    std::array<ModuleId, kNumModules> modules { ModuleId::deNoise, ModuleId::squeak, ModuleId::body, ModuleId::eq, ModuleId::compress,
                                                ModuleId::saturate, ModuleId::widen, ModuleId::chorus, ModuleId::delay, ModuleId::reverb };
    static ModuleOrder fromNumber (int) noexcept;
    int toNumber() const noexcept;
    /** Moves an effect to a place (0 = first); the others close up. */
    void move (ModuleId, int place) noexcept;
    int placeOf (ModuleId) const noexcept;
    juce::String toText() const;
};

namespace limits
{
    constexpr int numBands = 8;
    constexpr float refPitchMin = 420.0f, refPitchMax = 460.0f;
    constexpr float micXMin = -0.15f, micXMax = 1.75f, micYMin = -0.62f, micYMax = 0.62f;    // see Guitar.h
    constexpr float micNear = 5.0f, micFar = 100.0f;                                          // cm
}

inline const juce::StringArray shapeNames { "Bell", "Low Shelf", "Low Cut", "High Shelf", "High Cut", "Notch", "Band Pass", "Tilt Shelf" };
inline const juce::StringArray slopeNames { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "30 dB/oct", "36 dB/oct", "48 dB/oct" };
inline const juce::StringArray placementNames { "Stereo", "Left", "Right", "Mid", "Side" };
inline const juce::StringArray profileNames { "Balanced", "Warm", "Bright Strum", "Fingerstyle", "Folk", "Pop Layer", "Solo", "Vintage" };
inline const juce::StringArray guitarShapeNames { "Dreadnought", "Concert", "Jumbo", "Parlor", "Classical" };
inline const juce::StringArray guitarStringNames { "Steel", "Nylon", "12-String" };
inline const juce::StringArray guitarStyleNames { "Strum", "Fingers", "Pick" };

/** Slope index -> filter order (6 dB/oct per order). */
inline int slopeToOrder (int slopeIndex) noexcept
{
    static constexpr int orders[] = { 1, 2, 3, 4, 5, 6, 8 };
    return orders[juce::jlimit (0, 6, slopeIndex)];
}

/** Note values for synced times: name and length in quarter notes. */
struct NoteValue { const char* name; float quarters; };
const std::vector<NoteValue>& getNoteValues();
juce::StringArray getNoteValueNames();

//==============================================================================
/** Settings a preset can leave alone (locks). Locked groups keep their values when a preset loads. */
enum class Lock { input, source, guitar, mics, limiter, output, count };
const char* lockName (Lock);
juce::StringArray lockParameters (Lock);
/** Locked unless the user says otherwise: what describes the guitar and the recording, not the sound. */
constexpr int defaultLocks = (1 << (int) Lock::input) | (1 << (int) Lock::source) | (1 << (int) Lock::guitar);
/** Parameters that belong to the session, never to a preset or an A/B slot. */
juce::StringArray getSessionParameters();

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

} // namespace stag
