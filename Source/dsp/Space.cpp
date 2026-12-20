#include "Space.h"

namespace stag
{

using namespace st::dsp;
using fx::blockCoeff;
using fx::peakOf;

namespace
{
    constexpr juce::int64 kDriftSeed = 0x4443;
    constexpr float kReverbLevel = 0.75f;       // as loud as the guitar it comes from at 100 %
    inline double sine (double turns) noexcept { return std::sin (kTwoPi * turns); }
    inline void advance (double& turns, double step) noexcept { turns += step; turns -= std::floor (turns); }
    inline void glide (float& value, float goal, float k) noexcept { value += k * (goal - value); if (std::abs (goal - value) < 1.0e-5f) value = goal; }
}

//==============================================================================
// Chorus
//==============================================================================
void Chorus::prepare (double sampleRate)
{
    fs = sampleRate;
    insert.prepare (fs);
    line.prepare ((int) (fs * 0.04));
    low.prepare (fs, true);
    high.prepare (fs, false);
    reset();
}

void Chorus::reset() noexcept
{
    insert.reset();
    line.clear();
    low.reset();
    high.reset();
    turn = 0.0;
    phase.store (0.0f, std::memory_order_relaxed);
}

void Chorus::process (float* const* x, int n, const ChorusParams& p) noexcept
{
    if (! insert.begin (p.on, p.mix)) return;
    if (insert.justStarted())
    {
        line.clear();
        low.reset();
        high.reset();
        depth = p.depth;
        rate = p.rateHz;
        width = p.width;
        times[0][0] = 0.0;
    }
    const float k = blockCoeff (25.0, fs, n), widthFrom = width;
    glide (depth, p.depth, k);
    glide (rate, p.rateHz, k);
    glide (width, p.width, k);
    advance (turn, (double) rate * n / fs);
    phase.store ((float) turn, std::memory_order_relaxed);

    // Two voices a side, the sides up to a quarter turn apart. The faster it turns the smaller the way: the pitch never
    // leaves the note by more than a fifth of a semitone.
    const double ms = fs * 0.001, reach = (double) depth * juce::jmin (5.5, 1.9 / juce::jmax (0.01, (double) rate));
    const bool first = times[0][0] <= 0.0;
    double from[2][2], step[2][2];
    for (size_t c = 0; c < 2; ++c)
    {
        const double at = turn + (c == 0 ? 0.0 : 0.25 * (double) width);
        const double goal[2] { (10.0 + reach * sine (at)) * ms, (16.5 + 1.1 * reach * sine (at + 0.37)) * ms };
        for (size_t v = 0; v < 2; ++v)
        {
            from[c][v] = first ? goal[v] : times[c][v];
            step[c][v] = (goal[v] - from[c][v]) / (double) n;
            times[c][v] = goal[v];
        }
    }

    float l[kMaxChunk], r[kMaxChunk];
    insert.send (x, l, r, n);
    const float widthStep = (width - widthFrom) / (float) n;
    for (int i = 0; i < n; ++i)
    {
        line.write (l[i], r[i]);
        const double t = (double) (i + 1);
        const float a = 0.72f * (line.read (0, from[0][0] + step[0][0] * t) + line.read (0, from[0][1] + step[0][1] * t));
        const float b = 0.72f * (line.read (1, from[1][0] + step[1][0] * t) + line.read (1, from[1][1] + step[1][1] * t));
        line.advance();
        // width 0 is mono
        const float m = 0.5f * (a + b), s = 0.5f * (a - b) * (widthFrom + widthStep * (float) (i + 1));
        l[i] = m + s;
        r[i] = m - s;
    }
    low.process (l, r, n, p.lowCutHz);
    high.process (l, r, n, p.highCutHz);
    insert.finish (x, l, r, n, juce::roundToInt (fs * 0.06), wet);
}

//==============================================================================
// Delay
//==============================================================================
void Delay::prepare (double sampleRate)
{
    fs = sampleRate;
    insert.prepare (fs);
    line.prepare ((int) (fs * ((double) kMaxSeconds + 0.05)));
    apart.prepare ((int) (fs * 0.02));
    low.prepare (fs, true);
    high.prepare (fs, false, 0.6);
    ducker.prepare (fs);
    reset();
}

void Delay::reset() noexcept
{
    insert.reset();
    line.clear();
    apart.clear();
    low.reset();
    high.reset();
    ducker.reset();
    wear = {};
    // the head's movement starts where a new one's does
    slow = flutter = 0.0;
    drift = driftGoal = driftWait = 0.0f;
    random.setSeed (kDriftSeed);
}

void Delay::process (float* const* x, int n, const DelayParams& p) noexcept
{
    if (! insert.begin (p.on, p.mix)) return;
    const double goal = juce::jlimit (0.001, (double) kMaxSeconds, (double) p.seconds), seconds = n / fs;
    const bool first = insert.justStarted();
    if (first)
    {
        line.clear();
        apart.clear();
        low.reset();
        high.reset();
        ducker.reset();
        wear = {};
        type = p.type;
        typeFade = 1.0f;
        time = goal;
    }

    // A new time is reached like on a machine with a moving head: the pitch bends by an octave at most and nothing clicks.
    const double wanted = (double) blockCoeff (90.0, fs, n) * (goal - time);
    time += juce::jlimit (-seconds, 0.75 * seconds, wanted);
    if (std::abs (goal - time) < 1.0e-6) time = goal;

    // a new type fades in after the old one has faded out; the repeats on the line stay
    const float fadeFrom = typeFade, fadeStep = (float) (seconds / 0.025);
    typeFade = type != p.type ? juce::jmax (0.0f, typeFade - fadeStep) : juce::jmin (1.0f, typeFade + fadeStep);

    const float k = first ? 1.0f : blockCoeff (20.0, fs, n);
    const float feedbackFrom = first ? p.feedback : feedback, widthFrom = first ? p.width : width, bounceFrom = first ? (p.pingPong ? 1.0f : 0.0f) : bounce;
    // Switched off, it rings out within ten seconds whatever the feedback is.
    const float most = insert.isActive() ? 0.98f : juce::jmin (0.98f, std::exp2 (-(float) goal));
    glide (feedback, juce::jmin (most, 0.98f * p.feedback), k);
    glide (width, p.width, k);
    glide (bounce, p.pingPong ? 1.0f : 0.0f, k);
    glide (mod, p.mod, k);

    // The head: Analog breathes slowly, Tape wows, flutters and wanders, Clean moves only as much as Modulation asks for
    double moveL, moveR;
    if (type == DelayType::tape)
    {
        if ((driftWait -= (float) seconds) <= 0.0f) { driftWait = 0.23f; driftGoal = random.nextFloat() * 2.0f - 1.0f; }
        drift += blockCoeff (300.0, fs, n) * (driftGoal - drift);
        advance (slow, 0.63 * seconds);
        advance (flutter, 5.7 * seconds);
        moveL = moveR = 0.0016 * (double) mod * (0.7 * sine (slow) + 0.10 * sine (flutter) + 0.8 * (double) drift);
    }
    else
    {
        advance (slow, 0.47 * seconds);
        const double far = type == DelayType::clean ? 0.0016 : 0.0024;
        moveL = far * (double) mod * sine (slow);
        moveR = far * (double) mod * sine (slow + 0.25);
    }
    const double room = juce::jmin (1.0, time / 0.012);                  // the shortest times leave no way to move
    moveL *= room;
    moveR *= room;
    // wide: the right side answers a little later. Outside the loop, so it stays in time however often it repeats.
    const double late = 0.011 * (double) p.width * (p.pingPong ? 0.0 : 1.0) * fs;
    const double offsetFrom = first ? late : offset;
    offset = first ? late : offset + juce::jlimit (-0.25 * n, 0.25 * n, late - offset);
    const double longest = (double) line.maximum();
    const double ends[2] { juce::jlimit (4.0, longest, (time + moveL) * fs - 1.0), juce::jlimit (4.0, longest, (time + moveR) * fs - 1.0) };
    double from[2], step[2];
    for (size_t c = 0; c < 2; ++c)
    {
        from[c] = first ? ends[c] : reads[c];
        step[c] = (ends[c] - from[c]) / (double) n;
        reads[c] = ends[c];
    }

    const double wearGoal = type == DelayType::tape ? 7000.0 : type == DelayType::analog ? 5200.0 : 18000.0;
    const double bend = std::tan (kPi * juce::jmin (wearGoal, 0.45 * fs) / fs), wearG = bend / (1.0 + bend);
    const bool coloured = type != DelayType::clean;

    // One chunk of what comes off the line, then what goes back onto it. The shortest delay (1 ms) can be less than a chunk:
    // then in smaller steps.
    float l[kMaxChunk], r[kMaxChunk], inL[kMaxChunk], inR[kMaxChunk];
    insert.send (x, inL, inR, n);
    const int piece = juce::jlimit (1, kMaxChunk, (int) juce::jmin (from[0], from[1], juce::jmin (ends[0], ends[1])) - 2);
    for (int done = 0; done < n;)
    {
        const int m = juce::jmin (piece, n - done);
        for (int i = 0; i < m; ++i)
        {
            // the line has not moved on yet: look i samples less far back
            const double t = (double) (done + i + 1);
            l[done + i] = line.read (0, from[0] + step[0] * t - (double) i);
            r[done + i] = line.read (1, from[1] + step[1] * t - (double) i);
        }
        low.process (l + done, r + done, m, p.lowCutHz);
        high.process (l + done, r + done, m, p.highCutHz);
        double a = wear[0], b = wear[1];
        for (int i = done; i < done + m; ++i)
        {
            const float t = (float) (i + 1) / (float) n;
            const float turnedDown = feedbackFrom + t * (feedback - feedbackFrom), hop = bounceFrom + t * (bounce - bounceFrom);
            if (coloured) { l[i] = std::tanh (l[i]); r[i] = std::tanh (r[i]); }
            const double va = ((double) l[i] - a) * wearG, vb = ((double) r[i] - b) * wearG;
            l[i] = (float) (va + a);
            r[i] = (float) (vb + b);
            a += 2.0 * va;
            b += 2.0 * vb;
            // ping-pong: in on the left, and every repeat changes sides
            const float backL = turnedDown * juce::jlimit (-2.0f, 2.0f, l[i]), backR = turnedDown * juce::jlimit (-2.0f, 2.0f, r[i]);
            const float toL = inL[i] + backL, toR = inR[i] + backR;
            line.write (toL + hop * (0.5f * (inL[i] + inR[i]) + backR - toL), toR + hop * (backL - toR));
            line.advance();
        }
        wear = { flushDenormal (a), flushDenormal (b) };
        done += m;
    }

    for (int i = 0; i < n; ++i)
    {
        const float t = (float) (i + 1) / (float) n;
        const float open = fadeFrom + t * (typeFade - fadeFrom), w = widthFrom + t * (width - widthFrom);
        apart.write (l[i], r[i]);
        const float left = apart.read (0, 1.0), right = apart.read (1, 1.0 + offsetFrom + (double) t * (offset - offsetFrom));
        apart.advance();
        // ping-pong: how far the repeats go to the sides. Otherwise the time between the sides makes the width.
        const float wide = juce::jmin (1.0f, 3.0f * w) + bounce * (w - juce::jmin (1.0f, 3.0f * w));
        const float m = 0.5f * (left + right) * open, s = 0.5f * (left - right) * wide * open;
        l[i] = m + s;
        r[i] = m - s;
    }
    if (typeFade <= 0.0f) type = p.type;
    ducker.process (peakOf (x, n), l, r, n, p.duck);
    insert.finish (x, l, r, n, (int) ((time + 0.1) * fs), wet);
}

//==============================================================================
// Reverb
//==============================================================================
void Reverb::prepare (double sampleRate)
{
    fs = sampleRate;
    insert.prepare (fs);
    engine.prepare (fs, fs > 150000.0 ? 4 : fs > 75000.0 ? 2 : 1, kMaxChunk);      // the room itself always runs at 44.1 / 48 kHz
    low.prepare (fs, true);
    high.prepare (fs, false);
    ducker.prepare (fs);
    wood.prepare (2);
    reset();
}

void Reverb::reset() noexcept
{
    insert.reset();
    engine.reset();
    low.reset();
    high.reset();
    ducker.reset();
    wood.reset();
}

void Reverb::process (float* const* x, int n, const ReverbParams& p) noexcept
{
    if (! insert.begin (p.on, p.mix)) return;
    const bool room = p.type == ReverbType::room;
    st::dsp::Reverb::Params r;
    r.type = room ? st::dsp::Reverb::Type::room : p.type == ReverbType::plate ? st::dsp::Reverb::Type::plate : st::dsp::Reverb::Type::hall;
    r.decaySeconds = p.decay;
    r.predelayMs = p.preDelayMs;
    r.size = room ? 0.3f + 0.6f * p.size : p.type == ReverbType::hall ? 0.7f + 0.5f * (p.size - 0.5f) : 0.5f + 0.6f * (p.size - 0.5f);
    r.tone = room ? -0.35f : 0.0f;
    r.width = p.width;
    r.modulation = p.type == ReverbType::plate ? 0.25f : 0.5f;                     // enough that no single tone rings on
    engine.setParams (r);
    const float woodGoal = room ? 3.0f : 0.0f;
    if (insert.justStarted())
    {
        // nothing is left in it: a start with other settings than before must not glide there
        if (r.type != last.type || ! juce::exactlyEqual (r.size, last.size) || ! juce::exactlyEqual (r.predelayMs, last.predelayMs) || ! juce::exactlyEqual (r.decaySeconds, last.decaySeconds)) engine.reset();
        low.reset();
        high.reset();
        ducker.reset();
        wood.reset();
        woodDb = -1.0f;
    }
    last = r;

    float inL[kMaxChunk], inR[kMaxChunk], l[kMaxChunk], q[kMaxChunk];
    insert.send (x, inL, inR, n);
    engine.process (inL, inR, l, q, n);
    if (! juce::exactlyEqual (woodDb, woodGoal))
    {
        woodDb = woodDb < 0.0f ? woodGoal : woodDb + blockCoeff (40.0, fs, n) * (woodGoal - woodDb);
        if (std::abs (woodDb - woodGoal) < 0.01f) woodDb = woodGoal;
        wood.setParameters (BiquadType::peak, fs, 300.0, 0.6, (double) woodDb);
    }
    if (woodDb > 0.0f) { wood.process (l, n, 0); wood.process (q, n, 1); }
    low.process (l, q, n, p.lowCutHz);
    high.process (l, q, n, p.highCutHz);
    for (int i = 0; i < n; ++i) { l[i] *= kReverbLevel; q[i] *= kReverbLevel; }
    ducker.process (peakOf (x, n), l, q, n, p.duck);
    insert.finish (x, l, q, n, (int) ((0.35 + 0.001 * (double) p.preDelayMs) * fs), wet);
}

} // namespace stag
