#include "Harness.h"
#include "Guitar.h"
#include <dsp/DeNoise.h>
#include <dsp/Dynamics.h>
#include <dsp/Color.h>
#include <dsp/Space.h>
#include <map>
#include <thread>

// The effects, measured: what they do to a guitar, to tones and to abuse. Every number here is one the interface shows, the
// notes in docs/SPEC.md promise, or a player would hear.
namespace
{
using namespace stag;
using namespace st::dsp;
using stag::Reverb;                       // not the shell's, which it is made from
using test::check;
using Buf = juce::AudioBuffer<float>;

juce::String num (double v, int places = 2) { return juce::String (v, places); }

//==============================================================================
// Sounds
//==============================================================================
Buf strummed (double fs, double seconds, float noiseDb = -72.0f)
{
    TestGuitar g (11, noiseDb);
    Buf b (2, (int) (fs * seconds));
    g.render (b, fs);
    return b;
}

Buf silence (double fs, double seconds) { Buf b (2, (int) (fs * seconds)); b.clear(); return b; }

Buf tone (double fs, double seconds, double hz, float peakDb)
{
    Buf b (2, (int) (fs * seconds));
    const double a = dbToGain (peakDb);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto v = (float) (a * std::sin (kTwoPi * hz * i / fs));
        b.setSample (0, i, v);
        b.setSample (1, i, v);
    }
    return b;
}

/** A chord that is strummed every `every` seconds and rings out, from damped partials: the same at every sample rate. */
Buf chord (double fs, double seconds, double first, double every, double ring = 1.0)
{
    static constexpr int notes[4][6] { { 40, 47, 52, 56, 59, 64 }, { 45, 45, 52, 57, 61, 64 }, { 38, 45, 50, 57, 62, 66 }, { 43, 47, 50, 55, 59, 67 } };
    Buf b (2, (int) (fs * seconds));
    b.clear();
    int count = 0;
    for (double at = first; at < seconds; at += every, ++count)
        for (int s = 0; s < 6; ++s)
            for (int k = 1; k < 30; ++k)
            {
                const double hz = 440.0 * std::exp2 ((notes[count % 4][s] - 69) / 12.0) * k * std::sqrt (1.0 + 0.00006 * k * k);
                if (hz > 9000.0) break;
                const double t60 = ring * 5.0 / (1.0 + 0.25 * k), level = 0.07 / k * std::abs (std::sin (k * 0.4)), start = at + 0.012 * s;
                // a resonator instead of sin() and exp() per sample
                const double r = std::exp (-6.9078 / (t60 * fs)), w = kTwoPi * hz / fs, phase = 0.7 * k + s;
                const int from = (int) std::ceil (start * fs), to = juce::jmin (b.getNumSamples(), from + (int) (1.4 * t60 * fs));
                const double t0 = from / fs - start;
                std::complex<double> z = std::polar (level, phase + kTwoPi * hz * t0);
                const std::complex<double> turn = std::polar (r, w);
                for (int i = from; i < to; ++i)
                {
                    const double in = juce::jmin (1.0, (i / fs - start) * 1500.0);
                    b.addSample (0, i, (float) (in * z.imag()));
                    z *= turn;
                }
            }
    b.copyFrom (1, 0, b, 0, 0, b.getNumSamples());
    return b;
}

Buf noise (double fs, double seconds, float peakDb, int seed = 7)
{
    juce::Random r (seed);
    Buf b (2, (int) (fs * seconds));
    const float a = dbToGain (peakDb);
    for (int i = 0; i < b.getNumSamples(); ++i) for (int c = 0; c < 2; ++c) b.setSample (c, i, a * (r.nextFloat() * 2.0f - 1.0f));
    return b;
}

void add (Buf& to, const Buf& b, float gain = 1.0f) { for (int c = 0; c < 2; ++c) to.addFrom (c, 0, b, c, 0, juce::jmin (to.getNumSamples(), b.getNumSamples()), gain); }

//==============================================================================
// Measures
//==============================================================================
/** Runs a sound through something, in chunks like the engine does. */
template <class F> Buf through (const Buf& in, F&& effect, int chunk = kMaxChunk)
{
    Buf out;
    out.makeCopyOf (in);
    for (int s = 0; s < in.getNumSamples(); s += chunk)
    {
        const int n = juce::jmin (chunk, in.getNumSamples() - s);
        float* x[2] { out.getWritePointer (0, s), out.getWritePointer (1, s) };
        effect (x, n, s);
    }
    return out;
}

float level (const Buf& b, int c, double from, double to, double fs)
{
    const int a = (int) (from * fs), e = juce::jmin (b.getNumSamples(), (int) (to * fs));
    return e > a ? gainToDb (b.getRMSLevel (c, a, e - a)) : kMinusInfDb;
}

/** How loud it is heard: the level after the weighting of the loudness standard. */
float loudness (const Buf& in, double from, double to, double fs)
{
    Buf b;
    b.makeCopyOf (in);
    Biquad shelf, cut;
    shelf.prepare (2);
    cut.prepare (2);
    shelf.setParameters (BiquadType::highShelf, fs, 1500.0, 0.7071, 4.0);
    cut.setParameters (BiquadType::highPass, fs, 38.0, 0.5);
    shelf.process (b, b.getNumSamples());
    cut.process (b, b.getNumSamples());
    return powerToDb (0.5f * (juce::square (dbToGain (level (b, 0, from, to, fs))) + juce::square (dbToGain (level (b, 1, from, to, fs)))));
}

Buf banded (const Buf& in, double fs, double low, double high)
{
    Buf b;
    b.makeCopyOf (in);
    for (int k = 0; k < 2; ++k)
    {
        Biquad l, h;
        l.prepare (2);
        h.prepare (2);
        if (low > 0.0)         { l.setParameters (BiquadType::highPass, fs, low, k == 0 ? 0.541 : 1.307); l.process (b, b.getNumSamples()); }
        if (high < 0.45 * fs)  { h.setParameters (BiquadType::lowPass, fs, high, k == 0 ? 0.541 : 1.307); h.process (b, b.getNumSamples()); }
    }
    return b;
}

bool same (const Buf& a, const Buf& b, int from, int to, int delay = 0)
{
    for (int c = 0; c < 2; ++c) for (int i = juce::jmax (from, delay); i < to; ++i) if (! juce::exactlyEqual (a.getSample (c, i), b.getSample (c, i - delay))) return false;
    return true;
}

float difference (const Buf& a, const Buf& b, int from, int to, int delay = 0)
{
    float most = 0.0f;
    for (int c = 0; c < 2; ++c) for (int i = juce::jmax (from, delay); i < to; ++i) most = juce::jmax (most, std::abs (a.getSample (c, i) - b.getSample (c, i - delay)));
    return most;
}

/** Largest step from one sample to the next. */
float step (const Buf& b, double from, double fs)
{
    float most = 0.0f;
    for (int c = 0; c < 2; ++c) for (int i = juce::jmax (1, (int) (from * fs)); i < b.getNumSamples(); ++i) most = juce::jmax (most, std::abs (b.getSample (c, i) - b.getSample (c, i - 1)));
    return most;
}

/** Level (peak) of one frequency. */
double partial (const Buf& b, int from, int n, double hz, double fs)
{
    std::complex<double> sum = 0.0, z = 1.0;
    const std::complex<double> turn = std::polar (1.0, -kTwoPi * hz / fs);
    for (int i = 0; i < n; ++i) { sum += z * (double) b.getSample (0, from + i) * (0.5 - 0.5 * std::cos (kTwoPi * i / n)); z *= turn; }
    return 4.0 * std::abs (sum) / n;
}

/** Third-octave levels, 63 Hz .. 12.5 kHz. */
std::vector<double> thirds (const std::vector<float>& x, double fs)
{
    const int order = 13, size = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<double> power ((size_t) size / 2, 0.0);
    std::vector<float> b ((size_t) size * 2);
    for (size_t s = 0; s + (size_t) size <= x.size(); s += (size_t) size / 2)
    {
        std::fill (b.begin(), b.end(), 0.0f);
        for (int i = 0; i < size; ++i) b[(size_t) i] = x[s + (size_t) i] * (float) (0.5 - 0.5 * std::cos (kTwoPi * i / size));
        fft.performFrequencyOnlyForwardTransform (b.data());
        for (size_t i = 0; i < power.size(); ++i) power[i] += (double) b[i] * b[i];
    }
    std::vector<double> out;
    for (int k = -12; k <= 11; ++k)
    {
        const double hz = 1000.0 * std::exp2 (k / 3.0);
        double e = 1.0e-20;
        for (int i = (int) std::ceil (hz * std::exp2 (-1.0 / 6.0) * size / fs); i <= (int) (hz * std::exp2 (1.0 / 6.0) * size / fs) && i < size / 2; ++i) e += power[(size_t) i];
        out.push_back (10.0 * std::log10 (e));
    }
    return out;
}

const char* compNames[] { "smooth", "punch", "multi" };
const char* satNames[]  { "tape", "tube", "edge" };
const char* wideNames[] { "natural", "doubled" };
const char* echoNames[] { "clean", "analog", "tape" };
const char* roomNames[] { "room", "plate", "hall" };
constexpr double fs = 48000.0;

//==============================================================================
// Off, or on with nothing to do: the input, bit for bit
//==============================================================================
/** Plays with it off, on and off again. `wait`: seconds until it must be gone. */
template <class Fx, class P> void offIsExact (const char* name, P working, double wait, std::function<void (P&)> nothing, int delay = 0)
{
    auto in = chord (fs, 1.0 + wait, 0.05, 0.4);
    for (bool byAmount : { false, true })
    {
        Fx fx;
        fx.prepare (fs);
        P off = working;
        if (byAmount) nothing (off); else off.on = false;
        const int on = (int) (0.3 * fs), back = (int) (0.8 * fs), gone = (int) ((0.8 + wait) * fs), end = in.getNumSamples();
        auto out = through (in, [&] (float** x, int n, int s) { fx.process (x, n, s >= on && s < back ? working : off); });
        const juce::String how = juce::String (name) + (byAmount ? ", nothing to do" : ", off");
        check (same (out, in, 0, on - kMaxChunk, delay), how + ": exact before it was used");
        check (difference (out, in, on, back, delay) > 0.001f, how + ": does something when on");
        check (same (out, in, gone, end, delay), how + ": exact again after it");
    }
}

test::Suite sOff ("fx: off is bit-exact", []
{
    { DeNoiseParams p;  p.amount = 1.0f; p.thresholdDb = -20.0f;                          offIsExact<DeNoise,  DeNoiseParams>  ("denoise", p, 0.1, [] (auto& q) { q.amount = 0.0f; }); }
    for (int t = 0; t < 3; ++t) { CompressParams p; p.type = (CompType) t; p.amount = 0.6f; offIsExact<Compress, CompressParams> (compNames[t], p, 0.1, [] (auto& q) { q.amount = 0.0f; }); }
    Saturate s;
    s.prepare (fs);
    for (int t = 0; t < 3; ++t) { SaturateParams p; p.type = (SatType) t; p.drive = 0.8f;   offIsExact<Saturate, SaturateParams> (satNames[t], p, 0.2, [] (auto& q) { q.drive = 0.0f; }, s.latencySamples()); }
    for (int t = 0; t < 2; ++t) { WidenParams p; p.type = (WidenType) t; p.width = 1.0f;    offIsExact<Widen,    WidenParams>    (wideNames[t], p, 0.2, [] (auto& q) { q.width = 0.0f; }); }
    { ChorusParams p; p.on = true; p.mix = 0.5f;                                            offIsExact<Chorus,   ChorusParams>   ("chorus", p, 0.4, [] (auto& q) { q.mix = 0.0f; }); }
    for (int t = 0; t < 3; ++t) { DelayParams p; p.on = true; p.type = (DelayType) t; p.mix = 0.5f; p.seconds = 0.12f;  offIsExact<Delay, DelayParams> (echoNames[t], p, 1.8, [] (auto& q) { q.mix = 0.0f; }); }
    for (int t = 0; t < 3; ++t) { ReverbParams p; p.on = true; p.type = (ReverbType) t; p.mix = 0.5f; p.decay = 0.4f;   offIsExact<Reverb, ReverbParams> (roomNames[t], p, 2.0, [] (auto& q) { q.mix = 0.0f; }); }
});

test::Suite sLatency ("fx: latency never changes", []
{
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        Saturate s;
        s.prepare (rate);
        Limiter l;
        l.prepare (rate);
        const int late = s.latencySamples(), later = l.latencySamples();
        std::cout << "  " << (int) rate << " Hz: Saturate " << late << ", Limiter " << later << " samples" << std::endl;
        // where a soft click comes out
        auto in = silence (rate, 0.5);
        for (int c = 0; c < 2; ++c) in.setSample (c, 5000, 0.25f);
        const auto place = [] (const Buf& b) { int at = 0; for (int i = 0; i < b.getNumSamples(); ++i) if (std::abs (b.getSample (0, i)) > std::abs (b.getSample (0, at))) at = i; return at - 5000; };
        for (float drive : { 0.0f, 0.4f, 1.0f }) for (bool on : { true, false })
        {
            SaturateParams p;
            p.on = on;
            p.drive = drive;
            p.type = SatType::edge;
            Saturate a;
            a.prepare (rate);
            const int at = place (through (in, [&] (float** x, int n, int) { a.process (x, n, p); }));
            check (at == late, "saturate, " + num (rate, 0) + " Hz, drive " + num (drive) + (on ? "" : ", off") + ": " + juce::String (at) + " samples late instead of " + juce::String (late));
        }
        for (float ceiling : { 0.0f, -12.0f }) for (bool on : { true, false })
        {
            Limiter a;
            a.prepare (rate);
            const int at = place (through (in, [&] (float** x, int n, int) { a.process (x, n, on, ceiling); }));
            check (at == later, "limiter, " + num (rate, 0) + " Hz: " + juce::String (at) + " samples late instead of " + juce::String (later));
        }
        check (s.latencySamples() == late && l.latencySamples() == later, "the number itself stays");
    }
});

//==============================================================================
// Compress
//==============================================================================
test::Suite sStatics ("fx: compressor curve is the sound", []
{
    float worst = 0.0f;
    for (int t = 0; t < 3; ++t) for (float amount : { 0.2f, 0.5f, 0.9f }) for (float db = -54.0f; db <= 0.0f; db += 9.0f)
    {
        CompressParams p;
        p.type = (CompType) t;
        p.amount = amount;
        p.outputDb = 1.5f;
        Compress c;
        c.prepare (fs);
        auto in = tone (fs, 3.2, 800.0, db);
        auto out = through (in, [&] (float** x, int n, int) { c.process (x, n, p); });
        const float got = level (out, 0, 2.7, 3.2, fs) - level (in, 0, 2.7, 3.2, fs), shown = Compress::staticGainDb (p, db) + Compress::makeUpDb (p) + p.outputDb;
        worst = juce::jmax (worst, std::abs (got - shown));
        // Multi draws its middle band: the other two let a little through, which counts once the middle is turned far down
        check (std::abs (got - shown) < (t == 2 ? 1.3f : 0.3f), juce::String (compNames[t]) + " at " + num (amount) + ", " + num (db, 0) + " dB: " + num (got) + " dB, shown " + num (shown));
        if (t != 2) check (std::abs (c.reductionDb - Compress::staticGainDb (p, db)) < 0.5f, juce::String (compNames[t]) + " at " + num (amount) + ": reduction " + num (c.reductionDb) + " dB");
        check (c.reductionDb <= 0.0f, "reduction is never a boost");
    }
    std::cout << "  processed tone against the drawn curve: within " << num (worst) << " dB" << std::endl;
    // 4:1 means 4:1
    CompressParams p;
    p.type = CompType::punch;
    p.amount = 0.7f;
    const float slope = 1.0f + (Compress::staticGainDb (p, -2.0f) - Compress::staticGainDb (p, -10.0f)) / 8.0f;
    check (std::abs (slope - 0.25f) < 0.001f, "punch holds 4 to 1: " + num (1.0 / slope));
});

test::Suite sTimes ("fx: compressor times are the sound", []
{
    float worstIn = 0.0f, worstOut = 0.0f;
    for (int t = 0; t < 3; ++t) for (int style = 0; style < 3; ++style) for (float knob : { 0.25f, 0.5f, 0.75f })
    {
        CompressParams p;
        p.type = (CompType) t;
        p.amount = 0.6f;
        p.attack = p.release = knob;
        p.style = (GuitarStyle) style;
        Compress c;
        c.prepare (fs);
        const double loud = 0.5, quiet = 10.5, end = 16.0;
        auto in = tone (fs, end, 2000.0, -12.0f);
        in.applyGain (0, (int) (loud * fs), 0.06f);
        in.applyGain ((int) (quiet * fs), in.getNumSamples() - (int) (quiet * fs), 0.06f);
        std::vector<float> gr;
        through (in, [&] (float** x, int n, int) { c.process (x, n, p); gr.push_back (t == 2 ? c.bandGainDb (1) : c.reductionDb.load()); }, 8);
        const auto at = [&] (double s) { return gr[(size_t) juce::jmin ((double) gr.size() - 1.0, s * fs / 8.0)]; };
        const auto time = [&] (double from, float a, float b)
        {
            const float goal = a + 0.632f * (b - a);
            for (size_t i = (size_t) (from * fs / 8.0); i < gr.size(); ++i) if ((b > a) == (gr[i] >= goal)) return (float) (((double) i * 8.0 / fs - from) * 1000.0);
            return -1.0f;
        };
        const float attack = time (loud, at (loud - 0.01), at (quiet - 0.01)), release = time (quiet, at (quiet - 0.01), at (end - 0.01));
        const float offIn = std::abs (attack - Compress::attackMs (p)) / juce::jmax (2.0f, Compress::attackMs (p)), offOut = std::abs (release - Compress::releaseMs (p)) / Compress::releaseMs (p);
        worstIn = juce::jmax (worstIn, offIn);
        worstOut = juce::jmax (worstOut, offOut);
        const auto name = juce::String (compNames[t]) + ", style " + juce::String (style) + ", knobs " + num (knob);
        check (offIn < 0.25f,  name + ": attack " + num (attack) + " ms, shown " + num (Compress::attackMs (p)));
        check (offOut < 0.25f, name + ": release " + num (release, 0) + " ms, shown " + num (Compress::releaseMs (p), 0));
    }
    std::cout << "  attack within " << num (100.0f * worstIn, 0) << " %, release within " << num (100.0f * worstOut, 0) << " % of what is shown" << std::endl;
    CompressParams strum, fingers, pick;
    strum.style = GuitarStyle::strum;
    fingers.style = GuitarStyle::fingers;
    pick.style = GuitarStyle::pick;
    check (Compress::attackMs (strum) > Compress::attackMs (fingers) && Compress::attackMs (fingers) > Compress::attackMs (pick), "strumming gets the slowest attack, a pick the fastest");
});

test::Suite sMakeUp ("fx: compressor keeps the level", []
{
    const auto in = strummed (fs, 8.0);
    for (int t = 0; t < 3; ++t) for (float amount : { 0.25f, 0.5f, 0.75f, 1.0f })
    {
        CompressParams p;
        p.type = (CompType) t;
        p.amount = amount;
        Compress c;
        c.prepare (fs);
        double sum = 0.0;
        int count = 0;
        const auto out = through (in, [&] (float** x, int n, int s) { c.process (x, n, p); if (s > fs) { sum += c.reductionDb; ++count; } });
        const float change = loudness (out, 1.0, 8.0, fs) - loudness (in, 1.0, 8.0, fs);
        std::cout << "  " << compNames[t] << " " << num (amount) << ": " << num (sum / count, 1) << " dB on average, loudness " << num (change) << " dB" << std::endl;
        check (std::abs (change) < 1.5f, juce::String (compNames[t]) + " at " + num (amount) + " changes the loudness by " + num (change) + " dB");
        check (c.history.getWritten() > 1900, "history runs");
        const auto f = c.history.read (c.history.getWritten() - 10);
        check (f.inDb > -60.0f && f.outDb > -60.0f && f.grDb <= 0.0f && f.grDb > -40.0f, "history makes sense");
    }
});

//==============================================================================
// Limiter
//==============================================================================
test::Suite sLimiter ("fx: limiter", []
{
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (float ceiling : { 0.0f, -1.0f, -12.0f }) for (int kind = 0; kind < 3; ++kind)
    {
        auto in = kind == 0 ? strummed (rate, 1.5) : kind == 1 ? noise (rate, 0.6, 6.0f) : tone (rate, 0.6, 0.2495 * rate, 9.0f);
        if (kind == 0)
        {
            in.applyGain (6.0f);
            // what a microphone or pickup hands on: nothing far above the hearing
            in = banded (in, rate, 0.0, 20000.0);
        }
        Limiter l;
        l.prepare (rate);
        float most = 0.0f;
        const auto out = through (in, [&] (float** x, int n, int) { l.process (x, n, true, ceiling); most = juce::jmin (most, l.reductionDb.load()); });
        const float peak = gainToDb (out.getMagnitude (0, out.getNumSamples()));
        check (peak <= ceiling + 0.0001f, "ceiling " + num (ceiling, 0) + " dB, " + num (rate, 0) + " Hz: " + num (peak, 4) + " dB");
        check (most < -3.0f, "reduction is shown");
        if (kind != 0) continue;
        // between the samples: the sound's own highs (above the hearing at high rates) aside
        juce::dsp::Oversampling<float> up (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
        up.initProcessing ((size_t) out.getNumSamples());
        juce::dsp::AudioBlock<const float> block (out);
        const auto high = up.processSamplesUp (block);
        float between = 0.0f;
        for (size_t i = 0; i < high.getNumSamples(); ++i) between = juce::jmax (between, std::abs (high.getSample (0, (int) i)));
        if (juce::exactlyEqual (ceiling, -1.0f)) std::cout << "  " << (int) rate << " Hz, ceiling -1 dB: peak " << num (peak) << ", true peak " << num (gainToDb (between)) << " dB" << std::endl;
        check (gainToDb (between) < ceiling + 0.15f, "true peak " + num (gainToDb (between)) + " dB at " + num (rate, 0) + " Hz");
    }
    // below the ceiling: untouched
    const auto in = strummed (fs, 2.0);
    for (float ceiling : { 0.0f, -6.0f })
    {
        Limiter l;
        l.prepare (fs);
        check (same (through (in, [&] (float** x, int n, int) { l.process (x, n, true, ceiling); }), in, l.latencySamples(), in.getNumSamples(), l.latencySamples()), "transparent below the ceiling");
        check (juce::exactlyEqual (l.reductionDb.load(), 0.0f), "no reduction shown");
    }
    // switched while it works, a moving ceiling
    auto hot = tone (fs, 2.0, 110.0, 6.0f);
    Limiter l;
    l.prepare (fs);
    const auto out = through (hot, [&] (float** x, int n, int s) { l.process (x, n, (s / 4800) % 2 == 0, (s / 7200) % 2 == 0 ? 0.0f : -12.0f); });
    check (step (out, 0.1, fs) < 1.3f * step (hot, 0.1, fs), "switching does not click");
});

//==============================================================================
// Saturate
//==============================================================================
test::Suite sSaturate ("fx: saturation", []
{
    const auto guitar = strummed (fs, 5.0);
    const float before = loudness (guitar, 0.5, 5.0, fs);
    Saturate dummy;
    dummy.prepare (fs);
    const int late = dummy.latencySamples();
    for (int t = 0; t < 3; ++t)
    {
        const auto type = (SatType) t;
        double lastDirt = 0.0;
        juce::String line;
        for (float drive : { 0.02f, 0.1f, 0.2f, 0.35f, 0.5f, 0.75f, 1.0f })
        {
            SaturateParams p;
            p.type = type;
            p.drive = drive;
            const auto name = juce::String (satNames[t]) + " at " + num (drive);
            Saturate a;
            a.prepare (fs);
            const auto out = through (guitar, [&] (float** x, int n, int) { a.process (x, n, p); });
            const float change = loudness (out, 0.5, 5.0, fs) - before;
            check (std::abs (change) < 1.0f, name + " changes the loudness by " + num (change) + " dB");

            // a tone: harmonics, and the drawn curve
            const auto in = tone (fs, 1.0, 200.0, -12.0f);
            Saturate b;
            b.prepare (fs);
            const auto wave = through (in, [&] (float** x, int n, int) { b.process (x, n, p); });
            const double first = partial (wave, 24000, 14400, 200.0, fs);
            double power = 0.0;
            for (int k = 2; k < 10; ++k) power += juce::square (partial (wave, 24000, 14400, 200.0 * k, fs));
            const double dirt = 100.0 * std::sqrt (power) / first;
            double mean = 0.0, off = 0.0;
            for (int i = 24000; i < 38400; ++i) mean += (wave.getSample (0, i) - Saturate::shape (type, drive, in.getSample (0, i - late))) / 14400.0;
            for (int i = 24000; i < 38400; ++i) off = juce::jmax (off, std::abs (wave.getSample (0, i) - Saturate::shape (type, drive, in.getSample (0, i - late)) - mean));
            // tape's own tone; tube without its DC, and with a resting point that moves while it is driven
            check (off < (type == SatType::tube ? 0.17 : 0.12) * 0.2512, name + ": sound and drawn curve differ by " + num (off, 4));
            check (dirt >= lastDirt - 0.01, name + ": more drive is more saturation (" + num (dirt) + " %)");
            lastDirt = dirt;
            line << num (100.0f * drive, 0) << "%: " << num (dirt, 1) << " % / " << num (change, 2) << " dB   ";
        }
        std::cout << "  " << satNames[t] << " harmonics of a -12 dB tone / loudness of the guitar: " << line << std::endl;
        check (lastDirt > 15.0, "full drive is saturation");
        check (juce::exactlyEqual (Saturate::shape (type, 0.0f, 0.37f), 0.37f), "drive 0 is drawn as a straight line");

        // what folds back
        SaturateParams p;
        p.type = type;
        p.drive = 0.6f;
        Saturate a;
        a.prepare (fs);
        const auto high = through (tone (fs, 0.6, 5017.0, -9.0f), [&] (float** x, int n, int) { a.process (x, n, p); });
        const double first = partial (high, 9600, 14400, 5017.0, fs);
        double alias = 0.0;
        for (int k = 5; k < 60; ++k)
        {
            double hz = std::fmod (5017.0 * k, fs);
            if (hz > 0.5 * fs) hz = fs - hz;
            if (hz < 16000.0 && std::abs (std::remainder (hz, 5017.0)) > 60.0) alias = juce::jmax (alias, partial (high, 9600, 14400, hz, fs));
        }
        check (gainToDb ((float) (alias / first)) < -50.0f, juce::String (satNames[t]) + ": aliases at " + num (gainToDb ((float) (alias / first)), 0) + " dB");
    }
    // the low cut keeps the bass clean
    SaturateParams p;
    p.type = SatType::edge;
    p.drive = 1.0f;
    const auto dirtOf = [&] (float cut) { p.lowCutHz = cut; Saturate a; a.prepare (fs); const auto w = through (tone (fs, 0.6, 80.0, -12.0f), [&] (float** x, int n, int) { a.process (x, n, p); }); return partial (w, 9600, 14400, 240.0, fs) / partial (w, 9600, 14400, 80.0, fs); };
    const double all = dirtOf (20.0f), kept = dirtOf (600.0f);
    check (kept < 0.25 * all, "low cut: the bass stays clean (" + num (100.0 * kept) + " % instead of " + num (100.0 * all) + " %)");
});

//==============================================================================
// Widen
//==============================================================================
test::Suite sWiden ("fx: widening", []
{
    const auto in = strummed (fs, 8.0);
    const int from = 24000, to = in.getNumSamples();
    for (int t = 0; t < 2; ++t) for (float ms : { 4.0f, 14.0f, 40.0f })
    {
        WidenParams p;
        p.type = (WidenType) t;
        p.width = 1.0f;
        p.timeMs = ms;
        Widen w;
        w.prepare (fs);
        const auto out = through (in, [&] (float** x, int n, int) { w.process (x, n, p); });
        double lr = 0.0, ll = 0.0, rr = 0.0;
        float sumOff = 0.0f;
        std::vector<float> sum, was, side;
        for (int i = from; i < to; ++i)
        {
            const float l = out.getSample (0, i), r = out.getSample (1, i);
            lr += l * r;
            ll += l * l;
            rr += r * r;
            sumOff = juce::jmax (sumOff, std::abs (l + r - 2.0f * in.getSample (0, i)));
            sum.push_back (l + r);
            side.push_back (l - r);
            was.push_back (2.0f * in.getSample (0, i));
        }
        const double alike = lr / std::sqrt (ll * rr), balance = 10.0 * std::log10 (ll / rr);
        const auto a = thirds (sum, fs), b = thirds (was, fs), c = thirds (side, fs);
        double lost = 0.0;
        for (size_t k = 0; k < a.size(); ++k) lost = juce::jmin (lost, a[k] - b[k]);
        const double lows = juce::jmax (c[0] - b[0], c[1] - b[1]);              // 63 and 80 Hz, mono below 150
        const auto name = juce::String (wideNames[t]) + ", " + num (ms, 0) + " ms";
        std::cout << "  " << name << ": correlation " << num (alike) << ", sides " << num (balance) << " dB apart, mono sum at worst " << num (lost) << " dB, side at 63-80 Hz " << num (lows, 0) << " dB" << std::endl;
        check (alike > 0.05 && alike < 0.6, name + ": a clear image, " + num (alike));
        check (std::abs (balance) < 0.5, name + ": lopsided by " + num (balance) + " dB");
        check (lows < -20.0, name + ": lows stay in the middle, " + num (lows, 0) + " dB");
        if (t == 0) check (sumOff < 1.0e-6f, name + ": mono stays what it was, " + juce::String (sumOff));
        check (lost > -3.0, name + ": mono loses " + num (lost) + " dB");
        check (w.mid.read() > 0.01f && w.side.read() > 0.01f, "the picture gets its levels");
    }
    // something that is stereo already keeps its image and gets wider
    Buf stereo;
    stereo.makeCopyOf (in);
    for (int i = 0; i < to; ++i) { const float m = in.getSample (0, i), s = 0.3f * in.getSample (0, juce::jmax (0, i - 333)); stereo.setSample (0, i, 0.9f * m + s); stereo.setSample (1, i, 0.7f * m - s); }
    const auto sideOf = [&] (const Buf& b) { double s = 0.0, m = 0.0; for (int i = from; i < to; ++i) { s += juce::square (b.getSample (0, i) - b.getSample (1, i)); m += juce::square (b.getSample (0, i) + b.getSample (1, i)); } return 10.0 * std::log10 (s / m); };
    double last = sideOf (stereo);
    const double leanBefore = level (stereo, 0, 1, 8, fs) - level (stereo, 1, 1, 8, fs);
    for (float width : { 0.25f, 0.5f, 1.0f })
    {
        WidenParams p;
        p.width = width;
        Widen w;
        w.prepare (fs);
        const auto out = through (stereo, [&] (float** x, int n, int) { w.process (x, n, p); });
        const double now = sideOf (out), lean = level (out, 0, 1, 8, fs) - level (out, 1, 1, 8, fs);
        check (now > last + 0.3, "wider and wider: " + num (last) + " -> " + num (now) + " dB");
        check (lean > 0.0 && lean < leanBefore + 0.5, "what was on the left stays there: " + num (leanBefore) + " -> " + num (lean) + " dB");
        last = now;
    }
});

//==============================================================================
// DeNoise
//==============================================================================
/** A pickup's hiss, hum with its harmonics, or the rumble and air of a room. Peaks around `peakDb`. */
Buf disturbance (int kind, double seconds, float peakDb)
{
    auto b = noise (fs, seconds, peakDb, 21 + kind);
    if (kind == 0) return b;
    float low[2] {};
    const float a = dbToGain (peakDb);
    for (int i = 0; i < b.getNumSamples(); ++i) for (int c = 0; c < 2; ++c)
    {
        const float w = b.getSample (c, i);
        double v = 0.0;
        if (kind == 1) { v = 0.2 * w; for (int h = 1; h < 8; ++h) v += 0.35 * a * std::sin (kTwoPi * 60.0 * h * i / fs + h) / h; }
        else           { low[c] += 0.05f * (w - low[c]); v = 3.0 * low[c] + 0.1 * w; }
        b.setSample (c, i, (float) v);
    }
    return b;
}

test::Suite sNoise ("fx: denoise", []
{
    const char* kinds[] { "hiss", "hum and buzz", "a room" };
    const auto clean = chord (fs, 9.0, 2.0, 100.0, 1.5);
    for (int kind = 0; kind < 3; ++kind)
    {
        const auto dirt = disturbance (kind, 9.0, -62.0f);
        Buf in;
        in.makeCopyOf (clean);
        add (in, dirt);
        float last = 0.0f;
        for (float amount : { 0.3f, 0.6f, 1.0f })
        {
            DeNoiseParams p;
            p.amount = amount;
            p.thresholdDb = -50.0f;
            DeNoise d;
            d.prepare (fs);
            const auto out = through (in, [&] (float** x, int n, int) { d.process (x, n, p); });
            const float quieter = level (out, 0, 1.0, 1.95, fs) - level (in, 0, 1.0, 1.95, fs);
            check (quieter < last - 3.0f, juce::String (kinds[kind]) + " at " + num (amount) + ": " + num (quieter) + " dB");
            last = quieter;
            if (amount < 1.0f) continue;
            // the chord: how far it rings before anything is taken from it
            double lost = 0.0, until = 0.0;
            for (double t = 2.0; t < 8.8; t += 0.1)
            {
                const double margin = level (clean, 0, t, t + 0.1, fs) - level (dirt, 0, t, t + 0.1, fs);
                const double taken = level (in, 0, t, t + 0.1, fs) - level (out, 0, t, t + 0.1, fs);
                if (margin > 6.0) { lost = juce::jmax (lost, taken); until = t; }
            }
            std::cout << "  " << kinds[kind] << ": " << num (quieter, 1) << " dB between the notes; a chord loses at most " << num (lost) << " dB while it is 6 dB above the noise (" << num (until - 2.0, 1) << " s), learned " << num (d.noiseFloorDb(), 1) << " dB" << std::endl;
            check (quieter < -20.0f, juce::String (kinds[kind]) + " is taken away");
            check (lost < 3.0, juce::String (kinds[kind]) + ": the chord rings out (" + num (lost) + " dB)");
            check (std::abs (level (out, 0, 2.0, 2.1, fs) - level (in, 0, 2.0, 2.1, fs)) < 0.1f, "the attack is untouched");
            check (d.noiseFloorDb() > -75.0f && d.noiseFloorDb() < -55.0f, "the noise is known");
            check (d.responseDb (8000.0f) < -20.0f, "the display shows it closed at the end");
        }
    }
    // listening plays exactly what is missing
    Buf in;
    in.makeCopyOf (clean);
    add (in, disturbance (0, 9.0, -60.0f));
    DeNoiseParams p;
    p.amount = 0.8f;
    p.thresholdDb = -48.0f;
    DeNoise a, b;
    a.prepare (fs);
    b.prepare (fs);
    auto out = through (in, [&] (float** x, int n, int) { a.process (x, n, p); });
    p.listen = true;
    add (out, through (in, [&] (float** x, int n, int) { b.process (x, n, p); }));
    check (difference (out, in, 4800, in.getNumSamples()) < 1.0e-5f, "output + listen = input");
    check (a.history.getWritten() > 2000, "history runs");
    const auto f = a.history.read (300);
    check (f.inDb < -50.0f && f.outDb < f.inDb - 10.0f && f.grDb < -10.0f, "history shows what was taken: " + num (f.grDb));

    // the learned noise as text
    const auto text = a.getProfile();
    check (text.isNotEmpty(), "learned");
    DeNoise c;
    c.prepare (fs);
    check (c.getProfile().isEmpty() && c.noiseFloorDb() < -119.0f, "nothing known at first");
    c.setProfile (text);
    check (c.getProfile() == text && std::abs (c.noiseFloorDb() - a.noiseFloorDb()) < 0.06f, "known before the first sound: " + c.getProfile());
    through (silence (fs, 0.1), [&] (float** x, int n, int) { c.process (x, n, p); });
    check (c.getProfile() == text, "and after it");
    c.setProfile ("nonsense|1 2 3");
    check (c.getProfile().isEmpty(), "nonsense is no profile");
    c.setProfile ({});
    check (c.getProfile().isEmpty(), "empty clears it");
    // ... while it plays
    std::atomic<bool> stop { false };
    std::thread other ([&] { while (! stop) { c.setProfile (text); juce::ignoreUnused (c.getProfile(), c.noiseFloorDb(), c.responseDb (3000.0f)); c.setProfile ({}); } });
    through (in, [&] (float** x, int n, int) { c.process (x, n, p); });
    stop = true;
    other.join();
    c.setProfile (text);
    check (c.getProfile() == text, "the last one counts");
});

//==============================================================================
// Chorus, Delay, Reverb
//==============================================================================
test::Suite sMix ("fx: mix law and cuts of the space effects", []
{
    // a tone that stops, so the dry part can be told from the effect: here only the dry part, with the effect's band cut away
    const auto low = tone (fs, 1.2, 60.0, -12.0f);
    const auto dryPart = [&] (auto fx, auto p) { fx->prepare (fs); p.on = true; const auto out = through (low, [&] (float** x, int n, int) { fx->process (x, n, p); }); return (double) level (out, 0, 0.6, 1.2, fs) - level (low, 0, 0.6, 1.2, fs); };
    for (float mix : { 0.1f, 0.5f, 0.75f, 1.0f })
    {
        const double want = mix <= 0.5f ? 0.0 : gainToDb (2.0f - 2.0f * mix);
        ChorusParams c;
        DelayParams d;
        ReverbParams r;
        c.mix = d.mix = r.mix = mix;
        c.lowCutHz = d.lowCutHz = r.lowCutHz = 2000.0f;
        c.highCutHz = d.highCutHz = r.highCutHz = 20000.0f;
        for (double got : { dryPart (std::make_unique<Chorus>(), c), dryPart (std::make_unique<Delay>(), d), dryPart (std::make_unique<Reverb>(), r) })
            check (mix < 1.0f ? std::abs (got - want) < 0.15 : got < -45.0, "dry part at " + num (100.0f * mix, 0) + " %: " + num (got) + " dB");
    }
    // how loud the effect is, and that it comes in up to 50 %
    const auto guitar = strummed (fs, 5.0);
    const float dry = loudness (guitar, 1.0, 5.0, fs);
    const auto wet = [&] (auto fx, auto p) { fx->prepare (fs); p.on = true; p.mix = 1.0f; const auto out = through (guitar, [&] (float** x, int n, int) { fx->process (x, n, p); }); return loudness (out, 1.0, 5.0, fs) - dry; };
    std::cout << "  effect alone against the dry guitar: chorus " << num (wet (std::make_unique<Chorus>(), ChorusParams())) << " dB";
    DelayParams one;
    one.feedback = 0.0f;
    std::cout << ", one repeat " << num (wet (std::make_unique<Delay>(), one)) << " dB";
    for (int t = 0; t < 3; ++t)
    {
        ReverbParams p;
        p.type = (ReverbType) t;
        const float got = wet (std::make_unique<Reverb>(), p);
        std::cout << ", " << roomNames[t] << " " << num (got) << " dB";
        check (std::abs (got) < 2.5f, juce::String (roomNames[t]) + " is as loud as the guitar at 100 %: " + num (got) + " dB");
    }
    std::cout << std::endl;

    // low and high cut
    const auto hiss = noise (fs, 2.0, -12.0f);
    const auto edges = [&] (auto fx, auto p, const char* name)
    {
        fx->prepare (fs);
        p.on = true;
        p.mix = 1.0f;
        p.lowCutHz = 500.0f;
        p.highCutHz = 4000.0f;
        const auto out = through (hiss, [&] (float** x, int n, int) { fx->process (x, n, p); });
        const auto at = [&] (double a, double b) { return level (banded (out, fs, a, b), 0, 1.0, 2.0, fs) - level (banded (hiss, fs, a, b), 0, 1.0, 2.0, fs); };
        const float mid = at (900.0, 1800.0);
        check (at (60.0, 125.0) < mid - 18.0f && at (12000.0, 18000.0) < mid - 15.0f, juce::String (name) + " stays between its cuts: " + num (at (60.0, 125.0)) + " / " + num (mid) + " / " + num (at (12000.0, 18000.0)));
    };
    edges (std::make_unique<Chorus>(), ChorusParams(), "chorus");
    edges (std::make_unique<Delay>(), DelayParams(), "delay");
    edges (std::make_unique<Reverb>(), ReverbParams(), "reverb");
});

test::Suite sChorus ("fx: chorus", []
{
    ChorusParams p;
    p.on = true;
    p.mix = 1.0f;
    p.lowCutHz = 20.0f;
    p.depth = 1.0f;
    p.width = 1.0f;
    // the pitch moves, but stays in tune at every speed
    for (float rate : { 0.1f, 0.6f, 3.0f, 8.0f })
    {
        p.rateHz = rate;
        Chorus c;
        c.prepare (fs);
        const auto out = through (tone (fs, 3.0, 440.0, -12.0f), [&] (float** x, int n, int) { c.process (x, n, p); });
        double inside = 0.0, everything = 0.0;
        for (double hz = 400.0; hz <= 480.0; hz += 0.5) { const double v = juce::square (partial (out, 24000, 96000, hz, fs)); everything += v; if (std::abs (hz - 440.0) <= 24.0) inside += v; }
        check (inside > 0.97 * everything, "in tune at " + num (rate, 1) + " Hz");
        check (c.phase >= 0.0f && c.phase < 1.0f && c.wet.read() > 0.05f, "the picture gets its values");
    }
    // width: mono at 0, wide at 1, both sides alike
    p.rateHz = 0.6f;
    const auto in = strummed (fs, 5.0);
    for (float width : { 0.0f, 1.0f })
    {
        p.width = width;
        Chorus c;
        c.prepare (fs);
        const auto out = through (in, [&] (float** x, int n, int) { c.process (x, n, p); });
        double lr = 0.0, ll = 0.0, rr = 0.0;
        for (int i = 24000; i < in.getNumSamples(); ++i) { const double l = out.getSample (0, i), r = out.getSample (1, i); lr += l * r; ll += l * l; rr += r * r; }
        const double alike = lr / std::sqrt (ll * rr);
        check (width > 0.0f ? alike < 0.9 : alike > 0.99999, "width " + num (width, 0) + ": correlation " + num (alike, 3));
        check (std::abs (10.0 * std::log10 (ll / rr)) < 0.5, "sides equally loud");
    }
});

test::Suite sDelay ("fx: delay", []
{
    // a short burst, then its repeats
    auto in = tone (fs, 2.6, 500.0, -12.0f);
    in.clear (2400, in.getNumSamples() - 2400);
    for (int t = 0; t < 3; ++t) for (float seconds : { 0.2f, 0.4f })
    {
        DelayParams p;
        p.on = true;
        p.type = (DelayType) t;
        p.mix = 0.5f;
        p.mod = 0.0f;
        p.width = 0.0f;
        p.seconds = seconds;
        p.feedback = 0.5f;
        p.lowCutHz = 20.0f;
        p.highCutHz = 20000.0f;
        Delay d;
        d.prepare (fs);
        through (silence (fs, 0.1), [&] (float** x, int n, int) { d.process (x, n, p); });          // past the fade of its switch
        const auto out = through (in, [&] (float** x, int n, int) { d.process (x, n, p); });
        for (int k = 1; k < 5; ++k)
        {
            // where it starts: first moment above half its level
            const int from = (int) ((k * (double) seconds - 0.02) * fs), to = (int) ((k * (double) seconds + 0.05) * fs);
            const float top = out.getMagnitude (0, from, to - from);
            int at = from;
            while (at < to && std::abs (out.getSample (0, at)) < 0.5f * top) ++at;
            const double ms = 1000.0 * (at / fs - k * (double) seconds), db = gainToDb (top) + 12.0 - (double) (k - 1) * gainToDb (0.5f * 0.98f);
            check (std::abs (ms) < 2.5, juce::String (echoNames[t]) + ", repeat " + juce::String (k) + " is " + num (ms) + " ms off");
            check (std::abs (db) < 1.5 + 0.3 * k, juce::String (echoNames[t]) + ", repeat " + juce::String (k) + " is " + num (db) + " dB off");
        }
    }
    // ping-pong: left, right, left
    DelayParams p;
    p.on = p.pingPong = true;
    p.mix = 0.5f;
    p.mod = 0.0f;
    p.width = 1.0f;
    p.seconds = 0.3f;
    p.feedback = 0.6f;
    Delay d;
    d.prepare (fs);
    through (silence (fs, 0.1), [&] (float** x, int n, int) { d.process (x, n, p); });
    const auto out = through (in, [&] (float** x, int n, int) { d.process (x, n, p); });
    for (int k = 1; k < 6; ++k)
    {
        const double a = k * 0.3 + 0.005, b = a + 0.04, apart = level (out, 0, a, b, fs) - level (out, 1, a, b, fs);
        check (k % 2 == 1 ? apart > 20.0 : apart < -20.0, "ping-pong, repeat " + juce::String (k) + ": " + num (apart) + " dB to the left");
    }
    // wide: the right side stays the same little bit late, however often it repeats
    p.pingPong = false;
    Delay wide;
    wide.prepare (fs);
    through (silence (fs, 0.1), [&] (float** x, int n, int) { wide.process (x, n, p); });
    const auto late = through (in, [&] (float** x, int n, int) { wide.process (x, n, p); });
    for (int k = 1; k < 5; ++k)
    {
        const auto start = [&] (int c) { const int from = (int) ((k * 0.3 - 0.01) * fs), to = from + 4800; const float top = late.getMagnitude (c, from, to - from); int at = from; while (at < to && std::abs (late.getSample (c, at)) < 0.4f * top) ++at; return 1000.0 * at / fs; };
        check (std::abs (start (1) - start (0) - 11.0) < 1.5, "wide, repeat " + juce::String (k) + ": " + num (start (1) - start (0)) + " ms apart");
    }
    // a new time glides there: no click, and it arrives
    auto hum = tone (fs, 4.0, 220.0, -12.0f);
    p.mix = 1.0f;
    p.feedback = 0.0f;
    for (int t = 0; t < 3; ++t) for (const auto& times : { std::pair { 0.1f, 0.6f }, { 0.6f, 0.1f }, { 0.3f, 0.31f }, { 0.002f, 0.4f } })
    {
        const float a = times.first, b = times.second;   // (clang 15, the Linux build, can't capture structured bindings)
        p.type = (DelayType) t;
        Delay moving;
        moving.prepare (fs);
        const auto y = through (hum, [&] (float** x, int n, int s) { p.seconds = s < 48000 ? a : b; moving.process (x, n, p); });
        check (step (y, 0.75, fs) < 2.3f * step (hum, 0.1, fs), juce::String (echoNames[t]) + " from " + num (a, 3) + " to " + num (b, 3) + " s glides");
        const auto end = through (in, [&] (float** x, int n, int) { p.seconds = b; moving.process (x, n, p); });
        const float top = end.getMagnitude (0, (int) ((b - 0.01) * fs), 4800);
        check (top > 0.12f, "and the repeats are where they should be: " + num (top, 3));
    }
    // ducked while the guitar plays, there in the gaps
    p.seconds = 0.4f;
    p.type = DelayType::clean;
    p.mix = 0.5f;
    p.width = 0.0f;
    const auto held = [&] (float duck)
    {
        p.duck = duck;
        Delay q;
        q.prepare (fs);
        auto y = through (tone (fs, 2.0, 500.0, -12.0f), [&] (float** x, int n, int s) { if (s >= 48000) { std::fill_n (x[0], n, 0.0f); std::fill_n (x[1], n, 0.0f); } q.process (x, n, p); });
        add (y, tone (fs, 1.0, 500.0, -12.0f), -1.0f);
        return std::pair { level (y, 0, 0.7, 0.95, fs), level (y, 0, 1.25, 1.38, fs) };
    };
    const auto free = held (0.0f), ducked = held (1.0f);
    std::cout << "  ducking: " << num (ducked.first - free.first, 1) << " dB while it plays, " << num (ducked.second - free.second, 1) << " dB in the gap" << std::endl;
    check (ducked.first < free.first - 15.0f && ducked.second > free.second - 6.0f, "duck makes room and gives it back");
});

struct Decay { double time, early; };
/** Time until 60 dB less (from -5 .. -35 dB) and share of the first 50 ms, in a band. */
Decay decayOf (const Buf& response, double rate, double low, double high, int start)
{
    const auto b = banded (response, rate, low, high);
    const int size = b.getNumSamples();
    std::vector<double> left ((size_t) size + 1, 0.0);
    for (int i = size - 1; i >= 0; --i) left[(size_t) i] = left[(size_t) i + 1] + juce::square ((double) b.getSample (0, i)) + juce::square ((double) b.getSample (1, i));
    const auto at = [&] (double db) { const double goal = left[0] * std::pow (10.0, 0.1 * db); int i = 0; while (i < size && left[(size_t) i] > goal) ++i; return i / rate; };
    const double rest = left[(size_t) (start + (int) (0.05 * rate))];
    return { 2.0 * (at (-35.0) - at (-5.0)), 10.0 * std::log10 ((left[0] - rest) / rest) };
}

/** How much single tones stand out of a tail: 2 is the value of noise, a metallic tail has a lot more. */
double unevenness (const Buf& b, double from, double seconds)
{
    const int order = 16, size = 1 << order, start = (int) (from * fs), length = (int) (seconds * fs);
    juce::dsp::FFT fft (order);
    double sum = 0.0;
    for (int c = 0; c < 2; ++c)
    {
        double first = 1.0e-30, second = 1.0e-30;
        for (int i = 0; i < length / 2; ++i) { first += juce::square ((double) b.getSample (c, start + i)); second += juce::square ((double) b.getSample (c, start + length / 2 + i)); }
        const double fall = std::log (first / second) / length;
        std::vector<float> x ((size_t) size * 2, 0.0f);
        for (int i = 0; i < length; ++i) x[(size_t) i] = (float) (b.getSample (c, start + i) * std::exp (fall * i) * (0.5 - 0.5 * std::cos (kTwoPi * i / length)));
        fft.performFrequencyOnlyForwardTransform (x.data());
        std::vector<double> total ((size_t) size / 2 + 1, 0.0);
        for (size_t i = 0; i < (size_t) size / 2; ++i) total[i + 1] = total[i] + (double) x[i] * x[i];
        double square = 0.0;
        int count = 0;
        for (int i = (int) (150.0 * size / fs); i < (int) (5000.0 * size / fs); ++i)
        {
            const int w = juce::jmax (60, i / 5), lo = juce::jmax (0, i - w), hi = i + w + 1;
            square += juce::square ((double) x[(size_t) i] * x[(size_t) i] / ((total[(size_t) hi] - total[(size_t) lo]) / (hi - lo)));
            ++count;
        }
        sum += 0.5 * square / count;
    }
    return sum;
}

test::Suite sReverb ("fx: reverb", []
{
    const auto response = [] (ReverbParams p, double rate)
    {
        p.on = true;
        p.mix = 1.0f;
        Reverb r;
        r.prepare (rate);
        // let the fades of its switch pass first
        through (silence (rate, 0.1), [&] (float** x, int n, int) { r.process (x, n, p); });
        auto in = silence (rate, 0.3 + 1.4 * p.decay);
        for (int c = 0; c < 2; ++c) in.setSample (c, 100, 1.0f);
        return through (in, [&] (float** x, int n, int) { r.process (x, n, p); });
    };
    for (int t = 0; t < 3; ++t)
    {
        juce::String line;
        for (float decay : { 0.4f, 0.8f, 1.6f, 4.0f })
        {
            ReverbParams p;
            p.type = (ReverbType) t;
            p.decay = decay;
            p.preDelayMs = 0.0f;
            p.lowCutHz = 20.0f;
            p.highCutHz = 20000.0f;
            const auto r = response (p, fs);
            const auto mid = decayOf (r, fs, 600.0, 1600.0, 100), high = decayOf (r, fs, 4000.0, 8000.0, 100);
            const double tones = unevenness (r, 0.05, 0.4);
            line << num (decay, 1) << " s: " << num (mid.time) << " s, highs " << num (high.time) << " s, first 50 ms " << num (mid.early, 1) << " dB, unevenness " << num (tones, 1) << "   ";
            check (std::abs (mid.time / decay - 1.0) < 0.15, juce::String (roomNames[t]) + ": decay " + num (mid.time) + " s, set " + num (decay));
            check (high.time < mid.time * 1.02, "highs go first");
            if (t == 0) check ((decay > 2.0f || mid.early > 0.0) && high.time < 0.8 * mid.time, "a room: near, and its wood takes the highs");
            check (tones < 5.0, juce::String (roomNames[t]) + " at " + num (decay, 1) + " s does not ring: " + num (tones));
        }
        std::cout << "  " << roomNames[t] << "  " << line << std::endl;
    }
    // pre-delay
    for (float ms : { 0.0f, 100.0f })
    {
        ReverbParams p;
        p.type = ReverbType::plate;
        p.preDelayMs = ms;
        const auto r = response (p, fs);
        int at = 0;
        const float top = r.getMagnitude (0, r.getNumSamples());
        while (std::abs (r.getSample (0, at)) < 0.1f * top) ++at;
        check (std::abs (1000.0 * (at - 100) / fs - ms) < 25.0, "pre-delay " + num (ms, 0) + " ms: " + num (1000.0 * (at - 100) / fs) + " ms");
    }
    // width 0 is mono
    ReverbParams p;
    p.width = 0.0f;
    const auto r = response (p, fs);
    float apart = 0.0f;
    for (int i = 0; i < r.getNumSamples(); ++i) apart = juce::jmax (apart, std::abs (r.getSample (0, i) - r.getSample (1, i)));
    check (apart < 1.0e-4f, "width 0 is mono: " + num (apart, 5));
});

test::Suite sRingOut ("fx: switched off, they ring out", []
{
    auto in = chord (fs, 6.0, 0.0, 100.0);
    in.clear ((int) (0.5 * fs), in.getNumSamples() - (int) (0.5 * fs));
    const int off = (int) (0.5 * fs);
    const auto tail = [&] (auto fx, auto p, const char* name, double until)
    {
        fx->prepare (fs);
        p.mix = 0.5f;
        auto still = p;
        p.on = true;
        still.on = false;
        // the guitar goes on: what it plays after the switch stays dry
        auto more = chord (fs, 6.0, 3.0, 100.0);
        add (more, in);
        const auto out = through (more, [&] (float** x, int n, int s) { fx->process (x, n, s < off ? p : still); });
        Buf wet;
        wet.makeCopyOf (out);
        add (wet, more, -1.0f);
        const float after = level (wet, 0, 0.55, 0.8, fs), gone = level (wet, 0, until, 6.0, fs);
        check (after > -60.0f, juce::String (name) + " rings on: " + num (after) + " dB");
        check (gone < -118.0f, juce::String (name) + " is gone after " + num (until, 1) + " s: " + num (gone) + " dB");
    };
    { DelayParams p; p.seconds = 0.25f; p.feedback = 0.3f; tail (std::make_unique<Delay>(), p, "delay", 4.5); }
    { ReverbParams p; p.decay = 0.8f; tail (std::make_unique<Reverb>(), p, "reverb", 4.5); }
    // endless repeats end too
    DelayParams p;
    p.on = true;
    p.mix = 0.5f;
    p.seconds = 0.1f;
    p.feedback = 1.0f;
    Delay d;
    d.prepare (fs);
    through (in, [&] (float** x, int n, int) { d.process (x, n, p); });
    p.on = false;
    const auto out = through (silence (fs, 12.0), [&] (float** x, int n, int) { d.process (x, n, p); });
    check (level (out, 0, 0.0, 0.5, fs) > -60.0f && out.getMagnitude (11 * 48000, 48000) <= 0.0f, "feedback at 100 % rings out once it is off");
});

//==============================================================================
// Jumps
//==============================================================================
/** Jumps between settings every 41 ms over a low tone. A click would be a step far larger than the tone's own at any of them. */
template <class Fx, class P> void jumps (const juce::String& name, std::vector<P> settings, float allowed = 1.3f, float quietDb = -120.0f)
{
    auto in = tone (fs, 1.6, 110.0, -14.0f);
    add (in, tone (fs, 1.6, 220.0, -20.0f));
    float own = step (in, 0.1, fs);
    const auto go = [&] (auto&& which)
    {
        Fx fx;
        fx.prepare (fs);
        return through (in, [&] (float** x, int n, int s) { fx.process (x, n, settings[which (s)]); });
    };
    for (size_t k = 0; k < settings.size(); ++k) own = juce::jmax (own, step (go ([k] (int) { return k; }), 0.02, fs));
    const auto out = go ([&] (int s) { return (size_t) (s / 1984) % settings.size(); });
    const float got = step (out, 0.02, fs);
    check (got < allowed * own + dbToGain (quietDb), name + ": a step of " + num (got, 4) + " where the sound's own are " + num (own, 4));
}

test::Suite sJumps ("fx: no clicks when anything jumps", []
{
    const auto vary = [] (auto base, auto... changes) { std::vector<decltype (base)> v { base }; (..., [&] { auto p = base; changes (p); v.push_back (p); }()); return v; };
    {
        DeNoiseParams p;
        p.amount = 0.5f;
        p.thresholdDb = -30.0f;
        jumps<DeNoise> ("denoise", vary (p, [] (auto& q) { q.amount = 1.0f; }, [] (auto& q) { q.on = false; }, [] (auto& q) { q.thresholdDb = -20.0f; }, [] (auto& q) { q.releaseMs = 5.0f; }, [] (auto& q) { q.listen = true; }, [] (auto& q) { q.amount = 0.0f; }));
    }
    for (int t = 0; t < 3; ++t)
    {
        CompressParams p;
        p.type = (CompType) t;
        p.amount = 0.6f;
        const juce::String name (compNames[t]);
        jumps<Compress> (name + " amount",  vary (p, [] (auto& q) { q.amount = 0.0f; }, [] (auto& q) { q.amount = 1.0f; }, [] (auto& q) { q.amount = 0.1f; }));
        jumps<Compress> (name + " switch",  vary (p, [] (auto& q) { q.on = false; }));
        jumps<Compress> (name + " times",   vary (p, [] (auto& q) { q.attack = 0.0f; }, [] (auto& q) { q.release = 0.0f; }, [] (auto& q) { q.attack = q.release = 1.0f; }, [] (auto& q) { q.style = GuitarStyle::pick; }));
        jumps<Compress> (name + " mix, output, low cut", vary (p, [] (auto& q) { q.mix = 0.0f; }, [] (auto& q) { q.outputDb = 12.0f; }, [] (auto& q) { q.outputDb = -12.0f; }, [] (auto& q) { q.lowCutHz = 500.0f; }));
        jumps<Compress> (name + " to the others", vary (p, [t] (auto& q) { q.type = (CompType) ((t + 1) % 3); }, [t] (auto& q) { q.type = (CompType) ((t + 2) % 3); }));
        SaturateParams s;
        s.type = (SatType) t;
        s.drive = 0.6f;
        const juce::String kind (satNames[t]);
        jumps<Saturate> (kind + " drive",   vary (s, [] (auto& q) { q.drive = 0.0f; }, [] (auto& q) { q.drive = 1.0f; }, [] (auto& q) { q.on = false; }));
        jumps<Saturate> (kind + " rest",    vary (s, [] (auto& q) { q.mix = 0.0f; }, [] (auto& q) { q.outputDb = 12.0f; }, [] (auto& q) { q.outputDb = -12.0f; }, [] (auto& q) { q.lowCutHz = 2000.0f; }));
        jumps<Saturate> (kind + " to the others", vary (s, [t] (auto& q) { q.type = (SatType) ((t + 1) % 3); }, [t] (auto& q) { q.type = (SatType) ((t + 2) % 3); }));
        DelayParams d;
        d.on = true;
        d.mix = 0.5f;
        d.type = (DelayType) t;
        d.seconds = 0.05f;
        d.lowCutHz = 20.0f;
        const juce::String echo (echoNames[t]);
        jumps<Delay> (echo + " switch, mix, duck", vary (d, [] (auto& q) { q.on = false; }, [] (auto& q) { q.mix = 1.0f; }, [] (auto& q) { q.mix = 0.0f; }, [] (auto& q) { q.duck = 1.0f; }));
        jumps<Delay> (echo + " feedback, width, ping-pong", vary (d, [] (auto& q) { q.feedback = 0.8f; }, [] (auto& q) { q.width = 0.0f; }, [] (auto& q) { q.width = 1.0f; }, [] (auto& q) { q.pingPong = true; }), 1.6f);
        jumps<Delay> (echo + " cuts, movement, type", vary (d, [] (auto& q) { q.lowCutHz = 2000.0f; }, [] (auto& q) { q.highCutHz = 1000.0f; }, [] (auto& q) { q.mod = 1.0f; }, [t] (auto& q) { q.type = (DelayType) ((t + 1) % 3); }), 1.6f);
        jumps<Delay> (echo + " time", vary (d, [] (auto& q) { q.seconds = 0.001f; }, [] (auto& q) { q.seconds = 0.5f; }, [] (auto& q) { q.seconds = 0.02f; }), 2.2f);
        ReverbParams r;
        r.on = true;
        r.mix = 0.5f;
        r.type = (ReverbType) t;
        r.lowCutHz = 20.0f;
        const juce::String room (roomNames[t]);
        jumps<Reverb> (room + " switch, mix, duck, width", vary (r, [] (auto& q) { q.on = false; }, [] (auto& q) { q.mix = 1.0f; }, [] (auto& q) { q.mix = 0.0f; }, [] (auto& q) { q.duck = 1.0f; }, [] (auto& q) { q.width = 0.0f; }), 1.5f);
        jumps<Reverb> (room + " decay, size, pre-delay, cuts", vary (r, [] (auto& q) { q.decay = 10.0f; }, [] (auto& q) { q.size = 0.0f; }, [] (auto& q) { q.size = 1.0f; }, [] (auto& q) { q.preDelayMs = 120.0f; }, [] (auto& q) { q.lowCutHz = 1000.0f; }, [] (auto& q) { q.highCutHz = 1500.0f; }), 1.8f);
        jumps<Reverb> (room + " type", vary (r, [t] (auto& q) { q.type = (ReverbType) ((t + 1) % 3); }), 1.6f);
    }
    for (int t = 0; t < 2; ++t)
    {
        WidenParams w;
        w.type = (WidenType) t;
        w.width = 1.0f;
        w.monoBelowHz = 20.0f;
        const juce::String name (wideNames[t]);
        jumps<Widen> (name + " width, switch, type", vary (w, [] (auto& q) { q.width = 0.0f; }, [] (auto& q) { q.on = false; }, [] (auto& q) { q.width = 0.5f; }, [t] (auto& q) { q.type = (WidenType) (1 - t); }), 1.5f);
        jumps<Widen> (name + " time, mono below", vary (w, [] (auto& q) { q.timeMs = 4.0f; }, [] (auto& q) { q.timeMs = 40.0f; }, [] (auto& q) { q.monoBelowHz = 1000.0f; }), 1.6f);
    }
    ChorusParams c;
    c.on = true;
    c.mix = 0.5f;
    c.lowCutHz = 20.0f;
    jumps<Chorus> ("chorus", vary (c, [] (auto& q) { q.on = false; }, [] (auto& q) { q.mix = 1.0f; }, [] (auto& q) { q.rateHz = 8.0f; }, [] (auto& q) { q.depth = 1.0f; }, [] (auto& q) { q.depth = 0.0f; }, [] (auto& q) { q.width = 0.0f; }, [] (auto& q) { q.lowCutHz = 2000.0f; }, [] (auto& q) { q.highCutHz = 1000.0f; }), 1.5f);
});

//==============================================================================
// All of them
//==============================================================================
struct Chain
{
    DeNoise noise;
    Compress comp;
    Saturate sat;
    Widen widen;
    Chorus chorus;
    Delay delay;
    Reverb reverb;
    Limiter limiter;
    struct Settings
    {
        DeNoiseParams noise;
        CompressParams comp;
        SaturateParams sat;
        WidenParams widen;
        ChorusParams chorus;
        DelayParams delay;
        ReverbParams reverb;
        bool limits = true;
        float ceiling = 0.0f;
    };
    void prepare (double rate) { noise.prepare (rate); comp.prepare (rate); sat.prepare (rate); widen.prepare (rate); chorus.prepare (rate); delay.prepare (rate); reverb.prepare (rate); limiter.prepare (rate); }
    void process (float* const* x, int n, const Settings& s) noexcept
    {
        noise.process (x, n, s.noise);
        comp.process (x, n, s.comp);
        sat.process (x, n, s.sat);
        widen.process (x, n, s.widen);
        chorus.process (x, n, s.chorus);
        delay.process (x, n, s.delay);
        reverb.process (x, n, s.reverb);
        limiter.process (x, n, s.limits, s.ceiling);
    }
};

Chain::Settings everythingOn()
{
    Chain::Settings s;
    s.noise.amount = 0.6f;
    s.comp.amount = 0.5f;
    s.sat.drive = 0.4f;
    s.widen.width = 0.6f;
    s.chorus.on = s.delay.on = s.reverb.on = true;
    s.ceiling = -6.0f;
    return s;
}

test::Suite sRates ("fx: the same at every sample rate", []
{
    const double length = 3.0;
    std::map<int, Buf> chords;
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 }) chords[(int) rate] = chord (rate, length, 0.1, 0.3);
    /** window: the stretch compared, in seconds. A reverb meets the notes with other modes at 44.1 kHz: as a whole. */
    const auto compare = [&] (const juce::String& name, auto make, auto p, double tolerance, double window = 0.3)
    {
        auto& source = chords;
        const auto at = [&] (double rate) { auto fx = make(); fx->prepare (rate); return through (source[(int) rate], [&] (float** x, int n, int) { fx->process (x, n, p); }); };
        // against what went in, which is not quite the same sound at every rate
        struct Heard { Buf all, highs; double rate; };
        const auto hear = [] (const Buf& b, double rate) { Heard h { {}, banded (b, rate, 2500.0, 8000.0), rate }; h.all.makeCopyOf (b); return h; };
        std::map<int, Heard> inputs;
        for (auto& [rate, b] : source) inputs.emplace (rate, hear (b, rate));
        const auto gain = [&] (const Heard& out, int c, double from, double to, bool highs)
        {
            const auto& in = inputs.at ((int) out.rate);
            return highs ? level (out.highs, c, from, to, out.rate) - level (in.highs, c, from, to, out.rate) : level (out.all, c, from, to, out.rate) - level (in.all, c, from, to, out.rate);
        };
        const auto wanted = hear (at (48000.0), 48000.0);
        double worst = 0.0, worstHigh = 0.0;
        juce::String each;
        for (double rate : { 44100.0, 96000.0, 192000.0 })
        {
            const auto got = hear (at (rate), rate);
            each << " " << num (rate / 1000.0, 1) << " kHz " << num (gain (got, 0, 0.2, length, false) - gain (wanted, 0, 0.2, length, false)) << " dB";
            for (double t = 0.2; t + window <= length; t += window) for (int c = 0; c < 2; ++c)
                for (bool highs : { false, true })
                {
                    const double off = std::abs (gain (got, c, t, t + window, highs) - gain (wanted, c, t, t + window, highs));
                    (highs ? worstHigh : worst) = juce::jmax (highs ? worstHigh : worst, off);
                }
        }
        std::cout << "  " << name << ": " << num (worst) << " dB, highs " << num (worstHigh) << " dB (all of it:" << each << ")" << std::endl;
        check (worst < tolerance && worstHigh < 1.5 * tolerance, name + " differs by " + num (worst) + " / " + num (worstHigh) + " dB");
    };
    { DeNoiseParams p; p.amount = 0.7f; p.thresholdDb = -30.0f; compare ("denoise", [] { return std::make_unique<DeNoise>(); }, p, 0.5); }
    for (int t = 0; t < 3; ++t)
    {
        CompressParams c;
        c.type = (CompType) t;
        c.amount = 0.6f;
        compare (compNames[t], [] { return std::make_unique<Compress>(); }, c, 0.4);
        SaturateParams s;
        s.type = (SatType) t;
        s.drive = 0.6f;
        compare (satNames[t], [] { return std::make_unique<Saturate>(); }, s, 0.4);
        DelayParams d;
        d.on = true;
        d.mix = 1.0f;
        d.type = (DelayType) t;
        d.mod = 0.0f;
        compare (echoNames[t], [] { return std::make_unique<Delay>(); }, d, 0.7);
        ReverbParams r;
        r.on = true;
        r.mix = 1.0f;
        r.type = (ReverbType) t;
        compare (roomNames[t], [] { return std::make_unique<Reverb>(); }, r, 1.0, 2.8);
        // and its decay
        r.lowCutHz = 20.0f;
        r.highCutHz = 20000.0f;
        r.preDelayMs = 0.0f;
        for (double rate : { 44100.0, 96000.0, 192000.0 })
        {
            Reverb v;
            v.prepare (rate);
            through (silence (rate, 0.1), [&] (float** x, int n, int) { v.process (x, n, r); });
            auto in = silence (rate, 2.6);
            for (int ch = 0; ch < 2; ++ch) in.setSample (ch, 100, 1.0f);
            const auto time = decayOf (through (in, [&] (float** x, int n, int) { v.process (x, n, r); }), rate, 600.0, 1600.0, 100).time;
            check (std::abs (time / r.decay - 1.0) < 0.15, juce::String (roomNames[t]) + " at " + num (rate, 0) + " Hz decays in " + num (time) + " s");
        }
    }
    for (int t = 0; t < 2; ++t) { WidenParams w; w.type = (WidenType) t; w.width = 1.0f; compare (wideNames[t], [] { return std::make_unique<Widen>(); }, w, 1.0); }
    { ChorusParams c; c.on = true; c.mix = 1.0f; compare ("chorus", [] { return std::make_unique<Chorus>(); }, c, 0.7); }
});

/** How far apart two renders are: the largest difference against the largest sample, in dB. */
float apartDb (const Buf& a, const Buf& b)
{
    return gainToDb (difference (a, b, 0, juce::jmin (a.getNumSamples(), b.getNumSamples())) / juce::jmax (1.0e-9f, a.getMagnitude (0, a.getNumSamples())), -200.0f);
}

/** Played at other rates and prepared back (or reset), it must render what a fresh one renders. */
template <class Fx, class P> void likeFresh (const juce::String& name, P p)
{
    const auto in = strummed (fs, 1.5);
    const auto render = [&] (Fx& fx) { return through (in, [&] (float** x, int n, int) { fx.process (x, n, p); }); };
    Fx fresh;
    fresh.prepare (fs);
    const auto expected = render (fresh);
    Fx used;
    for (double rate : { 44100.0, 192000.0, 48000.0 })
    {
        used.prepare (rate);
        auto other = p;
        other.on = ! p.on;                                   // and switched, so that it has something to ring out
        const auto played = strummed (rate, 0.6);
        through (played, [&] (float** x, int n, int s) { used.process (x, n, s < (int) (0.3 * rate) ? p : other); });
    }
    used.prepare (fs);
    const float prepared = apartDb (expected, render (used));
    check (prepared < -120.0f, name + ": prepared again, " + num (prepared, 1) + " dB from a fresh one");
    used.reset();
    const float reset = apartDb (expected, render (used));
    check (reset < -120.0f, name + ": reset, " + num (reset, 1) + " dB from a fresh one");
}

test::Suite sFresh ("fx: prepared again, like a fresh one", []
{
    { DeNoiseParams p; p.amount = 0.8f; p.thresholdDb = -40.0f; likeFresh<DeNoise> ("denoise", p); }
    for (int t = 0; t < 3; ++t)
    {
        CompressParams c;
        c.type = (CompType) t;
        c.amount = 0.6f;
        c.outputDb = 2.0f;
        c.mix = 0.8f;
        likeFresh<Compress> (compNames[t], c);
        SaturateParams s;
        s.type = (SatType) t;
        s.drive = 0.6f;
        s.mix = 0.8f;
        s.outputDb = -2.0f;
        likeFresh<Saturate> (satNames[t], s);
        DelayParams d;
        d.on = true;
        d.type = (DelayType) t;
        d.mix = 0.4f;
        d.duck = 0.5f;
        d.seconds = 0.2f;
        likeFresh<Delay> (echoNames[t], d);
        ReverbParams r;
        r.on = true;
        r.type = (ReverbType) t;
        r.mix = 0.4f;
        r.duck = 0.3f;
        likeFresh<Reverb> (roomNames[t], r);
    }
    for (int t = 0; t < 2; ++t) { WidenParams w; w.type = (WidenType) t; w.width = 0.8f; likeFresh<Widen> (wideNames[t], w); }
    { ChorusParams c; c.on = true; c.mix = 0.4f; likeFresh<Chorus> ("chorus", c); }
    {
        // What it has learned of the noise belongs to the session, like a setting: it stays. With the same, it is a fresh one.
        DeNoiseParams p;
        p.amount = 0.8f;
        p.thresholdDb = -40.0f;
        auto in = chord (fs, 2.0, 1.0, 100.0);
        add (in, disturbance (0, 2.0, -62.0f));
        const auto render = [&] (DeNoise& d) { return through (in, [&] (float** x, int n, int) { d.process (x, n, p); }); };
        DeNoise used;
        for (double rate : { 48000.0, 192000.0, 44100.0 })
        {
            used.prepare (rate);
            auto noisy = chord (rate, 1.0, 0.5, 100.0);
            add (noisy, noise (rate, 1.0, -58.0f));
            through (noisy, [&] (float** x, int n, int) { used.process (x, n, p); });
        }
        const auto learned = used.getProfile();
        used.prepare (fs);
        check (learned.isNotEmpty() && used.getProfile() == learned, "denoise: the learned noise stays: " + used.getProfile());
        used.setProfile (learned);                          // as text, the way a session hands it over
        DeNoise fresh;
        fresh.prepare (fs);
        fresh.setProfile (learned);
        const auto expected = render (fresh);
        const float prepared = apartDb (expected, render (used));
        check (prepared < -120.0f, "denoise with a learned noise: prepared again, " + num (prepared, 1) + " dB from a fresh one with it");
        used.reset();
        used.setProfile (learned);
        const float reset = apartDb (expected, render (used));
        check (reset < -120.0f, "denoise with a learned noise: reset, " + num (reset, 1) + " dB from a fresh one with it");
    }
    // the limiter takes its switch and ceiling apart
    struct Limits { bool on = true; float ceiling = -9.0f; };
    struct Limited : Limiter { void process (float* const* x, int n, const Limits& l) noexcept { Limiter::process (x, n, l.on, l.ceiling); } };
    likeFresh<Limited> ("limiter", Limits());
});

test::Suite sStress ("fx: stress", []
{
    juce::Random r (5);
    const auto any = [&] (float a, float b) { const int k = r.nextInt (6); return k == 0 ? a : k == 1 ? b : a + r.nextFloat() * (b - a); };
    const auto settings = [&]
    {
        Chain::Settings s;
        s.noise = { r.nextInt (4) > 0, r.nextInt (6) == 0, any (0, 1), any (-90, -20), any (5, 500) };
        s.comp = { r.nextInt (4) > 0, (CompType) r.nextInt (3), any (0, 1), any (0, 1), any (0, 1), any (20, 500), any (0, 1), any (-12, 12), (GuitarStyle) r.nextInt (3) };
        s.sat = { r.nextInt (4) > 0, (SatType) r.nextInt (3), any (0, 1), any (20, 2000), any (0, 1), any (-12, 12) };
        s.widen = { r.nextInt (4) > 0, (WidenType) r.nextInt (2), any (0, 1), any (4, 40), any (20, 1000) };
        s.chorus = { r.nextInt (3) > 0, any (0, 1), any (0.05f, 8), any (0, 1), any (0, 1), any (20, 2000), any (1000, 20000) };
        s.delay = { r.nextInt (3) > 0, r.nextBool(), (DelayType) r.nextInt (3), any (0, 1), any (0.001f, 4), any (0, 1), any (0, 1), any (0, 1), any (0, 1), any (20, 2000), any (1000, 20000) };
        s.reverb = { r.nextInt (3) > 0, (ReverbType) r.nextInt (3), any (0, 1), any (0.1f, 20), any (0, 250), any (0, 1), any (0, 1), any (0, 1), any (20, 1000), any (1000, 20000) };
        s.limits = r.nextInt (3) > 0;
        s.ceiling = any (-12, 0);
        return s;
    };
    float most = 0.0f;
    bool finite = true, held = true;
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        auto chain = std::make_unique<Chain>();
        chain->prepare (rate);
        auto s = settings();
        juce::ScopedNoDenormals quick;                                   // like the processor
        double phase = 0.0;
        for (int block = 0, until = (int) (9.0 * rate / kMaxChunk), next = 0, kind = 0; block < until; ++block)
        {
            if (block >= next) { next = block + 1 + r.nextInt (r.nextBool() ? 20 : (int) (0.5 * rate / kMaxChunk)); s = settings(); kind = r.nextInt (7); }
            float a[2][kMaxChunk];
            float* x[2] { a[0], a[1] };
            const int n = r.nextInt (3) == 0 ? 1 + r.nextInt (kMaxChunk) : kMaxChunk;
            for (int i = 0; i < n; ++i)
            {
                phase += 0.013;
                for (int c = 0; c < 2; ++c)
                    a[c][i] = kind == 0 ? r.nextFloat() * 2.0f - 1.0f                           // full-scale noise
                            : kind == 1 ? 1.0f                                                    // DC
                            : kind == 2 ? 0.0f
                            : kind == 3 ? 1.0e-39f                                                // denormals
                            : kind == 4 ? (r.nextInt (500) == 0 ? (c == 0 ? 1.0f : -1.0f) : 0.0f) // clicks, out of phase
                            : kind == 5 ? (std::sin (phase) > 0.0 ? 1.0f : -1.0f)
                                        : 0.3f * (float) std::sin (phase);
            }
            chain->process (x, n, s);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i)
            {
                finite = finite && std::isfinite (a[c][i]);
                most = juce::jmax (most, std::abs (a[c][i]));
            }
        }
        // everything off: silence comes back, bit for bit
        Chain::Settings off;
        off.noise.on = off.comp.on = off.sat.on = off.widen.on = off.limits = false;
        auto rest = through (silence (rate, 22.0), [&] (float** x, int n, int) { chain->process (x, n, off); });
        held = held && rest.getMagnitude ((int) (21.5 * rate), (int) (0.4 * rate)) <= 0.0f;
        check (chain->comp.reductionDb.load() >= 0.0f, "nothing is reduced any more");
    }
    std::cout << "  highest sample: " << num (gainToDb (most), 1) << " dB" << std::endl;
    check (finite, "finite");
    check (most < 100.0f, "stays below a sane level");
    check (held, "silent again when it is all off");
});

test::Suite sCpu ("fx: cost", []
{
    const auto in = strummed (fs, 4.0);
    const int blocks = in.getNumSamples() / kMaxChunk;
    const auto cost = [&] (auto&& process)
    {
        // the fastest of a few: other programs run too
        double best = 1.0e9;
        Buf b (2, kMaxChunk);
        juce::ScopedNoDenormals quick;
        for (int round = 0; round < 5; ++round)
        {
            const auto start = juce::Time::getHighResolutionTicks();
            for (int k = 0; k < blocks; ++k)
            {
                for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in, c, k * kMaxChunk, kMaxChunk);
                float* x[2] { b.getWritePointer (0), b.getWritePointer (1) };
                process (x, kMaxChunk);
            }
            best = juce::jmin (best, juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start));
        }
        return 100.0 * best * fs / (blocks * kMaxChunk);
    };
    const auto s = everythingOn();
    auto chain = std::make_unique<Chain>();
    chain->prepare (fs);
    juce::String line;
    const auto one = [&] (const char* name, auto&& process) { line << name << " " << num (cost (process), 3) << "   "; };
    one ("denoise", [&] (float** x, int n) { chain->noise.process (x, n, s.noise); });
    for (int t = 0; t < 3; ++t) one (compNames[t], [&, t] (float** x, int n) { auto p = s.comp; p.type = (CompType) t; chain->comp.process (x, n, p); });
    one ("saturate", [&] (float** x, int n) { chain->sat.process (x, n, s.sat); });
    one ("widen", [&] (float** x, int n) { chain->widen.process (x, n, s.widen); });
    one ("chorus", [&] (float** x, int n) { chain->chorus.process (x, n, s.chorus); });
    one ("delay", [&] (float** x, int n) { chain->delay.process (x, n, s.delay); });
    one ("reverb", [&] (float** x, int n) { chain->reverb.process (x, n, s.reverb); });
    one ("limiter", [&] (float** x, int n) { chain->limiter.process (x, n, true, -12.0f); });
    std::cout << "  % of one core: " << line << std::endl;
    auto busiest = s;
    busiest.comp.type = CompType::multi;
    chain->prepare (fs);
    const double all = cost ([&] (float** x, int n) { chain->process (x, n, busiest); });
    Chain::Settings idle;
    chain->prepare (fs);
    const double none = cost ([&] (float** x, int n) { chain->process (x, n, idle); });
    std::cout << "  all of them working: " << num (all) << " %, all of them idle: " << num (none, 3) << " %" << std::endl;
    check (all < 6.0 && none < 0.3, "affordable (with a lot of room for a busy machine): " + num (all) + " / " + num (none) + " %");
});
} // namespace
