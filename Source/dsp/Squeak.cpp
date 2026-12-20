#include "Squeak.h"

namespace stag
{

using namespace st::dsp;

void Squeak::prepare (double sampleRate)
{
    fs = sampleRate;
    stepSeconds = (float) (kStep / fs);
    for (auto* f : { &lowCut, &highCut, &highCut2 }) f->prepare (1);
    lowCut.setParameters (BiquadType::highPass, fs, 120.0, 0.7071);
    highCut.setParameters (BiquadType::lowPass, fs, 750.0, 0.5412);
    highCut2.setParameters (BiquadType::lowPass, fs, 750.0, 1.3066);
    powerGlide = onePoleCoeff (2.5, fs);
    quickGlide = onePoleCoeff (0.5, fs);
    quickRelease = onePoleCoeff (4.0, fs / kStep);
    fastGlide = onePoleCoeff (4.0, fs);
    slowGlide = onePoleCoeff (40.0, fs);
    smoothOver = onePoleCoeff (6.0, fs / kStep);
    attack = onePoleCoeff (2.5, fs / kStep);
    release = onePoleCoeff (30.0, fs / kStep);
    lowHz = highHz = 0.0f;
    place (1600.0f, 9000.0f);
    reset();
}

void Squeak::reset() noexcept
{
    for (auto& b : bands) { b.z1 = b.z2 = b.power = b.quick = b.overDb = b.gainDb = 0.0f; b.floorDb = b.levelDb = -75.0f; b.cut.reset(); b.runs = false; }
    for (auto& s : shownDb) s.store (0.0f, std::memory_order_relaxed);
    lowCut.reset();
    highCut.reset();
    highCut2.reset();
    fast = slow = pluckHold = suspectHold = evenFor = 0.0f;
    active = false;
    reductionDb.store (0.0f, std::memory_order_relaxed);
}

void Squeak::place (float low, float high) noexcept
{
    if (juce::exactlyEqual (low, lowHz) && juce::exactlyEqual (high, highHz)) return;
    lowHz = low;
    highHz = high;
    // bands a third of an octave wide, from one edge of the range to the other
    const float octaves = std::log2 (juce::jmax (low * 1.25f, high) / low);
    const int wanted = juce::jlimit (3, maxBands, (int) std::ceil (octaves * 3.0f) + 1);
    for (int b = 0; b < maxBands; ++b)
    {
        auto& band = bands[(size_t) b];
        if (b >= wanted) { if (b < count) { band.gainDb = 0.0f; band.runs = false; band.cut.reset(); } continue; }
        band.hz = juce::jmin ((float) fs * 0.45f, low * std::exp2 (octaves * (float) b / (float) (wanted - 1)));
        const auto c = BiquadCoeffs::design (BiquadType::bandPass, fs, band.hz, 4.3);
        band.b0 = (float) c.b0; band.a1 = (float) c.a1; band.a2 = (float) c.a2;
        if (b >= count) { band.z1 = band.z2 = band.power = band.quick = band.overDb = band.gainDb = 0.0f; band.floorDb = band.levelDb = -75.0f; }
    }
    count = wanted;
    shownCount.store (count);
    for (int b = 0; b < maxBands; ++b) shownHz[(size_t) b].store (bands[(size_t) b].hz, std::memory_order_relaxed);
}

void Squeak::process (float* const* x, int n, const SqueakParams& p) noexcept
{
    const float amount = p.on ? juce::jlimit (0.0f, 1.0f, p.amount) : 0.0f;
    if (amount <= 0.0f && ! active) return;
    makeFinite (x, n);
    place (juce::jlimit (200.0f, 18000.0f, p.lowHz), juce::jlimit (200.0f, 20000.0f, p.highHz));

    // how eagerly: Sense, a little more for fingers (every squeak is bare there), a little less on nylon (softer squeaks)
    const float sense = juce::jlimit (0.0f, 1.0f, p.sense + (p.guitar.style == GuitarStyle::fingers ? 0.1f : p.guitar.style == GuitarStyle::strum ? -0.05f : 0.0f));
    const float margin = 11.0f - 8.0f * sense + (p.guitar.strings == GuitarStrings::nylon ? 1.0f : 0.0f);
    const float depth = amount * std::sqrt (amount);                               // half way takes out about half as many dB
    const float fall = 70.0f * stepSeconds, rise = 12.0f * stepSeconds;           // dB per step: strings fade, squeaks grow

    float dry[2][kMaxChunk];
    if (p.listen) for (int c = 0; c < 2; ++c) std::copy_n (x[c], n, dry[c]);

    bool any = false;
    for (int pos = 0; pos < n; pos += kStep)
    {
        const int m = juce::jmin (kStep, n - pos);
        // hear the middle and every band of the range
        for (int i = 0; i < m; ++i)
        {
            const float v = 0.5f * (x[0][pos + i] + x[1][pos + i]);
            const float mid = highCut2.processSample (0, highCut.processSample (0, lowCut.processSample (0, v)));
            fast += fastGlide * (mid * mid - fast);
            slow += slowGlide * (mid * mid - slow);
            for (int b = 0; b < count; ++b)
            {
                auto& band = bands[(size_t) b];
                const float y = band.b0 * v + band.z1;
                band.z1 = band.z2 - band.a1 * y;
                band.z2 = -band.b0 * v - band.a2 * y;
                band.power += powerGlide * (y * y - band.power);
                band.quick += quickGlide * (y * y - band.quick);
            }
        }
        for (int b = 0; b < count; ++b) { auto& band = bands[(size_t) b]; band.z1 = flushDenormal (band.z1); band.z2 = flushDenormal (band.z2); band.power = flushDenormal (band.power); band.quick = flushDenormal (band.quick); }
        fast = flushDenormal (fast);
        slow = flushDenormal (slow);

        // a pluck: the middle jumps up, and it is louder than anything up in the range (a squeak hardly reaches down there)
        float loudest = 0.0f;
        for (int b = 0; b < count; ++b) loudest = juce::jmax (loudest, bands[(size_t) b].power);
        if (fast > 1.8f * slow && fast > 3.0e-7f && fast > loudest) pluckHold = 0.025f;
        else pluckHold = juce::jmax (0.0f, pluckHold - stepSeconds);

        // a string that is struck jumps up within a millisecond in most bands at once, and its fundamental comes up in the
        // middle too (a strum keeps doing so, string after string); a finger on the windings leaves the middle as it was
        int jumps = 0;
        for (int b = 0; b < count; ++b) jumps += powerToDb (bands[(size_t) b].quick) > bands[(size_t) b].levelDb + 9.0f ? 1 : 0;
        // until the middle has had time to answer, nothing new is taken down
        if (jumps * 5 >= count * 2) suspectHold = 0.006f;
        else suspectHold = juce::jmax (0.0f, suspectHold - stepSeconds);
        if (suspectHold > 0.0f && fast > 1.25f * slow && fast > 3.0e-7f && fast > 0.01f * loudest) pluckHold = juce::jmax (pluckHold, 0.03f);
        // a soft note on top of ringing ones lifts every band by about as much; a squeak lifts some far more than others
        int lifted = 0;
        float least = 1.0e9f, most = 0.0f;
        for (int b = 0; b < count; ++b)
        {
            auto& band = bands[(size_t) b];
            band.levelDb += smoothOver * (juce::jmax (-75.0f, powerToDb (band.power)) - band.levelDb);       // quieter than this is no squeak
            const float over = band.levelDb - band.floorDb;
            lifted += over > 1.5f ? 1 : 0;
            least = juce::jmin (least, over);
            most = juce::jmax (most, over);
        }
        // (a squeak passes through such an even rise within a few milliseconds as it grows; a note stays there)
        const bool even = lifted * 4 >= count * 3 && most > 1.5f && most - least < 4.0f;
        evenFor = even ? evenFor + stepSeconds : 0.0f;
        if (evenFor > 0.004f) pluckHold = juce::jmax (pluckHold, 0.02f);
        const bool struck = pluckHold > 0.0f, waiting = suspectHold > 0.0f || even;
        for (int b = 0; b < count; ++b)
        {
            auto& band = bands[(size_t) b];
            const float level = band.levelDb;
            if (struck) band.floorDb = juce::jmax (band.floorDb, level);
            band.floorDb = level < band.floorDb ? juce::jmax (level, band.floorDb - fall) : juce::jmin (level, band.floorDb + rise);
            band.overDb = level - band.floorDb;
        }
        float deepest = 0.0f, where = reductionHz.load (std::memory_order_relaxed);
        for (int b = 0; b < count; ++b)
        {
            auto& band = bands[(size_t) b];
            // down to the floor, from `margin` over it; what hardly stands out (the flicker of noise) stays
            const float over = band.overDb, t = juce::jlimit (0.0f, 1.0f, (over - 0.6f * margin) / (0.4f * margin));
            float want = -depth * juce::jmin (24.0f, over * t * t * (3.0f - 2.0f * t));
            if (waiting) want = juce::jmax (want, band.gainDb);
            band.gainDb += (want < band.gainDb ? attack : struck ? quickRelease : release) * (want - band.gainDb);
            if (want > -0.001f && band.gainDb > -0.01f) band.gainDb = 0.0f;
            if (band.gainDb < 0.0f)
            {
                band.cut.set (SvfMode::bell, fs, band.hz, 3.2f, band.gainDb);
                float* d[2] { x[0] + pos, x[1] + pos };
                band.cut.process (d, m);
                band.runs = any = true;
            }
            else if (band.runs) { band.runs = false; band.cut.reset(); }
            if (band.gainDb < deepest) { deepest = band.gainDb; where = band.hz; }
        }
        reductionDb.store (deepest, std::memory_order_relaxed);
        reductionHz.store (where, std::memory_order_relaxed);
    }
    for (int b = 0; b < maxBands; ++b) shownDb[(size_t) b].store (b < count ? bands[(size_t) b].gainDb : 0.0f, std::memory_order_relaxed);
    active = any || amount > 0.0f;

    if (p.listen)
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) x[c][i] = dry[c][i] - x[c][i];
}

float Squeak::responseDb (float hz) const noexcept
{
    double db = 0.0;
    const int n = shownCount.load (std::memory_order_relaxed);
    for (int b = 0; b < n; ++b)
        if (const float g = shownDb[(size_t) b].load (std::memory_order_relaxed); g < 0.0f)
        {
            // the analogue bell the filter is made from
            const double r = hz / shownHz[(size_t) b].load (std::memory_order_relaxed), a = std::pow (10.0, g / 40.0), q = 3.2;
            const double u = (1.0 - r * r) * (1.0 - r * r), w = r * r / (q * q);
            db += 10.0 * std::log10 ((u + a * a * w) / (u + w / (a * a)));
        }
    return (float) db;
}

} // namespace stag
