#pragma once
#include "../Guitar.h"

namespace stag
{

/** Everything the engine is told, as plain values. The processor fills it from the parameters before every chunk (at most
    kMaxChunk samples), the displays use the same structs for their curves. Amounts are 0..1 unless a unit is named. */
constexpr int kMaxChunk = 64;

// The comparisons below are meant exactly: they tell whether anything at all changed (e.g. for a new design of the mics).
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wfloat-equal")

struct GuitarInfo
{
    GuitarShape shape = GuitarShape::dreadnought;
    GuitarStrings strings = GuitarStrings::steel;
    GuitarStyle style = GuitarStyle::strum;
    bool pluggedIn = true;
    bool operator== (const GuitarInfo&) const = default;
};

struct MicParams
{
    bool on = true;
    MicModel model = MicModel::small84;
    float x = 1.1f, y = -0.129f;        // where the mic stands (guitar:: coordinates)
    float distanceCm = 24.0f;           // from the top / the strings
    float angle = 0.0f;                 // degrees: 0 = straight at the guitar, + towards the sound hole
    float levelDb = 0.0f, pan = 0.0f;   // -1..1
    bool operator== (const MicParams&) const = default;
};

struct MicsParams
{
    bool on = false;                    // already false when mic'd up
    float blend = 0.7f;                 // 0 = pickup, 1 = mics
    bool align = true;                  // take out the time between the mics (and to the pickup)
    std::array<MicParams, numMics> mics;
    GuitarInfo guitar;
    bool operator== (const MicsParams&) const = default;
};

struct DeNoiseParams  { bool on = true, listen = false; float amount = 0.0f, thresholdDb = -55.0f, releaseMs = 80.0f; };
struct SqueakParams   { bool on = true, listen = false; float amount = 0.0f, sense = 0.5f, lowHz = 1600.0f, highHz = 9000.0f; GuitarInfo guitar; };
struct BodyParams
{
    bool on = true;
    float amount = 0.0f;                // how much of the body's own resonances comes back
    float size = 0.5f;                  // 0.5 = the chosen guitar shape, less = smaller, more = larger
    float warmth = 0.0f;                // -1..1
    float boom = 0.0f;                  // holds back notes that make the body boom
    GuitarInfo guitar;
    bool operator== (const BodyParams&) const = default;
};

/** One manual EQ band. */
struct BandParams
{
    bool used = false, on = true;
    Shape shape = Shape::bell;
    float freq = 1000.0f, gain = 0.0f, q = 1.0f;
    int slope = 1;
    Placement place = Placement::stereo;
    float depth = 0.0f;                 // %, like the 3D mode of ST EQ
    bool dynOn = true, dynAuto = true, spectral = false, tilt = true;
    float dynRange = 0.0f, threshold = -30.0f, attackMs = 10.0f, releaseMs = 150.0f, density = 50.0f;

    bool isActive() const noexcept { return used && on; }
    bool isDynamic() const noexcept { return used && dynOn && std::abs (dynRange) > 0.05f && st::dsp::eq::hasGain (shape); }
    bool isSpectral() const noexcept { return spectral && isDynamic(); }
    bool operator== (const BandParams&) const = default;
};

struct ProfileParams  { bool on = true; int target = 0; float blend = 0.7f, smooth = 0.4f; bool operator== (const ProfileParams&) const = default; };
/** The EQ: the profile first, the manual bands on top of it. Both apply at once. */
struct EqParams
{
    bool on = true, manualOn = true;
    float scale = 1.0f;                 // of the manual bands' gains
    ProfileParams profile;
    std::array<BandParams, limits::numBands> bands;
    bool needsSpectral() const noexcept { if (on && manualOn) for (auto& b : bands) if (b.on && b.isSpectral()) return true; return false; }
};

struct CompressParams { bool on = true; CompType type = CompType::smooth; float amount = 0.0f, attack = 0.5f, release = 0.5f, lowCutHz = 90.0f, mix = 1.0f, outputDb = 0.0f; GuitarStyle style = GuitarStyle::strum; };
struct SaturateParams { bool on = true; SatType type = SatType::tape; float drive = 0.0f, lowCutHz = 20.0f, mix = 1.0f, outputDb = 0.0f; };
struct WidenParams    { bool on = true; WidenType type = WidenType::natural; float width = 0.0f, timeMs = 14.0f, monoBelowHz = 150.0f; };
struct ChorusParams   { bool on = false; float mix = 0.2f, rateHz = 0.6f, depth = 0.4f, width = 0.8f, lowCutHz = 150.0f, highCutHz = 20000.0f; };
struct DelayParams    { bool on = false, pingPong = false; DelayType type = DelayType::analog; float mix = 0.12f, seconds = 0.35f, feedback = 0.25f, width = 0.6f, mod = 0.15f, duck = 0.0f, lowCutHz = 180.0f, highCutHz = 6000.0f; };
struct ReverbParams   { bool on = false; ReverbType type = ReverbType::room; float mix = 0.2f, decay = 1.6f, preDelayMs = 15.0f, size = 0.5f, width = 1.0f, duck = 0.0f, lowCutHz = 150.0f, highCutHz = 9000.0f; };

struct EngineSettings
{
    float inputDb = 0.0f, outputDb = 0.0f, limiterDb = 0.0f, refPitch = 440.0f;
    bool limiterOn = true, bypass = false;
    int order = 0;                      // ModuleOrder
    GuitarInfo guitar;
    MicsParams mics;
    DeNoiseParams noise;
    SqueakParams squeak;
    BodyParams body;
    EqParams eq;
    CompressParams comp;
    SaturateParams sat;
    WidenParams widen;
    ChorusParams chorus;
    DelayParams delay;
    ReverbParams reverb;
};

/** Highest peak since the last read (audio thread writes, one UI reader). */
struct PeakTap
{
    std::atomic<float> value { 0.0f };
    void push (float p) noexcept { if (p > value.load (std::memory_order_relaxed)) value.store (p, std::memory_order_relaxed); }
    float read() noexcept { return value.exchange (0.0f); }
};

JUCE_END_IGNORE_WARNINGS_GCC_LIKE

} // namespace stag
