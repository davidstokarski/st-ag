#include "Guitar.h"

namespace stag::guitar
{

namespace
{
    constexpr int knots = 10;                                // along the body, every 0.14 from x = -0.14
    constexpr float knotStep = 0.14f;

    /** How one kind of guitar is built: its widths, and how round it closes at the end block and at the neck. */
    struct Form
    {
        std::array<float, knots> width;
        float endLength, endPower, neckLength, neckPower;
        std::array<float, knots> bend {};                    // second derivatives of the spline through the widths

        Form (std::array<float, knots> w, float el, float ep, float nl, float np) : width (w), endLength (el), endPower (ep), neckLength (nl), neckPower (np)
        {
            std::array<float, knots> a {}, b {};
            for (size_t i = 1; i + 1 < knots; ++i)
            {
                const float p = 0.5f * a[i - 1] + 2.0f;
                a[i] = -0.5f / p;
                b[i] = (3.0f * (w[i + 1] - 2.0f * w[i] + w[i - 1]) - 0.5f * b[i - 1]) / p;
            }
            for (size_t i = knots - 2; i > 0; --i) bend[i] = a[i] * bend[i + 1] + b[i];
        }
    };

    const std::array<Form, (size_t) GuitarShape::count> forms {
        Form ({ 0.70f, 0.745f, 0.785f, 0.775f, 0.675f, 0.565f, 0.55f,  0.59f,  0.585f, 0.56f },  0.30f, 2.2f, 0.20f, 2.3f),     // Dreadnought: broad waist, square shoulders
        Form ({ 0.66f, 0.725f, 0.775f, 0.755f, 0.625f, 0.49f,  0.475f, 0.555f, 0.58f,  0.55f },  0.32f, 2.1f, 0.25f, 2.1f),     // Concert: a clear waist
        Form ({ 0.71f, 0.775f, 0.806f, 0.785f, 0.655f, 0.495f, 0.465f, 0.575f, 0.635f, 0.61f },  0.36f, 2.0f, 0.30f, 1.95f),    // Jumbo: round and narrow in the middle
        Form ({ 0.60f, 0.655f, 0.69f,  0.675f, 0.57f,  0.445f, 0.425f, 0.49f,  0.515f, 0.49f },  0.33f, 2.1f, 0.27f, 2.0f),     // Parlor: slim
        Form ({ 0.66f, 0.71f,  0.75f,  0.735f, 0.625f, 0.505f, 0.48f,  0.535f, 0.565f, 0.545f }, 0.36f, 2.0f, 0.28f, 2.0f) };   // Classical: soft curves

    float corner (float x, float k, float q) noexcept { return x >= k ? 1.0f : std::pow (juce::jmax (0.0f, 1.0f - std::pow (1.0f - x / k, q)), 1.0f / q); }
}

float halfWidth (GuitarShape shape, float x) noexcept
{
    if (x <= 0.0f || x >= 1.0f) return 0.0f;
    const auto& f = forms[(size_t) juce::jlimit (0, (int) GuitarShape::count - 1, (int) shape)];
    const float z = juce::jlimit (0.0f, (float) knots - 1.001f, (x + knotStep) / knotStep);
    const auto i = (size_t) z;
    const float t = z - (float) i, u = 1.0f - t;
    const float v = u * f.width[i] + t * f.width[i + 1] + ((u * u * u - u) * f.bend[i] + (t * t * t - t) * f.bend[i + 1]) / 6.0f;
    return 0.5f * v * corner (x, f.endLength, f.endPower) * corner (1.0f - x, f.neckLength, f.neckPower);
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
