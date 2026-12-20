#include "Body.h"
#include "GuitarSound.h"

namespace stag
{

using namespace st::dsp;

namespace
{
    enum { air, top, back, cross, along, honk, warmLow, warmHigh };
    constexpr float qs[] = { 2.6f, 2.2f, 3.2f, 3.0f, 2.6f, 0.75f, 0.5f, 0.6f };

    /** Magnitude of an analogue bell, squared: close enough to weigh the loudness with. */
    float bellPower (float hz, float centre, float q, float db) noexcept
    {
        const float r = hz / centre, a = std::pow (10.0f, db / 40.0f);
        const float n = (1.0f - r * r) * (1.0f - r * r), w = r * r / (q * q);
        return (n + a * a * w) / (n + w / (a * a));
    }
}

//==============================================================================
Body::Tone Body::design (const BodyParams& p) noexcept
{
    Tone t;
    const auto tuning = sound::bodyTuning (p.guitar.shape, p.guitar.strings);
    const float size = std::exp2 ((0.5f - juce::jlimit (0.0f, 1.0f, p.size)) * 0.6f);        // a fifth smaller .. a fifth larger
    t.hz = { tuning.air * size, tuning.top * size, tuning.back * size, tuning.cross * size * 1.1f, tuning.along * size * 1.35f,
             p.guitar.strings == GuitarStrings::nylon ? 1500.0f : 1900.0f, 230.0f * size, 3200.0f };
    if (! p.on || p.amount <= 0.0f) return t;

    const float a = juce::jmin (1.0f, p.amount), gentle = p.guitar.pluggedIn ? 1.0f : 0.55f;
    t.db[air]   = 5.0f * a * gentle;
    t.db[top]   = 5.5f * a * gentle;
    t.db[back]  = 2.5f * a * gentle;
    t.db[cross] = -1.5f * a * gentle;
    t.db[along] = 2.5f * a * gentle;
    t.db[honk]  = p.guitar.pluggedIn ? (p.guitar.strings == GuitarStrings::nylon ? -3.5f : -5.0f) * a : 0.0f;
    // Amount at 0 = nothing happens; Warmth is there in full soon after
    const float warmth = juce::jlimit (-1.0f, 1.0f, p.warmth) * juce::jmin (1.0f, a * 8.0f) * (p.guitar.pluggedIn ? 1.0f : 0.75f);
    t.db[warmLow]  = 3.5f * warmth;
    t.db[warmHigh] = -1.3f * warmth;

    // as loud as before
    float before = 0.0f, after = 0.0f;
    for (int i = 0; i < 36; ++i)
    {
        const float hz = 60.0f * std::exp2 ((float) i * 0.22f), w = sound::loudnessWeight (hz) * hz * std::pow (10.0f, 0.1f * sound::hump (hz, 2500.0f, 1.2f, -0.9f));    // (a little less of the honk: half way to a dark pickup)
        float h = 1.0f;
        for (int f = 0; f < warmHigh; ++f) if (std::abs (t.db[(size_t) f]) > 0.01f) h *= bellPower (hz, t.hz[(size_t) f], qs[f], t.db[(size_t) f]);
        h *= std::pow (10.0f, 0.1f * sound::step (hz, t.hz[warmHigh], 1.0f, t.db[warmHigh]));
        before += w;
        after += w * h;
    }
    t.makeupDb = -powerToDb (after / before);
    return t;
}

SvfCoeffs Body::coefficients (const Tone& t, int f, double sampleRate) noexcept
{
    return SvfCoeffs::design (f == warmHigh ? SvfMode::highShelf : SvfMode::bell, sampleRate, t.hz[(size_t) f], qs[f], t.db[(size_t) f]);
}

float Body::responseDb (const BodyParams& p, double sampleRate, float hz) noexcept
{
    // a display asks for hundreds of points of the same settings
    struct Last { BodyParams p; double fs = 0.0; Tone tone; std::array<SvfCoeffs, numFilters> c; };
    thread_local Last last;
    if (! (last.p == p) || ! juce::exactlyEqual (last.fs, sampleRate))
    {
        last.p = p;
        last.fs = sampleRate;
        last.tone = design (p);
        for (int f = 0; f < numFilters; ++f) last.c[(size_t) f] = coefficients (last.tone, f, sampleRate);
    }
    double db = last.tone.makeupDb;
    for (int f = 0; f < numFilters; ++f)
        if (! juce::exactlyEqual (last.tone.db[(size_t) f], 0.0f))
            db += 10.0 * std::log10 (std::norm (last.c[(size_t) f].response (juce::jmin ((double) hz, sampleRate * 0.499), sampleRate)) + 1.0e-12);
    return (float) db;
}

//==============================================================================
void Body::prepare (double sampleRate)
{
    fs = sampleRate;
    glide = onePoleCoeff (14.0, fs / kStep);
    every = juce::jmax (1, juce::roundToInt (fs / 6000.0));
    const double rate = fs / every;
    for (auto* g : { &guard1, &guard2 }) g->prepare (1);
    guard1.setParameters (BiquadType::lowPass, fs, 1700.0, 0.5412);
    guard2.setParameters (BiquadType::lowPass, fs, 1700.0, 1.3066);
    for (int b = 0; b < numBands; ++b)
    {
        const auto c = BiquadCoeffs::design (BiquadType::bandPass, rate, bandHz (b), 6.0);
        auto& r = rings[(size_t) b];
        r.b0 = (float) c.b0; r.a1 = (float) c.a1; r.a2 = (float) c.a2;
    }
    powerGlide = onePoleCoeff (22.0, rate);
    attack = onePoleCoeff (25.0, rate);
    release = onePoleCoeff (160.0, rate);
    reset();
}

void Body::reset() noexcept
{
    for (auto& f : filters) f.reset();
    for (auto& f : cuts) f.reset();
    for (auto& r : rings) r.z1 = r.z2 = r.power = r.db = 0.0f;
    cutRuns.fill (false);
    guard1.reset();
    guard2.reset();
    total = 0.0f;
    phase = 0;
    gain = 1.0f;
    fresh = true;
    toneRuns = false;
    boomDb.store (0.0f, std::memory_order_relaxed);
}

void Body::process (float* const* x, int n, const BodyParams& p) noexcept
{
    if (fresh || ! (p == known))
    {
        known = p;
        target = design (p);
        if (fresh) { now = target; gain = dbToGain (now.makeupDb); for (int f = 0; f < numFilters; ++f) filters[(size_t) f].c = coefficients (now, f, fs); }
        fresh = false;
    }

    // Tame Boom listens to what comes in: the resonances added here are wanted
    const float boom = p.on && p.amount > 0.0f ? juce::jlimit (0.0f, 1.0f, p.boom) * juce::jmin (1.0f, p.amount * 8.0f) : 0.0f;
    bool cutting = false;
    for (auto& r : rings) cutting = cutting || r.db < 0.0f;
    const bool tone = ! target.isFlat() || ! now.isFlat();
    if (tone || boom > 0.0f || cutting) makeFinite (x, n);
    if (boom > 0.0f || cutting)
    {
        listen (x, n, boom);
        runBoom (x, n);
    }

    if (tone) { toneRuns = true; runTone (x, n); }
    else if (toneRuns) { toneRuns = false; for (auto& f : filters) f.reset(); }
}

void Body::runTone (float* const* x, int n) noexcept
{
    auto move = [this] (float& v, float to, float close) { v += glide * (to - v); if (std::abs (to - v) < close) v = to; };
    for (int pos = 0; pos < n;)
    {
        const int m = juce::jmin (kStep, n - pos);
        float* d[2] { x[0] + pos, x[1] + pos };
        for (int f = 0; f < numFilters; ++f)
        {
            auto& hz = now.hz[(size_t) f];
            auto& db = now.db[(size_t) f];
            const float toHz = target.hz[(size_t) f], toDb = target.db[(size_t) f];
            const bool silent = juce::exactlyEqual (db, 0.0f);
            if (silent && juce::exactlyEqual (toDb, 0.0f)) { hz = toHz; filters[(size_t) f].reset(); continue; }
            if (silent) hz = toHz;                                           // nothing heard of it yet: starts where it belongs
            if (! juce::exactlyEqual (hz, toHz) || ! juce::exactlyEqual (db, toDb))
            {
                move (hz, toHz, 0.05f);
                move (db, toDb, 0.003f);
                filters[(size_t) f].c = coefficients (now, f, fs);
            }
            filters[(size_t) f].process (d, m);
        }
        const float before = gain;
        if (! juce::exactlyEqual (now.makeupDb, target.makeupDb)) { move (now.makeupDb, target.makeupDb, 0.003f); gain = dbToGain (now.makeupDb); }
        if (! juce::exactlyEqual (gain, 1.0f) || ! juce::exactlyEqual (before, 1.0f))
            for (int i = 0; i < m; ++i)
            {
                const float g = before + (gain - before) * (float) (i + 1) / (float) m;
                d[0][i] *= g;
                d[1][i] *= g;
            }
        pos += m;
    }
}

//==============================================================================
void Body::listen (const float* const* x, int n, float boom) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        const float v = guard2.processSample (0, guard1.processSample (0, 0.5f * (x[0][i] + x[1][i])));
        if (++phase < every) continue;
        phase = 0;
        total += powerGlide * (v * v - total);
        for (auto& r : rings)
        {
            const float y = r.b0 * v + r.z1;
            r.z1 = flushDenormal (r.z2 - r.a1 * y);
            r.z2 = flushDenormal (-r.b0 * v - r.a2 * y);
            r.power += powerGlide * (y * y - r.power);
        }
    }

    // A note booms when one band holds much more than everything else of the note together. Higher notes have fewer overtones
    // down here, so they may stand out a little more.
    const float steps = (float) n / (float) every;
    for (int b = 0; b < numBands; ++b)
    {
        auto& r = rings[(size_t) b];
        float want = 0.0f;
        if (boom > 0.0f && total > 1.0e-7f)
        {
            const float rest = juce::jmax (1.0e-9f, total - r.power);
            const float over = powerToDb (r.power / rest) - (10.0f - 5.5f * boom + 0.6f * (float) b);
            if (over > 0.0f) want = -juce::jmin (12.0f * boom, 0.9f * over);
        }
        const float c = want < r.db ? attack : release;
        r.db += juce::jmin (1.0f, c * steps) * (want - r.db);
        if (want > -0.001f && r.db > -0.01f) r.db = 0.0f;
    }
}

void Body::runBoom (float* const* x, int n) noexcept
{
    float deepest = 0.0f, hz = 110.0f;
    for (int b = 0; b < numBands; ++b)
    {
        const float db = rings[(size_t) b].db;
        if (db < deepest) { deepest = db; hz = bandHz (b); }
        if (db < 0.0f)
        {
            cuts[(size_t) b].set (SvfMode::bell, fs, bandHz (b), 4.0f, db);
            cuts[(size_t) b].process (x, n);
            cutRuns[(size_t) b] = true;
        }
        else if (cutRuns[(size_t) b]) { cutRuns[(size_t) b] = false; cuts[(size_t) b].reset(); }
    }
    boomDb.store (deepest, std::memory_order_relaxed);
    if (deepest < 0.0f) boomHz.store (hz, std::memory_order_relaxed);
}

} // namespace stag
