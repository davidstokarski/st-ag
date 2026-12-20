#pragma once
#include "Common.h"

namespace stag
{

/** The guitar of the mic view, drawn from its own outline: rings inside each other, bridge, sound hole, neck and strings.
    The rings light up around the two microphones. All of it is kept as one picture, which changes with the guitar, the
    lights and the window's scale; only the moving strings are drawn in every frame (StringMotion). */
class GuitarPicture
{
public:
    static constexpr int width = 1100, height = 384;
    /** guitar:: coordinates in the picture: x = 0, one body length, the middle of the strings. */
    static constexpr float left = 46.75f, unit = 462.0f, middle = 192.0f;
    static juce::Point<float> toView (juce::Point<float> guitar) noexcept { return { left + unit * guitar.x, middle + unit * guitar.y }; }
    static juce::Point<float> toGuitar (juce::Point<float> view) noexcept { return { (view.x - left) / unit, (view.y - middle) / unit }; }
    /** Height of a string over the middle: 0 = low E .. 5 = high E. They close in towards the head. */
    static float stringY (int string, float x) noexcept;

    struct Light
    {
        juce::Point<float> at;                  // in the picture
        float radius = 150.0f, strength = 0.0f;
        juce::Colour colour;
        bool operator== (const Light& o) const { return at == o.at && colour == o.colour && juce::exactlyEqual (radius, o.radius) && juce::exactlyEqual (strength, o.strength); }
    };
    using Lights = std::array<Light, numMics>;

    /** True when something changed. */
    bool setGuitar (GuitarShape, GuitarStrings);
    void paint (juce::Graphics&, const Lights&);
    /** Background and strings only, as lines: for the blurred view through the panel's glass. */
    void paintBehindGlass (juce::Graphics&) const;
    static juce::ColourGradient backdrop();

private:
    GuitarShape shape = GuitarShape::dreadnought;
    GuitarStrings strings = GuitarStrings::steel;
    bool stale = true, fresh = true;            // the images must be made anew | the whole picture must be put together
    float scale = 0.0f;
    juce::Image back, rings, front, picture;    // background and dim rings | the rings as a mask | hole, neck, bridge, strings | all together
    Lights shown;

    static constexpr int numRings = 12;
    static const juce::Rectangle<int> bodyArea, frontArea;
    juce::Path ring (int) const;
    void build();
    void compose (const Lights&);
    void paintFront (juce::Graphics&) const;
    void paintStrings (juce::Graphics&) const;
};

/** The six strings as they swing: each follows its own notes in what is being played. */
class StringMotion
{
public:
    /** Where the moving lines are (the picture's coordinates). */
    static const juce::Rectangle<int> area;
    /** Reads the newest sound without taking it from other displays. True while something moves. */
    bool tick (const st::AnalyzerSource&, double dt);
    void paint (juce::Graphics&, juce::Colour) const;
    float level (int string) const noexcept { return levels[(size_t) string]; }

private:
    std::array<float, 6> levels {}, phases { 0.0f, 1.4f, 2.8f, 4.2f, 5.6f, 7.0f };
    std::vector<float> samples;
    uint32_t lastPosition = 0;
    double silence = 1.0;
    void listen (const st::AnalyzerSource&, std::array<float, 6>& heard);
};

} // namespace stag
