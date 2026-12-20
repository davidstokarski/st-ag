#include "Guitar.h"

namespace stag::guitar
{

namespace
{
    // half widths along the body, every 0.14 from x = -0.14 (drawn by hand, smoothed by a spline)
    using Widths = std::array<float, 10>;
    const Widths& widths (GuitarShape s) noexcept
    {
        static const Widths all[] = {
            { 0.70f, 0.745f, 0.785f, 0.775f, 0.675f, 0.565f, 0.55f,  0.59f,  0.585f, 0.56f },     // Dreadnought
            { 0.68f, 0.73f,  0.77f,  0.745f, 0.61f,  0.475f, 0.47f,  0.535f, 0.54f,  0.51f },     // Concert
            { 0.74f, 0.80f,  0.845f, 0.825f, 0.69f,  0.535f, 0.525f, 0.60f,  0.605f, 0.57f },     // Jumbo
            { 0.60f, 0.645f, 0.68f,  0.66f,  0.555f, 0.445f, 0.435f, 0.485f, 0.49f,  0.465f },    // Parlor
            { 0.66f, 0.71f,  0.75f,  0.73f,  0.61f,  0.49f,  0.485f, 0.55f,  0.555f, 0.525f } };  // Classical
        return all[juce::jlimit (0, (int) GuitarShape::count - 1, (int) s)];
    }
    float corner (float x, float k, float q) noexcept { return x >= k ? 1.0f : std::pow (juce::jmax (0.0f, 1.0f - std::pow (1.0f - x / k, q)), 1.0f / q); }
}

float halfWidth (GuitarShape shape, float x) noexcept
{
    if (x <= 0.0f || x >= 1.0f) return 0.0f;
    const auto& w = widths (shape);
    const float z = juce::jlimit (1.0f, 7.999f, (x + 0.14f) / 0.14f);
    const int i = (int) z;
    const float t = z - (float) i;
    auto at = [&w] (int j) { return w[(size_t) juce::jlimit (0, 9, j)]; };
    const float a = at (i - 1), b = at (i), c = at (i + 1), d = at (i + 2);
    const float v = 0.5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t);
    return 0.5f * v * corner (x, 0.30f, 2.2f) * corner (1.0f - x, 0.2f, 2.3f);
}

std::vector<juce::Point<float>> outline (GuitarShape shape, float inset, int steps)
{
    std::vector<juce::Point<float>> up, down;
    for (int i = 0; i <= steps; ++i)
    {
        const float u = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) steps);
        const float x = 0.5f + (u - 0.5f) * inset - (1.0f - inset) * 0.006f, w = halfWidth (shape, u) * inset;
        up.emplace_back (x, -w);
        down.emplace_back (x, w);
    }
    up.insert (up.end(), down.rbegin() + 1, down.rend());
    return up;
}

juce::String placeName (GuitarShape shape, float x, float y)
{
    const bool overStrings = std::abs (y) < 0.16f;
    if (x > 0.94f)
    {
        if (x < 1.0f && ! overStrings) return "Upper bout";
        int nearest = 12;
        float best = 10.0f;
        for (int f = 1; f <= 20; ++f)
            if (const float d = std::abs (fretX (f) - x); d < best) { best = d; nearest = f; }
        const int tens = nearest % 100;
        const char* ending = tens >= 11 && tens <= 13 ? "th" : nearest % 10 == 1 ? "st" : nearest % 10 == 2 ? "nd" : nearest % 10 == 3 ? "rd" : "th";
        return juce::String (nearest) + ending + " fret";
    }
    if (std::hypot (x - holeX, y) < holeRadius * 1.6f) return "Sound hole";
    if (x < 0.0f) return "Behind the body";
    if (std::abs (y) > halfWidth (shape, x) + 0.03f) return x < 0.5f ? "Beside the lower bout" : "Beside the upper bout";
    if (overStrings && std::abs (x - bridgeX) < 0.085f) return "Bridge";
    if (x < 0.47f) return "Lower bout";
    if (x < 0.60f) return "Waist";
    return overStrings && x > holeX ? "Neck joint" : "Upper bout";
}

} // namespace stag::guitar
