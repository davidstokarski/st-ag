#pragma once
#include "Params.h"

namespace stag
{

/** The guitar everything is measured on: the picture of the mic view, the positions of the virtual mics and the sound of
    both. Coordinates count in body lengths: x = 0 is the end block, x = 1 the neck joint, the neck goes on to the right;
    y = 0 is the middle of the strings, negative is the side of the low E string (up in the picture). */
namespace guitar
{
    constexpr float bridgeX = 0.256f, holeX = 0.665f, holeRadius = 0.076f, fret12X = 1.107f;
    constexpr float nutX = bridgeX + 2.0f * (fret12X - bridgeX);
    /** Centimetres per body length (real distances for delays and levels). */
    constexpr float cmPerUnit = 50.0f;
    /** Place of a fret on the neck. */
    inline float fretX (int fret) noexcept { return nutX - (nutX - bridgeX) * (1.0f - std::exp2 (-(float) fret / 12.0f)); }
    /** Half the width of the body at x (0 outside), for the outline. */
    float halfWidth (GuitarShape, float x) noexcept;
    /** The outline, `inset` 1 = the edge, smaller = the rings inside it. Points run along the upper side and back. */
    std::vector<juce::Point<float>> outline (GuitarShape, float inset = 1.0f, int steps = 64);
    /** "12th fret", "Bridge", "Sound hole", "Lower bout", "Waist", "Upper bout", "Neck joint", ... */
    juce::String placeName (GuitarShape, float x, float y);
}

} // namespace stag
