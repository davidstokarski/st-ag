#include "Color.h"

namespace stag
{

using namespace st::dsp;
using fx::blockCoeff;
using fx::peakOf;

//==============================================================================
// Saturate
//==============================================================================
namespace
{
    constexpr int kSteps = 32;                 // of the drive in the table below
    constexpr float kEmphasis = 0.7f;          // Tape: how much harder the highs hit the curve (+4.6 dB)
    constexpr double kEmphasisHz = 3500.0;

    /** Level into the curve: at first far below its bend, at the end well beyond it. */
    inline float driveDb (float drive) noexcept { return -13.0f + 39.0f * std::pow (juce::jlimit (0.0f, 1.0f, drive), 0.7f); }

    /** tanh within 2e-4, without a branch, so whole blocks run at once. */
    inline float softClip (float x) noexcept
    {
        const float u = juce::jlimit (-4.97f, 4.97f, x), q = u * u;
        return u * (135135.0f + q * (17325.0f + q * (378.0f + q))) / (135135.0f + q * (62370.0f + q * (3150.0f + q * 28.0f)));
    }
    /** Tube: where on its curve it rests. The further from the middle the more even harmonics; it moves there with the drive. */
    struct Bias
    {
        float at, value, back;
        explicit Bias (float drive) noexcept : at (0.42f * juce::jmin (1.0f, 3.0f * drive)), value (softClip (at)), back (1.0f / (0.85f * (1.0f - value * value))) {}
    };

    inline float tapeCurve (float u) noexcept { return softClip (u); }
    inline float tubeCurve (float u, const Bias& b) noexcept { return (softClip (0.85f * u + b.at) - b.value) * b.back; }
    inline float edgeCurve (float u) noexcept
    {
        // straight to 0.35, then a round corner, and flat at 1
        const float a = std::abs (u), t = juce::jlimit (0.35f, 1.65f, a) - 0.35f;
        return std::copysign (juce::jmin (a, 1.65f) - t * t / 2.6f, u);
    }
    inline float curve (SatType type, float u, const Bias& b) noexcept { return type == SatType::tape ? tapeCurve (u) : type == SatType::tube ? tubeCurve (u, b) : edgeCurve (u); }

    /** The gain that gives a guitar its loudness back, per type and drive. A plucked string spends most of its time far below
        its peaks: the table weighs the curve with how often a guitar at -26 dBFS is at which level. */
    struct Compensation
    {
        std::array<std::array<float, kSteps + 1>, 3> through {};         // gain through the curve: almost 1 while it is hardly bent
        Compensation()
        {
            constexpr int points = 160;
            constexpr float rms = 0.05f, reach = 10.0f;
            std::array<float, 2 * points> x {}, weight {};
            double total = 0.0, power = 0.0;
            for (int i = 0; i < points; ++i)
            {
                const float v = reach * ((float) i + 0.5f) / (float) points;                  // in multiples of the average level
                const float w = std::exp (-1.55f * std::pow (v, 0.85f));
                x[(size_t) (2 * i)] = v * rms;
                x[(size_t) (2 * i + 1)] = -v * rms;
                weight[(size_t) (2 * i)] = weight[(size_t) (2 * i + 1)] = w;
                total += 2.0 * (double) w;
                power += 2.0 * (double) (w * v * v * rms * rms);
            }
            const auto scale = (float) (rms / std::sqrt (power / total));
            for (int t = 0; t < 3; ++t)
                for (int d = 0; d <= kSteps; ++d)
                {
                    const float g = dbToGain (driveDb ((float) d / kSteps));
                    const Bias bias ((float) d / kSteps);
                    double mean = 0.0, out = 0.0;
                    for (size_t i = 0; i < x.size(); ++i)
                    {
                        const double y = curve ((SatType) t, x[i] * g * scale, bias);
                        mean += (double) weight[i] * y;
                        out += (double) weight[i] * y * y;
                    }
                    mean /= total;
                    through[(size_t) t][(size_t) d] = g * (float) (rms / std::sqrt (out / total - mean * mean));
                }
        }
        float at (SatType type, float drive) const noexcept
        {
            const float p = juce::jlimit (0.0f, 1.0f, drive) * kSteps;
            const int i = juce::jmin (kSteps - 1, (int) p);
            const auto& g = through[(size_t) type];
            return (g[(size_t) i] + (p - (float) i) * (g[(size_t) i + 1] - g[(size_t) i])) / dbToGain (driveDb (drive));
        }
    };
    const Compensation& compensation() { static const Compensation c; return c; }

    /** What the curve adds to u: level * curve (gain * u) - u. */
    template <typename Curve>
    void bend (float* u, int n, float g0, float g1, float k0, float k1, Curve shape) noexcept
    {
        const float part = 1.0f / (float) n, dg = (g1 - g0) * part, dk = (k1 - k0) * part;
        for (int i = 0; i < n; ++i)
        {
            const auto t = (float) (i + 1);
            u[i] = (k0 + dk * t) * shape ((g0 + dg * t) * u[i]) - u[i];
        }
    }
}

float Saturate::shape (SatType t, float d, float x) noexcept
{
    return d <= 0.0005f ? x : curve (t, x * dbToGain (driveDb (d)), Bias (d)) * compensation().at (t, d);
}

void Saturate::Pole::set (double hz, double rate) noexcept
{
    const double w = std::tan (kPi * juce::jmin (hz, 0.45 * rate) / rate);
    g = w / (1.0 + w);
}

void Saturate::prepare (double sampleRate)
{
    compensation();                                                   // not on the audio thread
    fs = sampleRate;
    twice = fs < 60000.0;
    constexpr int pairsA = 16, pairsB = 6;
    for (auto& s : sides)
    {
        for (auto* h : { &s.upA, &s.downA }) h->prepare (pairsA, 90.0);
        for (auto* h : { &s.upB, &s.downB }) h->prepare (pairsB, 90.0);
    }
    // the inner pair delays by 11 samples of the doubled rate; one more makes it a whole number here
    latency = fx::HalfBand::delayFor (pairsA) + (twice ? (fx::HalfBand::delayFor (pairsB) + 1) / 2 : 0);
    clean.prepare (2, latency);
    clean.setDelay (latency);
    emphasis.set (kEmphasisHz, fs);
    deEmphasis.set (kEmphasisHz / (1.0 + (double) kEmphasis), fs);
    dc.set (6.0, fs);
    mix.prepare (fs, 15.0);
    output.prepare (fs, 20.0);
    reset();
}

void Saturate::reset() noexcept
{
    clean.reset();
    mix.setCurrentAndTarget (0.0f);
    output.setCurrentAndTarget (1.0f);
    running = false;
    fresh = true;
}

void Saturate::process (float* const* x, int n, const SaturateParams& p) noexcept
{
    const bool wanted = p.on && p.drive > 0.0005f && p.mix > 0.0005f;
    output.setTarget (p.on ? dbToGain (p.outputDb) : 1.0f);
    if (fresh) output.setCurrentAndTarget (output.getTarget());      // the first sound is already at its level
    fresh = false;

    float add[2][kMaxChunk];
    const bool run = wanted || mix.getCurrent() > 0.0f;
    if (run)
    {
        if (! running)
        {
            running = true;
            for (auto& s : sides) { for (auto* h : { &s.upA, &s.upB, &s.downA, &s.downB }) h->reset(); s.held[0] = s.held[1] = 0.0f; }
            for (auto* f : { &split, &emphasis, &deEmphasis, &dc }) f->s = {};
            type = p.type;
            typeFade = 1.0f;
            tape = type == SatType::tape ? 1.0f : 0.0f;
            drive = p.drive;
            splitHz = 0.0f;
            gain = dbToGain (driveDb (drive));
            level = compensation().at (type, drive);
        }
        mix.setTarget (wanted ? p.mix : 0.0f);
        if (wanted)                                                    // switched off, it fades out as it was
        {
            drive += blockCoeff (12.0, fs, n) * (p.drive - drive);
            if (std::abs (p.drive - drive) < 1.0e-4f) drive = p.drive;
            if (! juce::exactlyEqual (splitHz, p.lowCutHz))
            {
                splitHz = splitHz <= 0.0f ? p.lowCutHz : splitHz * std::pow (p.lowCutHz / splitHz, blockCoeff (12.0, fs, n));
                if (std::abs (splitHz - p.lowCutHz) < 0.05f) splitHz = p.lowCutHz;
                split.set (splitHz, fs);
            }
        }

        // a new type comes in after the old one has faded out; the guitar itself goes on underneath
        const float fade0 = typeFade, step = (float) ((double) n / (fs * 0.012));
        typeFade = p.type != type && wanted ? juce::jmax (0.0f, typeFade - step) : juce::jmin (1.0f, typeFade + step);

        const float g1 = dbToGain (driveDb (drive)), k1 = compensation().at (type, drive);
        const Bias bias (drive);
        for (size_t c = 0; c < 2; ++c)
        {
            auto& s = sides[c];
            float* out = add[c];
            // below the low cut everything stays clean; the highs of the tape lean into the curve
            double low = split.s[c], high = emphasis.s[c];
            const float lift = tape * kEmphasis;
            for (int i = 0; i < n; ++i)
            {
                const double v = ((double) x[c][i] - low) * split.g, above = (double) x[c][i] - (v + low);
                low += 2.0 * v;
                const double w = (above - high) * emphasis.g, top = above - (w + high);
                high += 2.0 * w;
                out[i] = (float) (above + (double) lift * top);
            }
            split.s[c] = flushDenormal (low);
            emphasis.s[c] = flushDenormal (high);

            float a[2 * kMaxChunk], b[4 * kMaxChunk];
            s.upA.up (out, a, n);
            float* u = a;
            int count = 2 * n;
            if (twice) { s.upB.up (a, b, 2 * n); u = b; count = 4 * n; }
            switch (type)
            {
                case SatType::tape: bend (u, count, gain, g1, level, k1, [] (float v) { return tapeCurve (v); }); break;
                case SatType::tube: bend (u, count, gain, g1, level, k1, [bias] (float v) { return tubeCurve (v, bias); }); break;
                case SatType::edge:
                default:            bend (u, count, gain, g1, level, k1, [] (float v) { return edgeCurve (v); }); break;
            }
            if (twice)
            {
                s.downB.down (b, a, 2 * n);
                const float last = a[2 * n - 1];
                for (int i = 2 * n - 1; i > 0; --i) a[i] = a[i - 1];
                a[0] = s.held[0];
                s.held[0] = last;
            }
            s.downA.down (a, out, n);

            double back = deEmphasis.s[c], still = dc.s[c];
            const double drop = (double) lift / (1.0 + (double) lift);
            for (int i = 0; i < n; ++i)
            {
                const double v = ((double) out[i] - back) * deEmphasis.g, y = (double) out[i] - drop * ((double) out[i] - (v + back));
                back += 2.0 * v;
                const double w = (y - still) * dc.g;                   // an uneven curve moves the rest position: take that out
                out[i] = (float) (y - (w + still));
                still += 2.0 * w;
            }
            deEmphasis.s[c] = flushDenormal (back);
            dc.s[c] = flushDenormal (still);

            const float from = fade0, slope = (typeFade - fade0) / (float) n;
            if (! (from >= 1.0f && typeFade >= 1.0f)) for (int i = 0; i < n; ++i) out[i] *= from + slope * (float) (i + 1);
        }
        gain = g1;
        level = k1;
        if (typeFade <= 0.0f)
        {
            type = p.type;
            tape = type == SatType::tape ? 1.0f : 0.0f;
            level = compensation().at (type, drive);
            deEmphasis.s = {};
        }
    }

    for (int c = 0; c < 2; ++c) clean.processChannel (c, x[c], n);
    clean.advance (n);
    if (run)
    {
        for (int i = 0; i < n; ++i)
        {
            const float m = mix.getNext();
            x[0][i] += m * add[0][i];
            x[1][i] += m * add[1][i];
        }
        if (! wanted && mix.getCurrent() <= 0.0f) running = false;
    }
    if (output.isSmoothing() || ! juce::exactlyEqual (output.getCurrent(), 1.0f))
        for (int i = 0; i < n; ++i) { const float g = output.getNext(); x[0][i] *= g; x[1][i] *= g; }
}

//==============================================================================
// Widen
//==============================================================================
namespace
{
    constexpr float kMostMs = 40.0f;
    constexpr float kParts[3] { 0.47f, 0.31f, 0.22f };          // of the time, one per all-pass
    constexpr float kFeed[3]  { 0.55f, 0.5f, 0.45f };
    constexpr float kNaturalSide = 0.75f;                        // level of the spread sound at full width
    constexpr float kTakeSide = 0.5f, kTakeMiddle = 0.16f;       // the second take: mostly at the sides, a little of it in mono
    constexpr float kTakeTimes[2] { 0.86f, 1.14f };
}

void Widen::Spread::prepare (double sampleRate)
{
    for (size_t i = 0; i < 3; ++i) line[i].assign ((size_t) std::ceil (sampleRate * 0.001 * (double) (kMostMs * kParts[i])) + 8, 0.0f);
    ms = -1.0f;
}

void Widen::Spread::start (float timeMs, double sampleRate) noexcept
{
    ms = timeMs;
    warm = 0.0f;
    warmStep = (float) (1.0 / (0.005 * sampleRate));
    for (size_t i = 0; i < 3; ++i)
    {
        length[i] = juce::jlimit (2, (int) line[i].size(), juce::roundToInt (sampleRate * 0.001 * (double) (timeMs * kParts[i])));
        pos[i] = 0;
        std::fill_n (line[i].begin(), length[i], 0.0f);
    }
}

void Widen::Spread::process (const float* in, float* out, int n) noexcept
{
    std::copy_n (in, n, out);
    if (warm < 1.0f) for (int i = 0; i < n; ++i) { warm = juce::jmin (1.0f, warm + warmStep); out[i] *= warm; }
    for (size_t k = 0; k < 3; ++k)
    {
        float* d = line[k].data();
        int at = pos[k];
        const int size = length[k];
        const float g = kFeed[k];
        for (int i = 0; i < n; ++i)
        {
            const float old = d[at], w = out[i] + g * old;
            d[at] = w;
            out[i] = old - g * w;
            at = at + 1 == size ? 0 : at + 1;
        }
        pos[k] = at;
    }
}

float Widen::Drift::next (double seconds, double hzA, double hzB) noexcept
{
    a += seconds * hzA;
    b += seconds * hzB;
    a -= std::floor (a);
    b -= std::floor (b);
    return value = (float) (0.6 * std::sin (kTwoPi * a) + 0.4 * std::sin (kTwoPi * b));
}

void Widen::prepare (double sampleRate)
{
    fs = sampleRate;
    cutA.prepare (fs, true, 0.541196);                           // 4th-order Butterworth
    cutB.prepare (fs, true, 1.306563);
    for (auto& s : spreads) s.prepare (fs);
    take.prepare ((int) std::ceil (fs * 0.001 * (double) (kMostMs * 1.2f + 6.0f)) + kMaxChunk);
    spreadFade.prepare (fs, 40.0);
    isDoubled.prepare (fs, 40.0);
    width.prepare (fs, 25.0);
    reset();
}

void Widen::reset() noexcept
{
    running = false;
    current = 0;
    width.setCurrentAndTarget (0.0f);
}

void Widen::process (float* const* x, int n, const WidenParams& p) noexcept
{
    const bool wanted = p.on && p.width > 0.0005f;
    const bool doubled = p.type == WidenType::doubled;
    if (! wanted && width.getCurrent() <= 0.0f) running = false;
    if (wanted || running)
    {
        if (! running)
        {
            running = true;
            cutA.reset();
            cutB.reset();
            for (size_t i = 0; i < 2; ++i)
            {
                drifts[i].a = i == 0 ? 0.1 : 0.63;
                drifts[i].b = i == 0 ? 0.37 : 0.81;
            }
            spreadRan = takeRan = false;
            spreadFade.setCurrentAndTarget (1.0f);
            isDoubled.setCurrentAndTarget (doubled ? 1.0f : 0.0f);
            common = power = energy = 0.0;
            lean = 0.0f;
        }
        // the ear hears the first bit of width most: the knob's way is bent a little
        width.setTarget (wanted ? std::pow (juce::jmin (1.0f, p.width), 0.8f) : 0.0f);
        isDoubled.setTarget (doubled ? 1.0f : 0.0f);

        float middle[kMaxChunk], high[kMaxChunk], added[kMaxChunk], centre[kMaxChunk] {};
        for (int i = 0; i < n; ++i) middle[i] = 0.5f * (x[0][i] + x[1][i]);
        std::copy_n (middle, n, high);
        const float corner = 1.25f * p.monoBelowHz;                      // so that next to nothing is left of it at the frequency itself
        cutA.process (high, nullptr, n, corner);
        cutB.process (high, nullptr, n, corner);

        const bool natural = ! doubled || isDoubled.getCurrent() < 1.0f, second = doubled || isDoubled.getCurrent() > 0.0f;
        if (natural)
        {
            auto* now = &spreads[(size_t) current];
            if (! spreadRan)
            {
                // what is left in it is old: start afresh
                now->start (p.timeMs, fs);
                spreadFade.setCurrentAndTarget (1.0f);
            }
            // a new time: the next one starts empty and takes over
            else if (std::abs (now->ms - p.timeMs) > 0.05f && ! spreadFade.isSmoothing())
            {
                current = 1 - current;
                now = &spreads[(size_t) current];
                now->start (p.timeMs, fs);
                spreadFade.setCurrentAndTarget (0.0f);
                spreadFade.setTarget (1.0f);
            }
            if (spreadFade.isSmoothing())
            {
                float old[kMaxChunk];
                spreads[(size_t) (1 - current)].process (high, old, n);
                now->process (high, added, n);
                for (int i = 0; i < n; ++i) added[i] = old[i] + spreadFade.getNext() * (added[i] - old[i]);
            }
            else now->process (high, added, n);
            for (int i = 0; i < n; ++i) added[i] *= kNaturalSide;
        }
        else std::fill_n (added, n, 0.0f);
        spreadRan = natural;

        if (second && ! takeRan)
        {
            take.clear();
            takeTime = (double) p.timeMs;
            takeDelay = { -1.0, -1.0 };
            takeWarm = 0.0f;
        }
        takeRan = second;
        if (second)
        {
            // the hands of a second take: a little late, and never twice the same; 6 cents at most
            takeTime += std::copysign (juce::jmin (std::abs ((double) p.timeMs - takeTime), 1000.0 * n / fs * 0.1), (double) p.timeMs - takeTime);
            const double room = juce::jmin (2.5, 0.35 * takeTime), perMs = fs * 0.001;
            double from[2], step[2];
            for (size_t i = 0; i < 2; ++i)
            {
                const double moved = room * (double) drifts[i].next ((double) n / fs, i == 0 ? 0.17 : 0.21, i == 0 ? 0.31 : 0.27);
                const double goal = juce::jlimit (2.0, (double) take.maximum(), (takeTime * (double) kTakeTimes[i] + moved) * perMs);
                from[i] = takeDelay[i] < 0.0 ? goal : takeDelay[i];
                step[i] = (goal - from[i]) / (double) n;
                takeDelay[i] = goal;
            }
            const bool fading = isDoubled.isSmoothing();
            const float warmStep = (float) (1.0 / (0.005 * fs));
            for (int i = 0; i < n; ++i)
            {
                const double t = (double) (i + 1);
                const float a = take.read (0, from[0] + step[0] * t), b = take.read (0, from[1] + step[1] * t);
                takeWarm = juce::jmin (1.0f, takeWarm + warmStep);
                take.write (takeWarm * high[i], 0.0f);
                take.advance();
                const float s = kTakeSide * (a - b), m = kTakeMiddle * (a + b);
                if (fading)
                {
                    const float e = isDoubled.getNext();
                    added[i] += e * (s - added[i]);
                    centre[i] = e * m;
                }
                else { added[i] = s; centre[i] = m; }
            }
        }

        // Take out what the added sound has in common with the middle: it would make one side louder than the other.
        double s = 0.0, h = 0.0, e = 0.0;
        for (int i = 0; i < n; ++i)
        {
            s += (double) (middle[i] * added[i]);
            h += (double) (middle[i] * high[i]);
            e += (double) (high[i] * high[i]);
        }
        const double keep = std::exp (-(double) n / (fs * 0.5));
        common = keep * common + s;
        power = keep * power + h;
        energy = keep * energy + e;
        const double base = juce::jmax (power, 0.3 * energy) + 1.0e-9;
        const float goal = (float) juce::jlimit (-1.0, 1.0, common / base);
        const float leanFrom = lean, leanStep = (goal - lean) / (float) n;
        lean = goal;
        for (int i = 0; i < n; ++i)
        {
            const float w = width.getNext(), y = added[i] - (leanFrom + leanStep * (float) (i + 1)) * high[i];
            x[0][i] += w * (centre[i] + y);
            x[1][i] += w * (centre[i] - y);
        }
    }

    float m = 0.0f, d = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        m = juce::jmax (m, std::abs (x[0][i] + x[1][i]));
        d = juce::jmax (d, std::abs (x[0][i] - x[1][i]));
    }
    mid.push (0.5f * m);
    side.push (0.5f * d);
}

} // namespace stag
