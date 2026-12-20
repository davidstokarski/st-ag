#include "DeNoise.h"
#include "FxTools.h"

namespace stag
{

using namespace st::dsp;
using fx::blockCoeff;
using fx::peakOf;

namespace
{
    constexpr float kSilenceDb = -100.0f;      // quieter than this is an empty region, not noise to learn from
    constexpr float kMaxOffsetDb = 45.0f;      // a stage's threshold never sits further below the full-band one
    constexpr int kLearnAfterMs = 120;         // below the threshold for this long = noise, not a gap between notes
    constexpr float kAttackRiseDb = 9.0f;      // this much louder than any moment of the last 25 ms = a pick's attack
    constexpr int kAttackBuckets = 4;          // x 5 ms
    // Used until something has been learned: a pickup's hiss and hum, erring towards removing less.
    constexpr std::array<float, 6> kDefaultOffsetDb { 0.0f, 4.0f, 7.0f, 10.0f, 14.0f, 18.0f };
}

void DeNoise::prepare (double sampleRate)
{
    fs = sampleRate;
    // The full-band detector only drops DC, first order: a steeper filter would ring on after a damped string.
    const double w = std::tan (kPi * 25.0 / fs);
    stillG = w / (1.0 + w);
    for (size_t k = 1; k < (size_t) numStages; ++k)
    {
        const double hz = juce::jmin ((double) cornerHz[k], 0.4 * fs);
        const double q[2] { 0.541196, 1.306563 };                    // 4th-order Butterworth
        for (size_t s = 0; s < 2; ++s)
        {
            const auto c = BiquadCoeffs::design (BiquadType::highPass, fs, hz, q[s]);
            detectors[k][s] = {};
            detectors[k][s].b0 = c.b0;
            detectors[k][s].b1 = c.b1;
            detectors[k][s].a1 = c.a1;
            detectors[k][s].a2 = c.a2;
        }
        const double g = std::tan (kPi * hz / fs);
        lowG[k] = g / (1.0 + g);
    }
    openCoeff = onePoleCoeff (0.1, fs);
    closeCoeff = onePoleCoeff (settings.releaseMs, fs);
    learnDown = onePoleCoeff (150.0, 1000.0);
    learnUp = onePoleCoeff (4000.0, 1000.0);
    pieceLength = juce::jmax (1, juce::roundToInt (fs / 6000.0));     // the detectors look at pieces of 0.17 ms
    bucketLength = juce::jmax (1, juce::roundToInt (fs * 0.005));
    tickLength = juce::jmax (1, juce::roundToInt (fs * 0.001));
    frameLength = juce::jmax (1, juce::roundToInt (fs * 0.004));
    history.setFrameRate (fs / (double) frameLength);
    engaged.prepare (fs, 10.0);
    listening.prepare (fs, 10.0);
    reset();
}

void DeNoise::reset() noexcept
{
    running = false;
    engaged.setCurrentAndTarget (0.0f);
    listening.setCurrentAndTarget (0.0f);
    frameCount = 0;
    frameIn = frameOut = frameDetector = 0.0f;
    energyIn = energyOut = 0.0;
    for (auto& g : sharedGain) g.store (1.0f, std::memory_order_relaxed);
}

/** Comes in with nothing in its filters. The learned noise stays. */
void DeNoise::start() noexcept
{
    running = true;
    for (auto& stage : detectors) for (auto& f : stage) for (int c = 0; c < 2; ++c) f.z1[c] = f.z2[c] = 0.0;
    for (auto& s : low) s = {};
    still = {};
    bucketCount = bucketIndex = tickCount = attackBuckets = 0;
    for (auto& c : ch)
    {
        for (auto& b : c.buckets) b.fill (0.0f);
        c.level.fill (0.0f);
        c.recentDb.fill (kMinusInfDb);
        c.quietMs = 0;
    }
    strength = settings.amount;
    updateThresholds();
    gain = target;                  // closed: no burst of noise when playback starts
}

//==============================================================================
void DeNoise::updateThresholds() noexcept
{
    for (auto& c : ch)
        for (size_t k = 0; k < (size_t) numStages; ++k)
        {
            const float offset = c.learned ? juce::jlimit (0.0f, kMaxOffsetDb, c.noiseDb[0] - c.noiseDb[k]) : kDefaultOffsetDb[k];
            c.thresholdDb[k] = settings.thresholdDb - offset;
            if (c.learned) c.thresholdDb[k] = juce::jmin (c.thresholdDb[k], c.noiseDb[k] + aboveNoiseDb);
        }
    updateTargets();
}

void DeNoise::updateTargets() noexcept
{
    if (attackBuckets > 0) { target.fill (1.0f); return; }
    for (size_t k = 0; k < (size_t) numStages; ++k)
    {
        // the side that has more to say decides for both
        float below = 1.0f;
        for (auto& c : ch) below = juce::jmin (below, (c.thresholdDb[k] - fastGainToDb (c.level[k])) / kneeDb);
        below = juce::jmax (0.0f, below);
        const float amount = below * below * (3.0f - 2.0f * below) * strength;
        target[k] = amount > 0.0f ? fastDbToGain (-rangeDb[k] * amount) : 1.0f;
    }
}

void DeNoise::learn (int channel) noexcept
{
    auto& c = ch[(size_t) channel];
    const float full = fastGainToDb (c.level[0]);
    if (full >= settings.thresholdDb || full < kSilenceDb) { c.quietMs = 0; return; }
    // a steep fall is the edge of an empty region (or a hand on the strings), not noise
    if (full < *std::max_element (c.recentDb.begin(), c.recentDb.end()) - 4.0f) { c.quietMs = juce::jmin (c.quietMs, kLearnAfterMs - 30); return; }
    if (++c.quietMs < kLearnAfterMs) return;

    // Follow the floor: down quickly, up slowly, so the tail of a chord hardly moves it and the pause after it corrects it.
    for (size_t k = 0; k < (size_t) numStages; ++k)
    {
        const float now = fastGainToDb (c.level[k]);
        auto& n = c.noiseDb[k];
        n = c.learned ? n + (now - n) * (now < n ? learnDown : learnUp) : now;
    }
    c.learned = true;
    updateThresholds();
    publish (channel);
}

void DeNoise::publish (int channel) noexcept
{
    const auto i = (size_t) channel;
    for (size_t k = 0; k < (size_t) numStages; ++k) sharedNoise[i][k].store (ch[i].noiseDb[k], std::memory_order_relaxed);
    sharedLearned[i].store (ch[i].learned, std::memory_order_release);
}

void DeNoise::takeRestored() noexcept
{
    const int number = restoredNumber.load (std::memory_order_acquire);
    if (number == takenNumber.load (std::memory_order_relaxed)) return;
    for (size_t i = 0; i < 2; ++i)
    {
        for (size_t k = 0; k < (size_t) numStages; ++k) ch[i].noiseDb[k] = restoredNoise[i][k].load (std::memory_order_relaxed);
        ch[i].learned = restoredLearned[i].load (std::memory_order_relaxed);
        publish ((int) i);
    }
    updateThresholds();
    takenNumber.store (number, std::memory_order_release);           // a newer one meanwhile is taken with the next chunk
}

//==============================================================================
void DeNoise::pushHistory (int n) noexcept
{
    if ((frameCount += n) < frameLength) return;
    st::LevelHistory::Frame f;
    f.inDb = gainToDb (frameIn);
    f.outDb = gainToDb (frameOut);
    f.detDb = gainToDb (frameDetector);
    f.grDb = energyIn > 1.0e-12 ? juce::jlimit (-96.0f, 0.0f, powerToDb ((float) (energyOut / energyIn))) : 0.0f;
    history.push (f);
    frameCount = 0;
    frameIn = frameOut = frameDetector = 0.0f;
    for (size_t k = 0; k < (size_t) numStages; ++k) sharedGain[k].store (running ? gain[k] : 1.0f, std::memory_order_relaxed);
}

void DeNoise::process (float* const* x, int n, const DeNoiseParams& p) noexcept
{
    takeRestored();
    const bool wanted = p.on && p.amount > 0.0005f;
    if (! wanted && engaged.getCurrent() <= 0.0f)
    {
        running = false;
        const float peak = peakOf (x, n);
        frameIn = juce::jmax (frameIn, peak);
        frameOut = frameDetector = frameIn;
        energyIn = energyOut = 0.0;
        pushHistory (n);
        return;
    }

    const float amount = wanted ? p.amount : settings.amount;        // switched off, it fades out as it was
    const bool moved = ! juce::exactlyEqual (p.thresholdDb, settings.thresholdDb);
    if (! juce::exactlyEqual (p.releaseMs, settings.releaseMs)) closeCoeff = onePoleCoeff (p.releaseMs, fs);
    settings = p;
    settings.amount = amount;
    if (! running) start();
    else if (moved || ! juce::exactlyEqual (strength, amount))
    {
        strength += blockCoeff (10.0, fs, n) * (amount - strength);
        if (std::abs (amount - strength) < 1.0e-4f) strength = amount;
        updateThresholds();
    }
    engaged.setTarget (wanted ? 1.0f : 0.0f);
    listening.setTarget (p.listen ? 1.0f : 0.0f);

    for (int done = 0; done < n;)
    {
        const int m = juce::jmin (juce::jmin (pieceLength, n - done), juce::jmin (bucketLength - bucketCount, tickLength - tickCount));
        float* const part[2] { x[0] + done, x[1] + done };
        processPiece (part, m);
        done += m;
    }
    for (auto& s : low) for (auto& v : s) v = flushDenormal (v);
    for (auto& stage : detectors) for (auto& f : stage) for (int c = 0; c < 2; ++c) { f.z1[c] = flushDenormal (f.z1[c]); f.z2[c] = flushDenormal (f.z2[c]); }
}

void DeNoise::detect (const float* const* x, int n, float (&peaks)[numStages][2]) noexcept
{
    for (size_t c = 0; c < 2; ++c)
    {
        double s = still[c];
        float top = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const double v = ((double) x[c][i] - s) * stillG, y = (double) x[c][i] - (v + s);
            s += 2.0 * v;
            top = juce::jmax (top, (float) std::abs (y));
        }
        still[c] = flushDenormal (s);
        peaks[0][c] = top;
    }
    for (size_t k = 1; k < (size_t) numStages; ++k)
    {
        auto& f = detectors[k][0];
        auto& g = detectors[k][1];
        double p1[2] { f.z1[0], f.z1[1] }, p2[2] { f.z2[0], f.z2[1] }, q1[2] { g.z1[0], g.z1[1] }, q2[2] { g.z2[0], g.z2[1] }, top[2] {};
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
            {
                const double in = x[c][i], a = in * f.b0, mid = a + p1[c];
                p1[c] = in * f.b1 - mid * f.a1 + p2[c];
                p2[c] = a - mid * f.a2;                               // a high-pass: b2 = b0
                const double b = mid * g.b0, out = b + q1[c];
                q1[c] = mid * g.b1 - out * g.a1 + q2[c];
                q2[c] = b - out * g.a2;
                top[c] = std::max (top[c], std::abs (out));
            }
        for (int c = 0; c < 2; ++c)
        {
            f.z1[c] = p1[c];
            f.z2[c] = p2[c];
            g.z1[c] = q1[c];
            g.z2[c] = q2[c];
            peaks[k][c] = (float) top[c];
        }
    }
}

void DeNoise::processPiece (float* const* x, int n) noexcept
{
    float peaks[numStages][2];
    detect (x, n, peaks);
    bool louder = false, attack = false;
    for (size_t i = 0; i < 2; ++i)
    {
        auto& c = ch[i];
        const float before = c.level[0];
        for (size_t k = 0; k < (size_t) numStages; ++k)
        {
            auto& bucket = c.buckets[k][(size_t) bucketIndex];
            bucket = juce::jmax (bucket, peaks[k][i]);
            if (bucket > c.level[k]) { c.level[k] = bucket; louder = true; }
        }
        if (c.level[0] > before)
        {
            const float now = fastGainToDb (c.level[0]);
            attack = attack || (now >= juce::jmin (settings.thresholdDb, c.thresholdDb[0] + 3.0f) && now >= *std::min_element (c.recentDb.begin(), c.recentDb.end()) + kAttackRiseDb);
        }
    }
    if (attack)
    {
        // open everything before the detectors have made up their minds
        attackBuckets = kAttackBuckets;
        target.fill (1.0f);
    }
    else if (louder) updateTargets();

    float wet[2][kMaxChunk];
    double y[2][kMaxChunk];
    for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) y[c][i] = x[c][i];
    for (size_t k = 0; k < (size_t) numStages; ++k)
    {
        float g = gain[k];
        const float t = target[k], coeff = t > g ? openCoeff : closeCoeff;
        double a = low[k][0], b = low[k][1];
        const double lg = lowG[k];
        if (k == 0)
        {
            if (! (g >= 1.0f && t >= 1.0f))
                for (int i = 0; i < n; ++i)
                {
                    g += (t - g) * coeff;
                    y[0][i] *= (double) g;
                    y[1][i] *= (double) g;
                }
        }
        else
        {
            const bool open = g >= 1.0f && t >= 1.0f;                // only the filters have to go on
            for (int i = 0; i < n; ++i)
            {
                const double va = (y[0][i] - a) * lg, vb = (y[1][i] - b) * lg, la = va + a, lb = vb + b;
                a = la + va;
                b = lb + vb;
                if (open) continue;
                g += (t - g) * coeff;
                y[0][i] += ((double) g - 1.0) * (y[0][i] - la);
                y[1][i] += ((double) g - 1.0) * (y[1][i] - lb);
            }
            low[k] = { a, b };
        }
        gain[k] = std::abs (t - g) < 1.0e-5f ? t : g;                // lands exactly, so an open stage is exactly transparent
    }
    for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) wet[c][i] = (float) y[c][i];

    // the display shows the cleaned sound, also while listening to what is taken away
    const bool plain = engaged.getCurrent() >= 1.0f && ! engaged.isSmoothing() && listening.getCurrent() <= 0.0f && ! listening.isSmoothing();
    double sumIn = 0.0, sumOut = 0.0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
        {
            const float in = x[c][i], out = wet[c][i];
            frameIn = juce::jmax (frameIn, std::abs (in));
            frameOut = juce::jmax (frameOut, std::abs (out));
            sumIn += (double) (in * in);
            sumOut += (double) (out * out);
        }
    const double forget = std::exp (-(double) n / (fs * 0.015));
    energyIn = forget * energyIn + sumIn;
    energyOut = forget * energyOut + sumOut;
    if (plain) for (int c = 0; c < 2; ++c) std::copy_n (wet[c], n, x[c]);
    else
        for (int i = 0; i < n; ++i)
        {
            const float e = engaged.getNext(), l = listening.getNext();
            for (int c = 0; c < 2; ++c)
            {
                const float in = x[c][i], out = wet[c][i] + l * ((in - wet[c][i]) - wet[c][i]);
                x[c][i] = e >= 1.0f ? out : in + e * (out - in);
            }
        }
    for (auto& c : ch) frameDetector = juce::jmax (frameDetector, c.level[0]);

    if ((bucketCount += n) >= bucketLength)
    {
        bucketCount = 0;
        bucketIndex = (bucketIndex + 1) % numBuckets;
        if (attackBuckets > 0) --attackBuckets;
        for (auto& c : ch)
        {
            c.recentDb[(size_t) bucketIndex] = fastGainToDb (c.level[0]);
            for (size_t k = 0; k < (size_t) numStages; ++k)
            {
                c.buckets[k][(size_t) bucketIndex] = 0.0f;
                c.level[k] = *std::max_element (c.buckets[k].begin(), c.buckets[k].end());
            }
        }
        updateTargets();
    }
    if ((tickCount += n) >= tickLength)
    {
        tickCount = 0;
        learn (0);
        learn (1);
    }
    pushHistory (n);
}

//==============================================================================
juce::String DeNoise::getProfile() const
{
    // a restored profile the audio thread hasn't picked up yet (no playback since the session opened) is still the profile
    const bool pending = isPending();
    const auto& noise = pending ? restoredNoise : sharedNoise;
    const auto& learned = pending ? restoredLearned : sharedLearned;
    juce::StringArray rows;
    bool any = false;
    for (size_t i = 0; i < 2; ++i)
    {
        juce::StringArray row;
        if (learned[i].load (std::memory_order_acquire))
        {
            any = true;
            for (const auto& n : noise[i]) row.add (juce::String (n.load (std::memory_order_relaxed), 1));
        }
        rows.add (row.joinIntoString (" "));
    }
    return any ? rows.joinIntoString ("|") : juce::String();
}

void DeNoise::setProfile (const juce::String& text)
{
    const auto rows = juce::StringArray::fromTokens (text, "|", {});
    const juce::ScopedLock sl (restoring);
    for (size_t i = 0; i < 2; ++i)
    {
        const auto values = juce::StringArray::fromTokens (rows[(int) i], " ", {});
        const bool valid = values.size() == numStages;
        for (size_t k = 0; k < (size_t) numStages; ++k)
            restoredNoise[i][k].store (valid ? juce::jlimit (-120.0f, 0.0f, values[(int) k].getFloatValue()) : kMinusInfDb, std::memory_order_relaxed);
        restoredLearned[i].store (valid, std::memory_order_relaxed);
    }
    restoredNumber.fetch_add (1, std::memory_order_release);
}

float DeNoise::noiseFloorDb() const noexcept
{
    const bool pending = isPending();
    const auto& noise = pending ? restoredNoise : sharedNoise;
    const auto& learned = pending ? restoredLearned : sharedLearned;
    float db = kMinusInfDb;
    for (size_t i = 0; i < 2; ++i)
        if (learned[i].load (std::memory_order_acquire)) db = juce::jmax (db, noise[i][0].load (std::memory_order_relaxed));
    return db;
}

float DeNoise::responseDb (float hz) const noexcept
{
    float db = gainToDb (sharedGain[0].load (std::memory_order_relaxed));
    for (size_t k = 1; k < (size_t) numStages; ++k)
    {
        // first-order high shelf: |1 + (g - 1) HP|
        const float g = sharedGain[k].load (std::memory_order_relaxed), r = hz / cornerHz[k];
        db += powerToDb ((1.0f + g * g * r * r) / (1.0f + r * r));
    }
    return db;
}

} // namespace stag
