#pragma once
#include "Settings.h"

namespace stag::sound
{

/*  What is known about how acoustic guitars, pickups and microphones sound, as smooth curves in dB and a list of resonances.
    Pure functions without allocation: the virtual mics, the Body effect and the displays all draw on them, so a picture and
    what is heard cannot drift apart. */

/** A bell over log frequency: `width` in octaves (standard deviation). */
inline float hump (float hz, float centre, float width, float db) noexcept
{
    const float o = std::log2 (juce::jmax (1.0f, hz) / centre) / width;
    return db * std::exp (-0.5f * o * o);
}
/** A step over log frequency: 0 dB below, `db` above, 10..90 % within about 2 * width octaves. */
inline float step (float hz, float centre, float width, float db) noexcept
{
    return db / (1.0f + std::exp (-2.2f * std::log2 (juce::jmax (1.0f, hz) / centre) / width));
}
/** Roll-off of `order` poles (Butterworth magnitude), <= 0 dB. */
inline float lowCut (float hz, float corner, int order) noexcept  { return -10.0f * std::log10 (1.0f + std::pow (corner / juce::jmax (1.0f, hz), 2.0f * (float) order)); }
inline float highCut (float hz, float corner, int order) noexcept { return -10.0f * std::log10 (1.0f + std::pow (hz / corner, 2.0f * (float) order)); }

/** How a microphone hears: its polar pattern and size. */
struct MicTraits
{
    float gradient;      // share of the velocity part: 0.5 = cardioid, 1 = figure of eight
    float offAxis;       // treble lost at 90 degrees (dB), grows with the size of the capsule
    float offAxisHz;     // where that loss sets in
};
const MicTraits& micTraits (MicModel) noexcept;
/** On-axis response far away, 0 dB at 1 kHz. */
float micDb (MicModel, float hz) noexcept;

/** The tone of a microphone in its place. Set up once, then cheap to ask at many frequencies. */
class PlacedTone
{
public:
    explicit PlacedTone (const MicParams&) noexcept;
    /** dB, 0 at 1 kHz. Smooth: the resonances of the body come on top of it. */
    float db (float hz) const noexcept { return raw (hz) - at1k; }

    float distance;         // cm, plus the extra way when the mic stands beside or behind the body
    float outside;          // 0 = in front of the guitar, 1 = beside or behind it

private:
    enum Place { fret12, hole, bridge, lowerBout, upperBout, neck, numPlaces };
    std::array<float, numPlaces> weight {};
    MicModel model;
    float near, side, offAxis, proximity, proximityFar, gradient, at1k = 0.0f;
    float raw (float hz) const noexcept;
};

/** Way of the sound to a mic (cm): from the part of the guitar it mostly hears. */
float pathCm (const MicParams&) noexcept;
constexpr float cmPerMs = 34.3f;

/** What turns an undersaddle pickup into the sound in front of the guitar: the honk out, the body in, the glassy top off. */
float pickupCorrectionDb (GuitarStrings, float hz) noexcept;
/** Broad character of a guitar shape. */
float shapeDb (GuitarShape, float hz) noexcept;

/** The lowest resonances of a guitar (Hz): the air in the body, the top, the back, then the first two crosswise ones of the top. */
struct BodyTuning { float air, top, back, cross, along; };
BodyTuning bodyTuning (GuitarShape, GuitarStrings) noexcept;

/** How much a frequency counts for loudness: the spectrum of a strummed guitar through the K curve (power, not normalised). */
float loudnessWeight (float hz) noexcept;

} // namespace stag::sound
