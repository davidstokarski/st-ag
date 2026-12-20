#include "GuitarSound.h"

namespace stag::sound
{

namespace
{
    float smoothstep (float a, float b, float x) noexcept
    {
        const float t = juce::jlimit (0.0f, 1.0f, (x - a) / (b - a));
        return t * t * (3.0f - 2.0f * t);
    }
    float sq (float v) noexcept { return v * v; }

    /** Bass a pressure-gradient microphone gains at a distance from a source as large as a guitar (dB). */
    float proximityDb (float gradient, float cm, float hz) noexcept
    {
        constexpr float sourceCm = 13.0f;                                         // nothing is a point this close
        const float r = std::sqrt (cm * cm + sourceCm * sourceCm) * 0.01f;
        const float kr = juce::MathConstants<float>::twoPi * juce::jmax (25.0f, hz) / 343.0f * r;
        const float db = 10.0f * std::log10 (1.0f + sq (gradient / kr));
        return 20.0f * (1.0f - std::exp (-db / 20.0f));                          // and the bass it can give is not endless
    }
}

const MicTraits& micTraits (MicModel m) noexcept
{
    static constexpr MicTraits all[] = {
        { 0.50f,  -6.0f, 7000.0f },     // Small 84
        { 0.50f,  -6.5f, 7500.0f },     // Small 451
        { 0.50f,  -4.5f, 8500.0f },     // Small 81
        { 0.50f, -10.0f, 5000.0f },     // Large 87
        { 0.50f,  -8.5f, 5600.0f },     // Large 414
        { 0.50f, -10.5f, 4600.0f },     // Tube 67
        { 1.00f,  -9.0f, 4200.0f },     // Ribbon 121
        { 0.50f,  -9.0f, 4500.0f } };   // Dynamic 57
    return all[juce::jlimit (0, (int) MicModel::count - 1, (int) m)];
}

namespace
{
    float micRaw (MicModel m, float f) noexcept
    {
        switch (m)
        {
            case MicModel::small84:    return lowCut (f, 38.0f, 2) + hump (f, 75.0f, 0.7f, 0.5f) + hump (f, 9800.0f, 0.62f, 2.6f) + highCut (f, 24000.0f, 3);
            case MicModel::small451:   return lowCut (f, 39.0f, 2) + hump (f, 75.0f, 0.7f, 0.5f) + step (f, 10500.0f, 0.75f, 7.0f);
            case MicModel::small81:    return lowCut (f, 34.0f, 2) + hump (f, 70.0f, 0.7f, 0.4f) - hump (f, 24000.0f, 0.62f, 2.6f);
            case MicModel::large87:    return lowCut (f, 42.0f, 2) + hump (f, 170.0f, 1.15f, 2.4f) - hump (f, 3100.0f, 0.6f, 1.7f) + hump (f, 9300.0f, 0.5f, 4.0f) - step (f, 19000.0f, 0.5f, 1.5f);
            case MicModel::large414:   return lowCut (f, 29.0f, 2) + hump (f, 60.0f, 0.7f, 0.5f) + hump (f, 5000.0f, 0.55f, 2.9f) + hump (f, 12800.0f, 0.42f, 5.3f);
            case MicModel::tube67:     return lowCut (f, 42.0f, 2) + hump (f, 155.0f, 1.0f, 3.4f) + hump (f, 6600.0f, 0.62f, 2.2f) + highCut (f, 15500.0f, 2);
            case MicModel::ribbon121:  return lowCut (f, 40.0f, 2) + hump (f, 112.0f, 1.0f, 4.2f) + hump (f, 4300.0f, 0.5f, 2.0f) + highCut (f, 10800.0f, 1) - step (f, 12500.0f, 0.5f, 3.0f);
            case MicModel::dynamic57:  return lowCut (f, 88.0f, 2) + hump (f, 200.0f, 0.8f, 0.8f) + hump (f, 5600.0f, 0.58f, 7.0f) + highCut (f, 12300.0f, 3);
            case MicModel::count: default: return 0.0f;
        }
    }
    using PerModel = std::array<float, (size_t) MicModel::count>;
    const PerModel& micAt1k() noexcept
    {
        static const PerModel values = [] { PerModel a {}; for (size_t i = 0; i < a.size(); ++i) a[i] = micRaw ((MicModel) i, 1000.0f); return a; }();
        return values;
    }
}

float micDb (MicModel m, float hz) noexcept
{
    float v = micRaw (m, hz) - micAt1k()[(size_t) juce::jlimit (0, (int) MicModel::count - 1, (int) m)];
    if (hz > 20000.0f) v -= 18.0f * std::log2 (hz / 20000.0f);          // nothing up there, whatever the sample rate
    return juce::jmax (-60.0f, v);
}

//==============================================================================
PlacedTone::PlacedTone (const MicParams& p) noexcept : model (p.model)
{
    using namespace guitar;
    const auto& traits = micTraits (p.model);
    const float d = juce::jlimit (1.0f, 300.0f, p.distanceCm);
    const float angle = juce::degreesToRadians (juce::jlimit (-90.0f, 90.0f, p.angle));

    // Turned towards the sound hole a mic hears more from there, turned away less (only half of it: the pattern is wide)
    const float toX = holeX - p.x, toY = -p.y, far = std::sqrt (toX * toX + toY * toY + 0.05f * 0.05f);
    const float reach = juce::jlimit (-0.35f, 0.35f, 0.5f * d / cmPerUnit * std::sin (angle));
    const float x = p.x + reach * toX / far, y = p.y + reach * toY / far;

    // Beside or behind the guitar: how far off the edge of the body (or the neck)
    const float edge = p.x > 0.0f && p.x < 1.0f ? juce::jmax (p.x > 0.94f ? 0.2f : 0.0f, halfWidth (GuitarShape::dreadnought, p.x)) : p.x >= 1.0f ? 0.2f : 0.0f;
    outside = juce::jmax (smoothstep (0.0f, 0.16f, std::abs (p.y) - edge) * (p.x >= 1.0f ? 0.6f : 1.0f), smoothstep (0.02f, -0.13f, p.x));
    distance = d + 35.0f * outside;

    auto region = [x, y] (float cx, float cy, float wx, float wy) { return std::exp (-0.5f * (sq ((x - cx) / wx) + sq ((y - cy) / wy))); };
    weight[fret12]    = region (1.10f, 0.0f, 0.17f, 0.22f);
    weight[hole]      = region (holeX, 0.0f, 0.13f, 0.13f);
    weight[bridge]    = region (bridgeX, 0.0f, 0.11f, 0.11f);
    weight[lowerBout] = region (0.16f, -0.24f, 0.18f, 0.15f) + region (0.16f, 0.24f, 0.18f, 0.15f) + 0.5f * region (-0.05f, 0.0f, 0.12f, 0.3f);
    weight[upperBout] = region (0.82f, -0.25f, 0.15f, 0.13f) + region (0.82f, 0.25f, 0.15f, 0.13f);
    weight[neck]      = region (1.60f, 0.0f, 0.22f, 0.3f);
    float sum = 0.06f;                                                            // a little of nothing: far from all of them = neutral
    for (auto w : weight) sum += w;
    // close up the place decides, from a metre away every place hears the whole guitar
    near = 1.0f / (1.0f + sq (distance / 85.0f));
    for (auto& w : weight) w *= near / sum;

    side = juce::jlimit (-1.0f, 1.0f, p.y / 0.3f) * near;
    const float off = 1.0f - std::cos (angle);
    offAxis = traits.offAxis * std::pow (off, 0.8f);
    gradient = traits.gradient;
    proximity = distance;
    proximityFar = 100.0f;
    at1k = raw (1000.0f);
}

float PlacedTone::raw (float hz) const noexcept
{
    float v = micDb (model, hz);
    v += proximityDb (gradient, proximity, hz) - proximityDb (gradient, proximityFar, hz);
    v += lowCut (hz, 42.0f, 1);                                                    // a guitar gives nothing down there, rumble stays small

    // What each place hears of the guitar
    const auto& w = weight;
    if (w[fret12] > 0.001f)    v += w[fret12]    * (hump (hz, 115.0f, 0.75f, -2.0f) + hump (hz, 420.0f, 0.8f, -0.8f) + hump (hz, 4800.0f, 0.9f, 2.2f) + step (hz, 8000.0f, 0.7f, 0.6f));
    if (w[hole] > 0.001f)      v += w[hole]      * (hump (hz, 108.0f, 0.62f, 8.0f) + hump (hz, 220.0f, 0.7f, 3.0f) + hump (hz, 650.0f, 0.8f, -2.0f) + hump (hz, 3200.0f, 1.0f, -1.2f));
    if (w[bridge] > 0.001f)    v += w[bridge]    * (hump (hz, 90.0f, 0.75f, -5.5f) + hump (hz, 520.0f, 0.75f, 3.2f) + hump (hz, 1300.0f, 0.7f, 1.6f) + hump (hz, 3000.0f, 0.7f, 1.2f) + step (hz, 8500.0f, 0.6f, -2.0f));
    if (w[lowerBout] > 0.001f) v += w[lowerBout] * (hump (hz, 185.0f, 0.85f, 4.2f) + hump (hz, 400.0f, 0.7f, 1.2f) + hump (hz, 2600.0f, 0.9f, -2.4f) + step (hz, 5500.0f, 0.8f, -4.0f));
    if (w[upperBout] > 0.001f) v += w[upperBout] * (hump (hz, 260.0f, 0.8f, 2.0f) + hump (hz, 3000.0f, 1.0f, -1.2f) + step (hz, 7000.0f, 0.7f, -1.5f));
    if (w[neck] > 0.001f)      v += w[neck]      * (hump (hz, 110.0f, 0.9f, -6.0f) + hump (hz, 260.0f, 0.7f, -2.5f) + hump (hz, 2600.0f, 0.9f, 2.4f) + step (hz, 7000.0f, 0.7f, 1.2f));
    // the low strings' side is a little fuller, the high strings' side a little leaner
    v += side * (hump (hz, 160.0f, 1.0f, -0.7f) + step (hz, 4000.0f, 1.0f, 0.6f));

    // Further away: less pick and string, more of the whole; beside and behind the body only what bends around it
    const float way = std::log2 (distance / 30.0f);
    v += step (hz, 5200.0f, 1.1f, -1.35f * way);
    v += outside * (step (hz, 2600.0f, 1.2f, -7.5f) + hump (hz, 1800.0f, 0.9f, -1.5f) + hump (hz, 130.0f, 0.9f, 1.5f));
    v += step (hz, micTraits (model).offAxisHz, 1.1f, offAxis);
    return v;
}

float pathCm (const MicParams& p) noexcept
{
    // A mic hears the whole instrument: the middle of what reaches it lies between its own place and the middle of the top
    constexpr float middleX = 0.42f, towardsMiddle = 0.4f;
    const float dx = towardsMiddle * (p.x - middleX) * guitar::cmPerUnit, dy = towardsMiddle * p.y * guitar::cmPerUnit;
    return std::sqrt (dx * dx + dy * dy + p.distanceCm * p.distanceCm);
}

//==============================================================================
float pickupCorrectionDb (GuitarStrings strings, float hz) noexcept
{
    switch (strings)
    {
        case GuitarStrings::nylon:
            return hump (hz, 200.0f, 0.95f, 4.0f) + hump (hz, 1500.0f, 1.0f, -4.5f) + step (hz, 5200.0f, 0.9f, -1.0f) + highCut (hz, 17000.0f, 2);
        case GuitarStrings::twelve:
            return hump (hz, 190.0f, 0.95f, 4.5f) + hump (hz, 2000.0f, 1.0f, -5.5f) + step (hz, 5000.0f, 0.9f, -3.0f) + highCut (hz, 17000.0f, 2);
        case GuitarStrings::steel: default:
            return hump (hz, 190.0f, 0.95f, 4.5f) + hump (hz, 1900.0f, 1.0f, -6.0f) + step (hz, 5000.0f, 0.9f, -2.0f) + highCut (hz, 17000.0f, 2);
    }
}

float shapeDb (GuitarShape shape, float hz) noexcept
{
    switch (shape)
    {
        case GuitarShape::concert:     return hump (hz, 105.0f, 0.7f, -1.0f) + hump (hz, 360.0f, 0.8f, 0.8f) + hump (hz, 2800.0f, 0.9f, 0.7f);
        case GuitarShape::jumbo:       return hump (hz, 100.0f, 0.75f, 2.0f) + hump (hz, 520.0f, 0.9f, -1.6f) + step (hz, 5000.0f, 0.9f, 0.9f);
        case GuitarShape::parlor:      return hump (hz, 92.0f, 0.75f, -3.4f) + hump (hz, 400.0f, 0.75f, 2.2f) + hump (hz, 1200.0f, 0.8f, 0.6f) + step (hz, 7000.0f, 0.8f, -1.2f);
        case GuitarShape::classical:   return hump (hz, 230.0f, 0.8f, 1.2f) + hump (hz, 3000.0f, 1.0f, -0.7f) + step (hz, 4500.0f, 0.9f, -1.8f);
        case GuitarShape::dreadnought:
        case GuitarShape::count: default: return hump (hz, 118.0f, 0.75f, 1.1f) + hump (hz, 700.0f, 0.9f, -0.6f);
    }
}

BodyTuning bodyTuning (GuitarShape shape, GuitarStrings strings) noexcept
{
    static constexpr BodyTuning all[] = {
        {  99.0f, 187.0f, 231.0f, 318.0f, 402.0f },     // Dreadnought
        { 107.0f, 203.0f, 252.0f, 342.0f, 436.0f },     // Concert
        {  94.0f, 177.0f, 219.0f, 301.0f, 382.0f },     // Jumbo
        { 118.0f, 219.0f, 276.0f, 371.0f, 470.0f },     // Parlor
        {  97.0f, 200.0f, 243.0f, 305.0f, 419.0f } };   // Classical
    auto t = all[juce::jlimit (0, (int) GuitarShape::count - 1, (int) shape)];
    // a top built for nylon is lighter and moves lower, one for twelve strings is braced stiffer
    const float top = strings == GuitarStrings::nylon ? 0.97f : strings == GuitarStrings::twelve ? 1.035f : 1.0f;
    t.top *= top; t.cross *= top; t.along *= top;
    return t;
}

float loudnessWeight (float hz) noexcept
{
    // strummed steel strings through a pickup, per octave: level up to the honk around 2 kHz, then falling
    const float guitar = lowCut (hz, 85.0f, 2) + hump (hz, 2500.0f, 1.2f, 6.0f) + highCut (hz, 10000.0f, 1);
    // the ear (K curve): less below 60 Hz, 4 dB more above 2 kHz
    const float ear = lowCut (hz, 40.0f, 2) + step (hz, 1700.0f, 0.7f, 4.0f);
    return std::pow (10.0f, 0.1f * (guitar + ear)) / juce::jmax (20.0f, hz);      // per octave -> per Hz
}

} // namespace stag::sound
