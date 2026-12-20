#include "Dynamics.h"
#include "FxTools.h"

namespace stag
{

using namespace st::dsp;
using fx::blockCoeff;
using fx::peakOf;

//==============================================================================
// Compress: what the settings mean. A level is the peak of a steady tone, the way the display shows it.
//==============================================================================
namespace
{
    /** The level at which a strummed guitar (peaks around -9 dBFS) loses as much as it does on average, per type. */
    constexpr float kTypical[3] { -22.0f, -16.8f, -21.0f };
    constexpr float kMadeUp = 0.95f;

    // Smooth lets go in two stages, as parts of the time that is shown: together they are 63 % back when it is over
    constexpr float kQuickStage = 0.15f, kPatientStage = 3.28f;
    // ... and takes hold in two: the patient one only fills up when it stays loud, short notes are let go quickly
    constexpr float kPatientAttack = 26.0f;

    // A strum comes in over several strings: give it time. A pick is one sharp edge and runs on quickly.
    float styleAttack (GuitarStyle s) noexcept  { return s == GuitarStyle::strum ? 1.35f : s == GuitarStyle::pick ? 0.7f : 1.0f; }
    float styleRelease (GuitarStyle s) noexcept { return s == GuitarStyle::strum ? 1.2f : s == GuitarStyle::pick ? 0.8f : 1.0f; }
    /** A time knob: half way is the character's own time, `octaves` to each side. */
    float around (float middle, float knob, float octaves) noexcept { return middle * std::exp2 ((juce::jlimit (0.0f, 1.0f, knob) - 0.5f) * 2.0f * octaves); }

    constexpr float kBandAttack[3]  { 1.8f, 1.0f, 0.55f };              // of the time shown, which is the middle band's
    constexpr float kBandRelease[3] { 1.4f, 1.0f, 0.75f };
    constexpr float kBandWindow[3]  { 10.0f, 4.0f, 2.0f };              // ms
    constexpr float kSqrt2 = 1.41421356f;

    /** Window of the filter that finds the peaks between the samples: within 0.1 dB up to 20 kHz, also at 44.1 kHz. */
    constexpr double kBeta = 4.5;
    double bessel (double x) noexcept { double sum = 1.0, t = 1.0; for (int i = 1; i < 30; ++i) { t *= x / (2.0 * i); sum += t * t; } return sum; }
}

float Compress::thresholdDb (const CompressParams& p) noexcept
{
    const float a = std::pow (juce::jlimit (0.0f, 1.0f, p.amount), 0.65f);
    switch (p.type)
    {
        case CompType::smooth: return -44.0f * a;
        case CompType::punch:  return 2.0f - 42.0f * a;
        case CompType::multi:
        default:               return -6.0f - 34.0f * a;
    }
}

Compress::Curve Compress::curveFor (const CompressParams& p) noexcept
{
    return p.type == CompType::punch ? Curve { thresholdDb (p), 1.0f / 4.0f - 1.0f, 6.0f } : Curve { thresholdDb (p), 1.0f / 3.2f - 1.0f, 14.0f };
}

float Compress::curveGain (const Curve& c, float level) noexcept
{
    const float over = level - c.threshold, t = over + c.knee * 0.5f;
    if (t <= 0.0f) return 0.0f;
    return t >= c.knee ? over * c.slope : c.slope * t * t / (2.0f * c.knee);
}

UpDownCompressor::Params Compress::bandParams (int band, const CompressParams& p) noexcept
{
    // a guitar is strongest in the lows and has little above the pick: each band is held at its own level
    static constexpr float below[3] { -1.0f, 0.0f, -12.0f };
    static constexpr float ratio[3] { 3.0f, 3.0f, 2.6f };
    UpDownCompressor::Params b;
    b.downThresholdDb = thresholdDb (p) + below[band];
    b.downRatio = ratio[band];
    b.upThresholdDb = b.downThresholdDb - 9.0f;
    b.upRatio = 2.0f;
    b.kneeDb = 8.0f;
    b.maxUpwardGainDb = 9.0f * juce::jlimit (0.0f, 1.0f, p.amount);    // quiet notes come up, the noise floor does not
    b.upwardFloorDb = -66.0f;
    b.upwardFloorFadeDb = 18.0f;
    return b;
}

float Compress::staticGainDb (const CompressParams& p, float level) noexcept
{
    return p.type == CompType::multi ? UpDownCompressor::computeStaticGainDb (level, bandParams (1, p)) : curveGain (curveFor (p), level);
}

float Compress::makeUpDb (const CompressParams& p) noexcept { return juce::jmax (0.0f, -kMadeUp * staticGainDb (p, kTypical[(int) p.type])); }

float Compress::attackMs (const CompressParams& p) noexcept
{
    const float s = styleAttack (p.style);
    switch (p.type)
    {
        case CompType::smooth: return s * around (14.0f, p.attack, 2.5f);
        case CompType::punch:  return s * around (3.0f, p.attack, 3.0f);
        case CompType::multi:
        default:               return s * around (9.0f, p.attack, 2.5f);
    }
}

float Compress::releaseMs (const CompressParams& p) noexcept
{
    const float s = styleRelease (p.style);
    switch (p.type)
    {
        case CompType::smooth: return s * around (300.0f, p.release, 1.6f);
        case CompType::punch:  return s * around (130.0f, p.release, 2.0f);
        case CompType::multi:
        default:               return s * around (140.0f, p.release, 2.0f);
    }
}

float Compress::bandGainDb (int band) const noexcept { return bandGains[(size_t) juce::jlimit (0, 2, band)].load (std::memory_order_relaxed); }

//==============================================================================
void Compress::prepare (double sampleRate)
{
    fs = sampleRate;
    tick = juce::jmax (1, juce::roundToInt (fs / 12000.0));
    engaged.prepare (fs, 20.0);
    isMulti.prepare (fs, 30.0);
    output.prepare (fs, 20.0);
    blend.prepare (fs, 20.0);
    crossover.prepare (fs, kMaxChunk, 2);
    crossover.setNumBands (3);
    crossover.setSlope (Crossover::Slope::db24);
    crossover.setCrossoverFrequency (0, 200.0f);
    crossover.setCrossoverFrequency (1, 3000.0f);
    for (auto& b : split) b.setSize (2, kMaxChunk);
    framePeriod = juce::jmax (1, juce::roundToInt (fs * 0.004));
    history.setFrameRate (fs / framePeriod);
    reset();
}

void Compress::reset() noexcept
{
    engaged.setCurrentAndTarget (0.0f);
    output.setCurrentAndTarget (1.0f);
    blend.setCurrentAndTarget (1.0f);
    isMulti.setCurrentAndTarget (0.0f);
    fresh = true;
    amount = 0.0f;
    idle = true;
    singleRuns = multiRuns = false;
    for (auto& g : bandGains) g = 0.0f;
    deepest = 0.0f;
    reductionDb = 0.0f;
    frameCount = 0;
    frameIn = frameOut = frameGain = 0.0f;
}

void Compress::pushHistory (float in, float out, float gain, int n) noexcept
{
    frameIn = juce::jmax (frameIn, in);
    frameOut = juce::jmax (frameOut, out);
    frameGain = juce::jmin (frameGain, gain);
    if ((frameCount += n) < framePeriod) return;
    const float level = gainToDb (frameIn);
    history.push ({ level, gainToDb (frameOut), frameGain, level });
    frameCount = 0;
    frameIn = frameOut = frameGain = 0.0f;
}

void Compress::process (float* const* x, int n, const CompressParams& p) noexcept
{
    const bool working = p.on && p.amount > 0.0005f, multi = p.type == CompType::multi;
    const float in = peakOf (x, n);
    output.setTarget (p.on ? dbToGain (p.outputDb) : 1.0f);
    if (fresh) output.setCurrentAndTarget (output.getTarget());      // the first sound is already at its level
    fresh = false;

    if (! working && engaged.getCurrent() <= 0.0f)
    {
        if (! idle)
        {
            idle = true;
            singleRuns = multiRuns = false;
            reductionDb = 0.0f;
            for (auto& g : bandGains) g = 0.0f;
        }
        if (output.isSmoothing() || ! juce::exactlyEqual (output.getCurrent(), 1.0f))
            for (int i = 0; i < n; ++i) { const float g = output.getNext(); x[0][i] *= g; x[1][i] *= g; }
        pushHistory (in, peakOf (x, n), 0.0f, n);
        return;
    }

    CompressParams now = p;
    if (working)
    {
        amount = idle ? p.amount : amount + blockCoeff (12.0, fs, n) * (p.amount - amount);
        if (std::abs (p.amount - amount) < 1.0e-4f) amount = p.amount;
    }
    now.amount = amount;                                                // switched off, it fades out as it was
    engaged.setTarget (working ? 1.0f : 0.0f);
    isMulti.setTarget (multi ? 1.0f : 0.0f);
    blend.setTarget (p.mix);
    if (idle) for (auto* s : { &isMulti, &blend }) s->setCurrentAndTarget (s->getTarget());
    idle = false;
    deepest = 0.0f;

    const bool runSingle = ! multi || isMulti.getCurrent() < 1.0f, runMulti = multi || isMulti.getCurrent() > 0.0f;
    float dry[2][kMaxChunk], wet[2][kMaxChunk], plain[2][kMaxChunk];
    for (int c = 0; c < 2; ++c) std::copy_n (x[c], n, dry[c]);
    float* const w[2] { wet[0], wet[1] };
    float* const q[2] { plain[0], plain[1] };
    if (runMulti) processMulti (x, w, q, n, now);
    else if (multiRuns) for (auto& g : bandGains) g.store (0.0f, std::memory_order_relaxed);
    multiRuns = runMulti;
    if (runSingle) processSingle (x, n, now);
    singleRuns = runSingle;

    const bool steady = ! (engaged.isSmoothing() || isMulti.isSmoothing() || blend.isSmoothing() || output.isSmoothing());
    if (steady && engaged.getCurrent() >= 1.0f && blend.getCurrent() >= 1.0f)
    {
        const float out = output.getCurrent();
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) x[c][i] = out * (multi ? wet[c][i] : x[c][i]);
    }
    else
        for (int i = 0; i < n; ++i)
        {
            const float e = engaged.getNext(), b = isMulti.getNext(), m = blend.getNext(), out = output.getNext();
            for (int c = 0; c < 2; ++c)
            {
                const float d = dry[c][i];
                float y = runSingle ? d + m * (x[c][i] - d) : 0.0f;
                if (runMulti)
                {
                    const float z = plain[c][i] + m * (wet[c][i] - plain[c][i]);
                    y = runSingle ? y + b * (z - y) : z;
                }
                x[c][i] = out * (d + e * (y - d));
            }
        }

    const float reduction = juce::jmin (0.0f, deepest);
    reductionDb = reduction;
    pushHistory (in, peakOf (x, n), reduction, n);
}

//==============================================================================
void Compress::Ear::hear (const float* l, const float* r, int n, double g) noexcept
{
    double a = low[0], b = low[1];
    float s0 = sum[0], s1 = sum[1], top = peak;
    for (int i = 0; i < n; ++i)
    {
        const double va = (l[i] - a) * g, vb = (r[i] - b) * g;
        const auto da = (float) (l[i] - (va + a)), db = (float) (r[i] - (vb + b));
        a += 2.0 * va;
        b += 2.0 * vb;
        s0 += da * da;
        s1 += db * db;
        top = juce::jmax (top, std::abs (da), std::abs (db));
    }
    low = { flushDenormal (a), flushDenormal (b) };
    sum = { s0, s1 };
    peak = top;
}

float Compress::Ear::power (int samples, float window) noexcept
{
    for (size_t c = 0; c < 2; ++c)
    {
        square[c] += window * (sum[c] / (float) samples - square[c]);
        if (square[c] < 1.0e-15f) square[c] = 0.0f;
        sum[c] = 0.0f;
    }
    return juce::jmax (square[0], square[1]);
}

void Compress::processSingle (float* const* x, int n, const CompressParams& given) noexcept
{
    auto& s = single;
    CompressParams p = given;
    if (p.type == CompType::multi) p.type = s.type;                     // on its way out it stays what it was
    const auto goal = curveFor (p);
    if (! singleRuns)
    {
        // comes in: the first steps go straight to where the level is
        s = {};
        s.type = p.type;
        s.curve = goal;
        s.typical = kTypical[(int) p.type];
        s.settling = juce::roundToInt (fs * 0.02);
        s.lift = fastDbToGain (-kMadeUp * curveGain (goal, kTypical[(int) p.type]));
    }
    if (p.type != s.type)
    {
        // the same reduction goes on, only its way of moving changes
        const float reduction = s.type == CompType::smooth ? 0.5f * s.fast + 0.5f * juce::jmax (s.fast, s.slow) : s.fast;
        s.fast = s.slow = reduction;
        s.type = p.type;
    }
    const float glide = blockCoeff (10.0, fs, n);
    s.curve.threshold += glide * (goal.threshold - s.curve.threshold);
    s.curve.slope += glide * (goal.slope - s.curve.slope);
    s.curve.knee += glide * (goal.knee - s.curve.knee);
    s.typical += glide * (kTypical[(int) p.type] - s.typical);

    const bool smooth = p.type == CompType::smooth;
    const float attack = attackMs (p), release = releaseMs (p);
    const double window = smooth ? juce::jlimit (1.0, 6.0, 0.4 * (double) attack) : 1.2;
    const auto coeff = [this] (double ms) { return blockCoeff (juce::jmax (0.02, ms), fs, tick); };
    // the level needs a moment itself: what is left of the time belongs to the gain
    const float quickIn = coeff (s.settling > 0 ? 1.0 : attack - (smooth ? 0.35 * window : 0.25)), quickOut = coeff (release * (smooth ? kQuickStage : 1.0f));
    const float slowIn = coeff (attack * kPatientAttack), slowOut = coeff (release * kPatientStage);
    const float rms = coeff (window), fall = coeff (10.0);
    s.settling = juce::jmax (0, s.settling - n);

    const double g = std::tan (kPi * juce::jlimit (5.0, 0.4 * fs, (double) p.lowCutHz) / fs), ear = g / (1.0 + g);
    const float lift = fastDbToGain (-kMadeUp * curveGain (s.curve, s.typical)), liftStep = (lift - s.lift) / (float) n;
    float now = s.lift;
    for (int done = 0; done < n;)
    {
        const int m = juce::jmin (tick - s.count, n - done);
        s.ear.hear (x[0] + done, x[1] + done, m, ear);
        for (int i = done; i < done + m; ++i)
        {
            s.gain += s.step;
            now += liftStep;
            const float k = s.gain * now;
            x[0][i] *= k;
            x[1][i] *= k;
        }
        done += m;
        if ((s.count += m) < tick) continue;
        s.count = 0;
        const float average = kSqrt2 * std::sqrt (s.ear.power (tick, rms));
        s.peak = juce::jmax (s.ear.peak, s.peak + fall * (s.ear.peak - s.peak));
        s.ear.peak = 0.0f;
        // Smooth listens to the average, Punch mostly to the peaks
        const float level = smooth ? average : 0.35f * average + 0.65f * s.peak;
        const float wanted = -curveGain (s.curve, fastGainToDb (level));
        s.fast += (wanted > s.fast ? quickIn : quickOut) * (wanted - s.fast);
        s.slow = smooth ? s.slow + (wanted > s.slow ? slowIn : slowOut) * (wanted - s.slow) : s.fast;
        const float reduction = 0.5f * s.fast + 0.5f * juce::jmax (s.fast, s.slow);
        s.step = (fastDbToGain (-reduction) - s.gain) / (float) tick;
        deepest = juce::jmin (deepest, -reduction);
    }
    s.lift = lift;
}

void Compress::processMulti (const float* const* x, float* const* wet, float* const* plain, int n, const CompressParams& p) noexcept
{
    CompressParams mine = p;
    mine.type = CompType::multi;
    if (! multiRuns)
    {
        bands = {};
        bandCount = 0;
        crossover.reset();
        bandLift = fastDbToGain (makeUpDb (mine));
    }
    float* const in[2] { const_cast<float*> (x[0]), const_cast<float*> (x[1]) };
    const juce::AudioBuffer<float> input (in, 2, n);
    crossover.process (input, split.data(), n);

    UpDownCompressor::Params curves[3];
    float quick[3], slow[3], window[3];
    const float attack = attackMs (mine), release = releaseMs (mine);
    for (int b = 0; b < 3; ++b)
    {
        curves[b] = bandParams (b, mine);
        quick[b] = blockCoeff (juce::jmax (0.1, (double) attack * kBandAttack[b] - 0.35 * kBandWindow[b]), fs, tick);
        slow[b] = blockCoeff (release * kBandRelease[b], fs, tick);
        window[b] = blockCoeff (kBandWindow[b], fs, tick);
    }
    const double g = std::tan (kPi * juce::jlimit (5.0, 0.4 * fs, (double) p.lowCutHz) / fs), ear = g / (1.0 + g);
    const float lift = fastDbToGain (makeUpDb (mine)), liftStep = (lift - bandLift) / (float) n;
    for (int c = 0; c < 2; ++c) { std::fill_n (wet[c], n, 0.0f); std::fill_n (plain[c], n, 0.0f); }

    for (int done = 0; done < n;)
    {
        const int m = juce::jmin (tick - bandCount, n - done);
        const bool steps = bandCount + m >= tick;
        for (int b = 0; b < 3; ++b)
        {
            auto& band = bands[(size_t) b];
            const float* l = split[(size_t) b].getReadPointer (0, done);
            const float* r = split[(size_t) b].getReadPointer (1, done);
            // the low cut of the detector belongs to the lows, the other bands have none anyway
            band.ear.hear (l, r, m, b == 0 ? ear : 0.0);
            for (int i = 0; i < m; ++i)
            {
                band.gain += band.step;
                wet[0][done + i] += band.gain * l[i];
                wet[1][done + i] += band.gain * r[i];
                plain[0][done + i] += l[i];
                plain[1][done + i] += r[i];
            }
            if (! steps) continue;
            const float level = kSqrt2 * std::sqrt (band.ear.power (tick, window[b]));
            const float wanted = UpDownCompressor::computeStaticGainDb (fastGainToDb (level), curves[b]);
            band.change += (wanted < band.change ? quick[b] : slow[b]) * (wanted - band.change);
            band.step = (fastDbToGain (band.change) - band.gain) / (float) tick;
            deepest = juce::jmin (deepest, band.change);
        }
        bandCount = steps ? 0 : bandCount + m;
        done += m;
    }
    for (int i = 0; i < n; ++i)
    {
        const float k = bandLift + liftStep * (float) (i + 1);
        wet[0][i] *= k;
        wet[1][i] *= k;
    }
    bandLift = lift;
    for (size_t b = 0; b < 3; ++b) bandGains[b].store (bands[b].change, std::memory_order_relaxed);
}

//==============================================================================
// Limiter
//==============================================================================
void Limiter::prepare (double sampleRate)
{
    fs = sampleRate;
    lookahead = juce::jmax (8, juce::roundToInt (fs * 0.001));
    latency = lookahead + kTaps / 2;

    // Peaks between the samples: a windowed sinc read at the quarters (far above what can be heard the half is enough)
    phases = fs < 120000.0 ? 3 : 1;
    overshoot = 1.0f;
    for (int p = 0; p < phases; ++p)
    {
        const double at = (double) (p + 1) / (double) (phases + 1);
        double sum = 0.0;
        std::array<double, kTaps> h {};
        for (int k = 0; k < kTaps; ++k)
        {
            const double d = (double) (k - kTaps / 2 + 1) - at, w = d / (kTaps / 2);       // between the two middle taps
            h[(size_t) k] = std::sin (kPi * d) / (kPi * d) * bessel (kBeta * std::sqrt (juce::jmax (0.0, 1.0 - w * w))) / bessel (kBeta);
            sum += h[(size_t) k];
        }
        float most = 0.0f;
        for (int k = 0; k < kTaps; ++k)
        {
            between[(size_t) p][(size_t) k] = (float) (h[(size_t) k] / sum);
            most += std::abs (between[(size_t) p][(size_t) k]);
        }
        overshoot = juce::jmax (overshoot, most);
    }

    for (auto& d : delay) d.assign ((size_t) latency, 0.0f);
    box.assign ((size_t) lookahead, 1.0f);
    peaks.assign ((size_t) (lookahead + 2), 0.0f);
    queue.assign (peaks.size(), 0);
    releaseCoeff = onePoleCoeff (70.0, fs);
    ceiling.prepare (fs, 25.0);
    engaged.prepare (fs, 10.0);
    reset();
}

void Limiter::reset() noexcept
{
    for (auto& d : delay) std::fill (d.begin(), d.end(), 0.0f);
    for (auto& r : recent) r.fill (0.0f);
    std::fill (box.begin(), box.end(), 1.0f);
    boxSum = (double) lookahead;
    pos = boxPos = slot = queueHead = queueSize = 0;
    released = 1.0f;
    calm = 1 << 20;
    fresh = true;
    reductionDb = 0.0f;
}

void Limiter::findPeaks (const float* const* x, float* top, int n) noexcept
{
    // the newest sample that has kTaps / 2 samples after it
    constexpr int behind = kTaps / 2;
    for (int i = 0; i < n; ++i) top[i] = 0.0f;
    for (size_t c = 0; c < 2; ++c)
    {
        float* line = recent[c].data();
        std::copy_n (x[c], n, line + kTaps);
        for (int i = 0; i < n; ++i) top[i] = juce::jmax (top[i], std::abs (line[kTaps + i - behind]));
        for (int p = 0; p < phases; ++p)
        {
            float y[kMaxChunk] {};
            for (int k = 0; k < kTaps; ++k)
            {
                const float h = between[(size_t) p][(size_t) k];
                const float* from = line + 1 + k;
                for (int i = 0; i < n; ++i) y[i] += h * from[i];
            }
            for (int i = 0; i < n; ++i) top[i] = juce::jmax (top[i], std::abs (y[i]));
        }
        std::copy_n (line + n, kTaps, line);
    }
}

void Limiter::process (float* const* x, int n, bool on, float ceilingDb) noexcept
{
    const float goal = dbToGain (ceilingDb);
    ceiling.setTarget (goal);
    engaged.setTarget (on ? 1.0f : 0.0f);
    if (fresh)
    {
        fresh = false;
        ceiling.setCurrentAndTarget (goal);
        engaged.setCurrentAndTarget (on ? 1.0f : 0.0f);
    }

    // nothing near the ceiling, nothing held back: only the delay is left
    const bool near = peakOf (x, n) * overshoot * 1.001f >= juce::jmin (goal, ceiling.getCurrent());
    calm = near ? 0 : juce::jmin (calm + n, 1 << 20);
    const bool off = engaged.getCurrent() <= 0.0f && ! on;
    if (off || (calm > latency + lookahead + kMaxChunk && released >= 1.0f && boxSum >= (double) lookahead))
    {
        if (queueSize > 0 || off)
        {
            queueHead = queueSize = 0;
            released = 1.0f;
            std::fill (box.begin(), box.end(), 1.0f);
            boxSum = (double) lookahead;
        }
        ceiling.skip (n);
        engaged.skip (n);
        for (size_t c = 0; c < 2; ++c)
        {
            float* line = recent[c].data();
            std::copy_n (x[c], n, line + kTaps);
            std::copy_n (line + n, kTaps, line);
        }
        for (int c = 0; c < 2; ++c)
        {
            int at = pos;
            float* d = delay[(size_t) c].data();
            for (int i = 0; i < n; ++i)
            {
                std::swap (d[at], x[c][i]);
                at = at + 1 == latency ? 0 : at + 1;
            }
        }
        pos = (pos + n) % latency;
        reductionDb = 0.0f;
        return;
    }

    float top[kMaxChunk];
    findPeaks (x, top, n);
    const int size = (int) peaks.size();
    float lowest = 1.0f;
    for (int i = 0; i < n; ++i)
    {
        // highest peak of the look-ahead: a queue of falling peaks, the oldest leaves when its time is over
        if (queueSize > 0 && queue[(size_t) queueHead] == (slot + 1) % size) { queueHead = (queueHead + 1) % size; --queueSize; }
        peaks[(size_t) slot] = top[i];
        while (queueSize > 0 && peaks[(size_t) queue[(size_t) ((queueHead + queueSize - 1) % size)]] <= top[i]) --queueSize;
        queue[(size_t) ((queueHead + queueSize) % size)] = slot;
        ++queueSize;
        slot = slot + 1 == size ? 0 : slot + 1;

        // the ceiling applies when the sound comes out, so a moving one needs no second thought
        const float most = ceiling.getNext(), peak = peaks[(size_t) queue[(size_t) queueHead]];
        const float wanted = peak > most ? most / peak : 1.0f;
        released = wanted < released ? wanted : released + releaseCoeff * (wanted - released);
        if (wanted >= 1.0f && released > 0.99999f) released = 1.0f;
        boxSum += (double) released - (double) box[(size_t) boxPos];
        box[(size_t) boxPos] = released;
        boxPos = boxPos + 1 == lookahead ? 0 : boxPos + 1;
        float gain = released >= 1.0f && boxSum > (double) lookahead - 1.0e-6 ? 1.0f : juce::jmin (1.0f, (float) (boxSum / lookahead));
        const float e = engaged.getNext();
        gain = 1.0f + e * (gain - 1.0f);
        lowest = juce::jmin (lowest, gain);

        for (int c = 0; c < 2; ++c)
        {
            float& held = delay[(size_t) c][(size_t) pos];
            const float y = held * gain;
            held = x[c][i];
            x[c][i] = e >= 1.0f ? juce::jlimit (-most, most, y) : y;
        }
        pos = pos + 1 == latency ? 0 : pos + 1;
    }
    if (released >= 1.0f && boxSum > (double) lookahead - 1.0e-6)
    {
        // the running sum collects rounding: start it afresh where nothing is held back
        bool open = true;
        for (auto b : box) open = open && b >= 1.0f;
        if (open) boxSum = (double) lookahead;
    }
    reductionDb = fastGainToDb (lowest);
}

} // namespace stag
