#include "Harness.h"
#include "Guitar.h"
#include <dsp/Eq.h>
#include <dsp/EqFilter.h>

using namespace stag;

namespace
{
    using Stereo = std::array<std::vector<float>, 2>;

    /** Runs a sound through the EQ in chunks like the engine's. `before` may change the settings ahead of every chunk. */
    void run (Eq& eq, Stereo& x, EqParams& p, const std::function<void (int, EqParams&)>& before = {}, int chunk = kMaxChunk)
    {
        const int n = (int) x[0].size();
        for (int pos = 0; pos < n; pos += chunk)
        {
            if (before) before (pos, p);
            float* io[2] { x[0].data() + pos, x[1].data() + pos };
            eq.process (io, juce::jmin (chunk, n - pos), p);
        }
    }

    BandParams band (Shape shape, float hz, float gain, float q = 1.0f, int slope = 1)
    {
        BandParams b;
        b.used = true;
        b.shape = shape;
        b.freq = hz;
        b.gain = gain;
        b.q = q;
        b.slope = slope;
        return b;
    }

    /** Magnitude in dB at any frequency from an impulse response. */
    float responseDb (const std::vector<float>& ir, double fs, double hz, int from = 0)
    {
        const std::complex<double> step = std::polar (1.0, -2.0 * st::dsp::kPi * hz / fs);
        std::complex<double> w = 1.0, sum = 0.0;
        for (size_t i = (size_t) from; i < ir.size(); ++i)
        {
            sum += w * (double) ir[i];
            w *= step;
            if ((i & 1023) == 1023) w /= std::abs (w);
        }
        return (float) (20.0 * std::log10 (std::abs (sum) + 1.0e-9));
    }

    Stereo impulse (Eq& eq, EqParams& p, double fs, double seconds)
    {
        Stereo x;
        for (auto& c : x) c.assign ((size_t) (fs * seconds), 0.0f);
        x[0][0] = x[1][0] = 1.0f;
        run (eq, x, p);
        return x;
    }
}

static test::Suite eqSuite1 ("eq: bands sound as drawn", []
{
    constexpr double fs = 48000.0;
    Eq eq;
    float worst = 0.0f;
    juce::String where;
    int measured = 0;
    auto measure = [&] (const BandParams& b, float scale)
    {
        eq.prepare (fs, false);
        EqParams p;
        p.scale = scale;
        p.bands[2] = b;
        const auto ir = impulse (eq, p, fs, b.freq < 100.0f || b.q > 5.0f ? 1.0 : 0.25);
        for (int i = 0; i < 14; ++i)
        {
            const float hz = (float) (20.0 * std::pow (0.45 * fs / 20.0, i / 13.0));
            const float drawn = Eq::bandDb (b, scale, 0.0f, fs, hz);
            if (drawn < -70.0f) continue;                            // nothing left to hear, and little to measure
            const float d = std::abs (responseDb (ir[0], fs, hz) - drawn);
            ++measured;
            if (d > worst) { worst = d; where = shapeNames[(int) b.shape] + " " + juce::String (b.freq) + " Hz, " + juce::String (b.gain) + " dB, Q " + juce::String (b.q) + ", slope " + juce::String (b.slope) + " at " + juce::String (hz); }
        }
    };
    for (int shape = 0; shape < shapeNames.size(); ++shape)
        for (float hz : { 60.0f, 900.0f, 12000.0f })
            for (int slope = 0; slope < slopeNames.size(); slope += st::dsp::eq::hasSlope ((Shape) shape) ? 1 : 100)
                for (float gain : { -24.0f, -5.0f, 9.0f })
                {
                    measure (band ((Shape) shape, hz, gain, slope % 2 == 0 ? 0.7071f : 1.6f, slope), 1.0f);
                    if (! st::dsp::eq::hasGain ((Shape) shape)) break;
                }
    for (float q : { 0.1f, 0.7f, 6.0f, 30.0f }) measure (band (Shape::bell, 2000.0f, 12.0f, q), 1.0f);
    for (float scale : { 0.0f, 0.5f, 2.0f }) measure (band (Shape::bell, 400.0f, 7.0f), scale);
    std::cout << "  " << measured << " points, largest difference to the drawn curve: " << worst << " dB (" << where << ")" << std::endl;
    test::check (worst < 0.2f, "a band differs from its drawn curve: " + where);
    test::check (shapeNames[(int) Shape::bell] == "Bell" && shapeNames[(int) Shape::lowShelf] == "Low Shelf" && shapeNames[(int) Shape::lowCut] == "Low Cut"
                 && shapeNames[(int) Shape::highShelf] == "High Shelf" && shapeNames[(int) Shape::highCut] == "High Cut" && shapeNames[(int) Shape::notch] == "Notch"
                 && shapeNames[(int) Shape::bandPass] == "Band Pass" && shapeNames[(int) Shape::tiltShelf] == "Tilt Shelf", "the choices don't fit the shapes");
});

//==============================================================================
namespace
{
    /** Average spectra of guitars, as an analysis finds them. */
    ProfileCurve guitarCurve (int kind)
    {
        ProfileCurve c;
        juce::Random rng (40 + kind);
        for (int b = 0; b < profilebands::count; ++b)
        {
            const double o = std::log2 (profilebands::freq (b) / 1000.0);
            double v = 0.0;
            switch (kind)
            {
                case 0:  v = -3.2 * o + 6.0 * std::exp (-std::pow ((o + 2.4) / 0.8, 2.0)) - (o > 1.5 ? 2.5 * (o - 1.5) : 0.0); break;                       // the design's pickup
                case 1:  v = -4.5 * o + 5.0 * std::exp (-std::pow ((o - 1.6) / 0.5, 2.0)) - (o > 2.0 ? 9.0 * (o - 2.0) : 0.0) - (o < -3.6 ? 18.0 * (-3.6 - o) : 0.0); break;  // quacky, dull
                case 2:  v = -2.2 * o - (o < -3.3 ? 20.0 * (-3.3 - o) : 0.0); break;                                                                        // close mic, bright
                default: v = -4.0 * o + 5.0 * (rng.nextDouble() - 0.5) - (o < -3.5 ? 15.0 * (-3.5 - o) : 0.0); break;                                        // uneven from band to band
            }
            c[(size_t) b] = (float) (v - 25.0);
        }
        return c;
    }
    constexpr int kGuitars = 5;

    std::vector<float> frequencies (int count, double from, double to)
    {
        std::vector<float> f;
        for (int i = 0; i < count; ++i) f.push_back ((float) (from * std::pow (to / from, i / (count - 1.0))));
        return f;
    }

    EqParams withProfile (int target, float blend, float smooth)
    {
        EqParams p;
        p.profile = { true, target, blend, smooth };
        return p;
    }

    /** Level in dB the way a loudness meter hears it. */
    double loudnessDb (const Stereo& x, double fs, size_t from = 0)
    {
        using namespace st::dsp;
        double sum = 0.0;
        for (auto& c : x)
        {
            Biquad shelf, cut;
            shelf.setParameters (BiquadType::highShelf, fs, 1681.97, 0.7072, 4.0);
            cut.setParameters (BiquadType::highPass, fs, 38.135, 0.5003);
            for (size_t i = 0; i < c.size(); ++i)
            {
                const double v = cut.processSample (0, shelf.processSample (0, c[i]));
                if (i >= from) sum += v * v;
            }
        }
        return 10.0 * std::log10 (sum / (double) (x[0].size() - from) + 1.0e-20);
    }

    Stereo playing (double fs, double seconds, int seed = 11)
    {
        TestGuitar g (seed);
        juce::AudioBuffer<float> b (2, (int) (fs * seconds));
        g.render (b, fs);
        Stereo x;
        for (int c = 0; c < 2; ++c) x[(size_t) c].assign (b.getReadPointer (c), b.getReadPointer (c) + b.getNumSamples());
        return x;
    }
}

static test::Suite eqSuite2 ("eq: profile filters follow the curve", []
{
    const auto f = frequencies (60, 60.0, 14000.0);
    float drawn = 0.0f, followed = 0.0f, most = -99.0f, least = 99.0f;
    for (double fs : { 44100.0, 48000.0, 192000.0 })
        for (int g = 0; g < kGuitars; ++g)
            for (int t = 0; t < profileNames.size(); ++t)
            {
                if (fs > 48000.0 && (g + t) % 3 != 0) continue;
                const auto measured = guitarCurve (g);
                const float smooth = 0.25f * (float) ((g + t) % 5);
                Eq eq;
                eq.prepare (fs, false);
                eq.profile.setMeasured (measured);
                auto p = withProfile (t, t % 2 == 0 ? 1.0f : 0.6f, smooth);
                const auto ir = impulse (eq, p, fs, 0.35);
                for (auto hz : f)
                {
                    const float a = Profile::appliedDb (measured, true, p.profile, hz);
                    drawn = juce::jmax (drawn, std::abs (responseDb (ir[0], fs, hz) - a));
                    most = juce::jmax (most, a);
                    least = juce::jmin (least, a);
                }
            }
    // at full Blend and without Smooth it is the raw match, moved to the same loudness
    for (int g = 0; g < kGuitars; ++g)
        for (int t = 0; t < profileNames.size(); ++t)
        {
            const auto measured = guitarCurve (g);
            std::vector<float> d;
            for (auto hz : f) d.push_back (Profile::appliedDb (measured, true, { true, t, 1.0f, 0.0f }, hz) - Profile::rawDb (measured, t, hz));
            auto sorted = d;
            std::sort (sorted.begin(), sorted.end());
            for (auto v : d) followed = juce::jmax (followed, std::abs (v - sorted[sorted.size() / 2]));
        }
    std::cout << "  filters to drawn curve: " << drawn << " dB; drawn curve to the raw match (Blend 100, Smooth 0): " << followed << " dB; from " << least << " to " << most << " dB" << std::endl;
    test::check (drawn < 0.7f, "the filters leave the drawn curve by " + juce::String (drawn) + " dB");
    test::check (followed < 1.5f, "full Blend without Smooth is not the raw match: " + juce::String (followed) + " dB off");
    test::check (most < 10.0f && least > -14.0f, "beyond the limits: " + juce::String (least) + " .. " + juce::String (most));
    float unheard = -99.0f;
    for (int t = 0; t < profileNames.size(); ++t)
    {
        auto measured = guitarCurve (2);                  // nothing below 100 Hz and above 8 kHz
        for (int b = 0; b < profilebands::count; ++b) if (b < 3 || b > 22) measured[(size_t) b] = -95.0f;
        for (float s : { 0.0f, 0.5f, 1.0f })
            for (int b : { 0, 1, 24, 25 })
                unheard = juce::jmax (unheard, Profile::appliedDb (measured, true, { true, t, 1.0f, s }, (float) profilebands::freq (b)) - Profile::appliedDb (measured, true, { true, t, 1.0f, s }, 5.0f));
    }
    test::check (unheard < 3.0f, "bands where nothing was heard are boosted by " + juce::String (unheard) + " dB");
    std::cout << "  boost where nothing was heard, beyond the level: " << unheard << " dB" << std::endl;
});

static test::Suite eqSuite3 ("eq: profile and bands add up", []
{
    constexpr double fs = 48000.0;
    const auto f = frequencies (80, 25.0, 20000.0);
    const auto measured = guitarCurve (0);
    auto p = withProfile (3, 0.7f, 0.4f);
    p.scale = 1.5f;
    p.bands[0] = band (Shape::lowCut, 72.0f, 0.0f, 0.8f, 2);
    p.bands[1] = band (Shape::bell, 128.0f, 2.2f, 1.4f);
    p.bands[2] = band (Shape::bell, 430.0f, -2.4f, 1.2f);
    p.bands[5] = band (Shape::bell, 2700.0f, 3.4f, 1.1f);
    p.bands[7] = band (Shape::highShelf, 11000.0f, 1.6f, 0.7f);
    Eq eq;
    auto difference = [&] (bool profile, bool manual)
    {
        eq.prepare (fs, false);
        eq.profile.setMeasured (measured);
        auto q = p;
        q.profile.on = profile;
        q.manualOn = manual;
        const auto ir = impulse (eq, q, fs, 0.6);
        float worst = 0.0f;
        for (auto hz : f)
        {
            float sum = Profile::appliedDb (measured, true, q.profile, hz);
            if (manual) for (auto& b : q.bands) if (b.isActive()) sum += Eq::bandDb (b, q.scale, 0.0f, fs, hz);
            worst = juce::jmax (worst, std::abs (responseDb (ir[0], fs, hz) - sum));
        }
        return worst;
    };
    const float both = difference (true, true), profile = difference (true, false), manual = difference (false, true);
    std::cout << "  difference to the drawn sum: both layers " << both << " dB, profile alone " << profile << " dB, bands alone " << manual << " dB" << std::endl;
    test::check (both < 0.7f && profile < 0.7f && manual < 0.2f, "the layers don't add up");
});

static test::Suite eqSuite4 ("eq: nothing to do changes nothing", []
{
    constexpr double fs = 48000.0;
    const auto in = playing (fs, 1.0);
    auto untouched = [&] (Eq& eq, EqParams p, size_t from)
    {
        auto x = in;
        run (eq, x, p);
        for (size_t c = 0; c < 2; ++c) for (size_t i = from; i < x[c].size(); ++i) if (! juce::exactlyEqual (x[c][i], in[c][i])) return false;
        return true;
    };
    Eq eq;
    eq.prepare (fs, false);
    test::check (untouched (eq, {}, 0), "no band, nothing measured");
    eq.profile.setMeasured (guitarCurve (1));
    EqParams p;
    p.profile.blend = 0.0f;
    test::check (untouched (eq, p, 0), "Blend at 0");
    p = {};
    p.profile.on = false;
    p.bands[0] = band (Shape::bell, 500.0f, 0.0f);
    p.bands[1] = band (Shape::highShelf, 500.0f, 6.0f);
    p.bands[1].on = false;
    test::check (untouched (eq, p, 0), "bands without gain or switched off");
    p = {};
    p.bands[1] = band (Shape::bell, 500.0f, 6.0f);
    p.bands[2] = band (Shape::lowCut, 100.0f, 0.0f);
    p.bands[2].depth = 80.0f;
    test::check (! untouched (eq, p, 0), "the EQ works");
    p.on = false;
    auto x = in;
    run (eq, x, p);                                      // leaves in here
    test::check (untouched (eq, p, 0), "back to the untouched sound a second after it was switched off");
});

static test::Suite eqSuite5 ("eq: a profile keeps the loudness", []
{
    constexpr double fs = 48000.0;
    const auto in = playing (fs, 7.0);
    Eq eq;
    eq.prepare (fs, false);
    EqParams p;
    p.profile.on = false;
    eq.profile.startAnalysis();
    while (! eq.profile.takeFinished()) { auto x = in; run (eq, x, p); }
    const double before = loudnessDb (in, fs, 48000);
    double worst = 0.0;
    juce::String text;
    for (int t = 0; t < profileNames.size(); ++t)
        for (float smooth : { 0.0f, 0.4f, 1.0f })
        {
            eq.reset();
            p = withProfile (t, 1.0f, smooth);
            auto x = in;
            run (eq, x, p);
            const double d = loudnessDb (x, fs, 48000) - before;
            worst = juce::jmax (worst, std::abs (d));
            if (smooth > 0.3f && smooth < 0.5f) text << " " << juce::String (d, 2);
        }
    std::cout << "  change of loudness per profile at full Blend:" << text << " dB, largest " << worst << " dB" << std::endl;
    test::check (worst < 1.0, "a profile changes the loudness by " + juce::String (worst) + " dB");
});

//==============================================================================
namespace
{
    /** Plays a sound again and again until the analysis is through; returns the seconds it took (0 = never). */
    double analyse (Eq& eq, double fs, const Stereo& sound, float gain, ProfileCurve& out, double most = 60.0)
    {
        EqParams p;
        eq.profile.startAnalysis();
        size_t at = 0;
        for (double t = 0.0; t < most; t += kMaxChunk / fs)
        {
            float l[kMaxChunk], r[kMaxChunk];
            for (int i = 0; i < kMaxChunk; ++i) { l[i] = gain * sound[0][at]; r[i] = gain * sound[1][at]; at = at + 1 == sound[0].size() ? 0 : at + 1; }
            float* io[2] { l, r };
            eq.process (io, kMaxChunk, p);
            if (eq.profile.takeFinished()) { out = eq.profile.measured(); return t; }
        }
        return 0.0;
    }
    float largest (const ProfileCurve& a, const ProfileCurve& b, int from = 0, int to = profilebands::count)
    {
        float d = 0.0f;
        for (int i = from; i < to; ++i) d = juce::jmax (d, std::abs (a[(size_t) i] - b[(size_t) i]));
        return d;
    }
}

static test::Suite eqSuite6 ("eq: analysis", []
{
    constexpr double fs = 48000.0;
    const auto sound = playing (fs, 9.6);              // once through its four chords
    Eq eq;
    eq.prepare (fs, false);
    ProfileCurve first, other;

    // it starts with empty bars, which rise while it listens
    eq.profile.startAnalysis();
    auto x = sound;
    EqParams p;
    test::check (eq.profile.isAnalysing() && eq.profile.progress() <= 0.0f, "doesn't start");
    x[0].resize (24000); x[1].resize (24000);
    run (eq, x, p);
    const auto early = eq.profile.listening();
    const float part = eq.profile.progress();
    test::check (*std::max_element (early.begin(), early.end()) > -3.0f && *std::min_element (early.begin(), early.end()) >= Profile::kFloorDb, "the bars after half a second");
    test::check (part > 0.01f && part < 0.08f, "progress after half a second: " + juce::String (part));
    eq.profile.cancelAnalysis();
    run (eq, x, p);
    test::check (! eq.profile.isAnalysing() && ! eq.profile.hasMeasured(), "can't be cancelled");

    const double seconds = analyse (eq, fs, sound, 1.0f, first);
    test::check (seconds > 9.0 && seconds < 13.0, "ten seconds of strumming take " + juce::String (seconds) + " s");
    float levels = 0.0f;
    for (float db : { -25.0f, -7.3f, 10.0f })
    {
        analyse (eq, fs, sound, juce::Decibels::decibelsToGain (db), other);
        levels = juce::jmax (levels, largest (first, other));
    }
    auto turned = sound;                                 // the same playing, started in the middle of it
    for (auto& c : turned) std::rotate (c.begin(), c.begin() + 150000, c.end());
    analyse (eq, fs, turned, 1.0f, other);
    const float again = largest (first, other);
    analyse (eq, fs, playing (fs, 9.6, 77), 1.0f, other);
    const float take = largest (first, other, 4);        // the test guitar's low E is a matter of luck
    float rates = 0.0f;
    for (double rate : { 44100.0, 96000.0, 192000.0 })
    {
        // the same even noise at every rate (the test guitar itself sounds different at other rates)
        auto noise = [] (double at)
        {
            Stereo n;
            juce::Random rng (5);
            for (auto& c : n) c.resize ((size_t) (at * 6.0));
            for (size_t i = 0; i < n[0].size(); ++i) n[0][i] = n[1][i] = (float) std::sqrt (at / 48000.0) * 0.2f * (rng.nextFloat() * 2.0f - 1.0f);
            return n;
        };
        Eq a, b;
        a.prepare (fs, false);
        b.prepare (rate, false);
        ProfileCurve ca, cb;
        analyse (a, fs, noise (fs), 1.0f, ca);
        analyse (b, rate, noise (rate), 1.0f, cb);
        rates = juce::jmax (rates, largest (ca, cb, 3));
    }
    std::cout << "  took " << seconds << " s; other levels change it by " << levels << " dB, another start by " << again << " dB, another take by " << take << " dB, other sample rates by " << rates << " dB" << std::endl;
    test::check (levels < 0.2f, "depends on the level: " + juce::String (levels));
    test::check (again < 0.5f, "not repeatable: " + juce::String (again));
    test::check (take < 2.5f, "another take of the same playing reads differently: " + juce::String (take));
    test::check (rates < 1.5f, "depends on the sample rate: " + juce::String (rates));
});

static test::Suite eqSuite7 ("eq: analysis hears the playing only", []
{
    constexpr double fs = 48000.0;
    Eq eq;
    eq.prepare (fs, false);
    EqParams p;
    // hiss and a little hum don't count
    Stereo silence;
    juce::Random rng (8);
    for (auto& c : silence) c.resize (96000);
    for (size_t i = 0; i < 96000; ++i) silence[0][i] = silence[1][i] = 0.0005f * (rng.nextFloat() * 2.0f - 1.0f) + 0.0003f * (float) std::sin (2.0 * st::dsp::kPi * 50.0 * (double) i / fs);
    eq.profile.startAnalysis();
    auto x = silence;
    run (eq, x, p);
    test::check (eq.profile.progress() <= 0.0f, "silence counts: " + juce::String (eq.profile.progress()));

    // one chord every four seconds: it rings out far below the gate and only its first part counts
    TestGuitar g;
    ProfileCurve full, sparse;
    const auto strummed = playing (fs, 6.0);
    analyse (eq, fs, strummed, 1.0f, full);
    Stereo gaps;
    for (size_t c = 0; c < 2; ++c)
    {
        gaps[c].assign ((size_t) (fs * 2.0), 0.0f);
        for (size_t i = 0; i < strummed[c].size(); ++i)
        {
            const float end = juce::jlimit (0.0f, 1.0f, (float) (strummed[c].size() - i) / 4800.0f);
            gaps[c].push_back (strummed[c][i] * end + silence[c][i % 96000]);
        }
    }
    const double seconds = analyse (eq, fs, gaps, 1.0f, sparse);
    const float d = largest (full, sparse);
    std::cout << "  with pauses it takes " << seconds << " s and differs by " << d << " dB" << std::endl;
    test::check (seconds > 12.0 && seconds < 18.0, "pauses count: " + juce::String (seconds));
    test::check (d < 1.5f, "pauses change the result by " + juce::String (d));

    // a cable plugged in (a bang at full scale) must not raise the bar for the playing after it
    Stereo bang;
    for (auto& c : bang) { c.assign ((size_t) (fs * 0.15), 0.0f); for (size_t i = 0; i < c.size(); ++i) c[i] = 0.9f * (float) std::sin (0.03 * (double) i); }
    eq.profile.startAnalysis();
    x = bang;
    run (eq, x, p);
    float progress = 0.0f;
    x = strummed;
    for (auto& c : x) for (auto& v : c) v *= 0.05f;
    run (eq, x, p);
    progress = eq.profile.progress();
    test::check (progress > 0.4f, "after a bang quiet playing doesn't count: " + juce::String (progress));

    // what it hears is right: noise of a known shape
    auto noise = silence;
    for (auto& c : noise) c.resize ((size_t) (fs * 11.0));
    st::dsp::Biquad low;
    low.setParameters (st::dsp::BiquadType::lowPass, fs, 400.0, 0.7071);
    for (size_t i = 0; i < noise[0].size(); ++i) { const float v = low.processSample (0, 0.5f * (rng.nextFloat() * 2.0f - 1.0f)); noise[0][i] = v; noise[1][i] = -v; }       // out of phase: must not cancel
    ProfileCurve c;
    analyse (eq, fs, noise, 1.0f, c);
    float worst = 0.0f;
    for (int b = 3; b < 20; ++b)
    {
        auto expected = [&] (int k) { return 10.0 * std::log10 (profilebands::freq (k)) + 20.0 * std::log10 (st::dsp::BiquadCoeffs::design (st::dsp::BiquadType::lowPass, fs, 400.0, 0.7071).magnitude (profilebands::freq (k), fs)); };
        worst = juce::jmax (worst, (float) std::abs ((c[(size_t) b] - c[9]) - (expected (b) - expected (9))));
    }
    std::cout << "  noise of a known shape is read within " << worst << " dB" << std::endl;
    test::check (worst < 1.5f, "reads a known spectrum wrong by " + juce::String (worst));
});

//==============================================================================
namespace
{
    Stereo tone (double fs, double seconds, double hz, float levelDb, double phaseRight = 0.0)
    {
        Stereo x;
        const float g = juce::Decibels::decibelsToGain (levelDb);
        for (size_t c = 0; c < 2; ++c)
        {
            x[c].resize ((size_t) (fs * seconds));
            for (size_t i = 0; i < x[c].size(); ++i) x[c][i] = g * (float) std::sin (2.0 * st::dsp::kPi * hz * (double) i / fs + (c == 1 ? phaseRight : 0.0));
        }
        return x;
    }
    /** Level of one frequency over a stretch, dB. */
    float toneDb (const std::vector<float>& x, double fs, double hz, double from, double seconds)
    {
        const auto a = (size_t) (from * fs), n = (size_t) (std::round (seconds * hz) / hz * fs);
        std::complex<double> sum = 0.0;
        for (size_t i = a; i < juce::jmin (x.size(), a + n); ++i) sum += (double) x[i] * std::polar (1.0, -2.0 * st::dsp::kPi * hz * (double) i / fs);
        return (float) (20.0 * std::log10 (2.0 * std::abs (sum) / (double) n + 1.0e-9));
    }
    BandParams dynamic (BandParams b, float range, float threshold, float attack = 10.0f, float release = 100.0f)
    {
        b.dynRange = range;
        b.dynAuto = false;
        b.threshold = threshold;
        b.attackMs = attack;
        b.releaseMs = release;
        return b;
    }
}

static test::Suite eqSuite8 ("eq: dynamics reach their range in their time", []
{
    for (double fs : { 48000.0, 96000.0 })
    {
        Eq eq;
        eq.prepare (fs, false);
        EqParams p;
        // far above the threshold nearly the whole range, far below nothing; what is heard is what dynamicDb says
        float loudOff = 0.0f, quietOff = 0.0f, shownOff = 0.0f;
        for (float range : { -12.0f, 8.0f, -24.0f })
            for (Shape shape : { Shape::bell, Shape::lowShelf, Shape::highShelf })
            {
                const float hz = shape == Shape::bell ? 1000.0f : shape == Shape::lowShelf ? 150.0f : 6000.0f;
                p.bands[0] = dynamic (band (shape, 1000.0f, 3.0f, 1.0f), range, -50.0f);
                for (float level : { -12.0f, -75.0f })
                {
                    eq.reset();
                    auto x = tone (fs, 0.8, hz, level);
                    run (eq, x, p);
                    const float gain = toneDb (x[0], fs, hz, 0.6, 0.15) - level;
                    const float own = Eq::bandDb (p.bands[0], 1.0f, 0.0f, fs, hz), full = Eq::bandDb (p.bands[0], 1.0f, range, fs, hz);
                    (level > -20.0f ? loudOff : quietOff) = juce::jmax (level > -20.0f ? loudOff : quietOff, std::abs (gain - (level > -20.0f ? full : own)));
                    shownOff = juce::jmax (shownOff, std::abs (gain - Eq::bandDb (p.bands[0], 1.0f, eq.dynamicDb (0), fs, hz)));
                }
            }
        // attack and release: time to 63 % of the way, against the settings
        auto times = [&] (float attack, float release)
        {
            p = {};
            p.bands[3] = dynamic (band (Shape::bell, 1000.0f, 0.0f, 1.0f), -6.0f, -70.0f, attack, release);
            eq.prepare (fs, false);
            auto loud = tone (fs, 1.2, 1000.0, -60.0f);
            std::vector<float> level;
            auto record = [&] (int, EqParams&) { level.push_back (eq.detectorDb (3)); };
            run (eq, loud, p, record, 16);
            const float top = std::pow (10.0f, level.back() / 20.0f);
            size_t up = 0;
            while (up < level.size() && std::pow (10.0f, level[up] / 20.0f) < 0.632f * top) ++up;
            level.clear();
            Stereo off;
            for (auto& c : off) c.assign ((size_t) (fs * 3.0), 0.0f);
            run (eq, off, p, record, 16);
            size_t down = 0;
            while (down < level.size() && std::pow (10.0f, level[down] / 20.0f) > 0.368f * top) ++down;
            return std::pair { (double) up * 16000.0 / fs, (double) down * 16000.0 / fs };
        };
        const auto [a1, r1] = times (10.0f, 100.0f);
        const auto [a2, r2] = times (100.0f, 1000.0f);
        std::cout << "  " << fs << " Hz: range missed by " << loudOff << " dB when loud, " << quietOff << " dB when quiet; shown and heard differ by " << shownOff
                  << " dB; attack 10 / 100 ms takes " << a1 << " / " << a2 << " ms, release 100 / 1000 ms " << r1 << " / " << r2 << " ms" << std::endl;
        test::check (loudOff < 0.6f && quietOff < 0.1f && shownOff < 0.1f, "the range isn't reached");
        test::check (a2 > 6.0 * a1 && a1 < 25.0 && a2 < 200.0 && r1 > 85.0 && r1 < 125.0 && r2 > 850.0 && r2 < 1150.0, "attack and release are off");
    }
});

static test::Suite eqSuite9 ("eq: automatic threshold follows the playing", []
{
    constexpr double fs = 48000.0;
    const auto sound = playing (fs, 8.0);
    Eq eq;
    EqParams p;
    p.bands[0] = band (Shape::bell, 250.0f, 0.0f, 0.8f);
    p.bands[0].dynRange = -8.0f;
    float threshold[3], work[3], most = 0.0f;
    int at = 0;
    for (float level : { 0.0f, -20.0f, 10.0f })
    {
        eq.prepare (fs, false);
        auto x = sound;
        for (auto& c : x) for (auto& v : c) v *= juce::Decibels::decibelsToGain (level);
        double sum = 0.0;
        int count = 0;
        run (eq, x, p, [&] (int pos, EqParams&) { if (pos > 48000) { sum += eq.dynamicDb (0); most = juce::jmin (most, eq.dynamicDb (0)); ++count; } });
        threshold[at] = eq.thresholdDb (0) - level;
        work[at++] = (float) (sum / count);
    }
    std::cout << "  threshold at 0 / -20 / +10 dB input: " << threshold[0] << " / " << threshold[1] << " / " << threshold[2] << " dB relative to it, average change "
              << work[0] << " / " << work[1] << " / " << work[2] << ", largest " << most << " dB of -8" << std::endl;
    test::check (std::abs (threshold[1] - threshold[0]) < 0.3f && std::abs (threshold[2] - threshold[0]) < 0.3f && std::abs (work[1] - work[0]) < 0.2f, "depends on the level");
    test::check (most < -1.0f && work[0] > -4.0f, "works all the time or never: " + juce::String (work[0]));
    p.bands[0].dynAuto = false;
    p.bands[0].threshold = -33.0f;
    auto x = sound;
    run (eq, x, p);
    test::check (std::abs (eq.thresholdDb (0) + 33.0f) < 0.01f, "shows another threshold than its own");
});

static test::Suite eqSuite10 ("eq: depth", []
{
    constexpr double fs = 48000.0;
    auto measure = [&] (float gain, float amount)
    {
        Eq eq;
        eq.prepare (fs, false);
        EqParams p;
        p.bands[1] = band (Shape::bell, 1000.0f, gain, 0.7f);
        p.bands[1].depth = amount;
        Stereo x;
        juce::Random rng (3);
        for (auto& c : x) c.resize (96000);
        for (size_t i = 0; i < 96000; ++i) x[0][i] = x[1][i] = 0.2f * (rng.nextFloat() - 0.5f);
        run (eq, x, p);
        double mid = 0.0, side = 0.0;
        for (size_t i = 24000; i < 96000; ++i) { mid += std::pow (x[0][i] + x[1][i], 2.0); side += std::pow (x[0][i] - x[1][i], 2.0); }
        return std::pair { 10.0 * std::log10 (mid + 1.0e-12), 10.0 * std::log10 (side + 1.0e-12) };
    };
    const auto [m0, s0] = measure (9.0f, 0.0f);
    const auto [m1, s1] = measure (9.0f, 100.0f);
    const auto [m2, s2] = measure (-9.0f, 0.0f);
    const auto [m3, s3] = measure (-9.0f, 100.0f);
    std::cout << "  +9 dB: middle " << m1 - m0 << " dB, sides " << s1 - m1 << " dB below it; -9 dB: the middle gets " << m3 - m2 << " dB back" << std::endl;
    test::check (s0 < m0 - 60.0 && s1 > m1 - 20.0 && s1 < m1 - 3.0, "a boost doesn't get wide");
    test::check (m1 > m0 - 4.0 && m1 < m0 + 1.0, "a boost loses its level");
    test::check (m3 > m2 + 0.5 && s3 < m3 - 60.0, "a cut doesn't leave the middle");
});

static test::Suite eqSuite11 ("eq: placement", []
{
    constexpr double fs = 48000.0;
    Eq eq;
    for (int place = 0; place < placementNames.size(); ++place)
    {
        eq.prepare (fs, false);
        EqParams p;
        p.bands[0] = band (Shape::bell, 1000.0f, 12.0f);
        p.bands[0].place = (Placement) place;
        // left and right differ by 1.3 rad, so that there is a middle and a side
        auto x = tone (fs, 0.5, 1000.0, -20.0f, 1.3);
        const auto in = x;
        run (eq, x, p);
        auto level = [&] (const Stereo& s, int what)
        {
            std::vector<float> v (s[0].size());
            for (size_t i = 0; i < v.size(); ++i) v[i] = what == 0 ? s[0][i] : what == 1 ? s[1][i] : 0.5f * (s[0][i] + (what == 2 ? 1.0f : -1.0f) * s[1][i]);
            return toneDb (v, fs, 1000.0, 0.3, 0.1);
        };
        const float l = level (x, 0) - level (in, 0), r = level (x, 1) - level (in, 1), m = level (x, 2) - level (in, 2), s = level (x, 3) - level (in, 3);
        auto is = [] (float v, float goal) { return std::abs (v - goal) < 0.05f; };
        const bool ok = place == 0 ? is (l, 12) && is (r, 12) : place == 1 ? is (l, 12) && is (r, 0) : place == 2 ? is (l, 0) && is (r, 12) : place == 3 ? is (m, 12) && is (s, 0) : is (m, 0) && is (s, 12);
        test::check (ok, placementNames[place] + " works elsewhere: " + juce::String (l) + " " + juce::String (r) + " " + juce::String (m) + " " + juce::String (s));
    }
});

//==============================================================================
static test::Suite eqSuite12 ("eq: spectral dynamics", []
{
    for (double fs : { 48000.0, 96000.0 })
    {
        Eq eq;
        eq.prepare (fs, true);
        const int latency = eq.latencySamples();
        EqParams p;
        // prepared but not needed: the input, later, bit for bit
        auto x = playing (fs, 1.0);
        const auto in = x;
        run (eq, x, p);
        bool exact = true;
        for (size_t i = (size_t) latency; i < x[0].size(); ++i) exact = exact && juce::exactlyEqual (x[0][i], in[0][i - (size_t) latency]);
        test::check (exact && latency > 0, "the delay isn't exact");

        // a loud tone in a wide band is held back, a quiet one right next to it is left alone, and nothing moves in time
        p.bands[0] = dynamic (band (Shape::bell, 1500.0f, 0.0f, 0.5f), -10.0f, -40.0f, 5.0f, 100.0f);
        p.bands[0].spectral = true;
        p.bands[0].tilt = false;
        p.bands[0].density = 100.0f;
        test::check (p.needsSpectral(), "the settings don't ask for it");
        const auto loud = tone (fs, 1.0, 1200.0, -15.0f), quiet = tone (fs, 1.0, 2100.0, -55.0f);
        for (size_t c = 0; c < 2; ++c) for (size_t i = 0; i < x[c].size(); ++i) x[c][i] = loud[c][i] + quiet[c][i];
        eq.reset();
        run (eq, x, p);
        const float held = toneDb (x[0], fs, 1200.0, 0.7, 0.25) + 15.0f, left = toneDb (x[0], fs, 2100.0, 0.7, 0.25) + 55.0f;
        const float shown = Eq::bandDb (p.bands[0], 1.0f, eq.spectralDb (0, 1200.0f), fs, 1200.0f), between = eq.spectralDb (0, 2100.0f);
        // phase of the quiet tone against the delayed input
        auto phase = [&] (const std::vector<float>& s, double offset)
        {
            std::complex<double> sum = 0.0;
            for (size_t i = (size_t) (0.7 * fs); i < (size_t) (0.9 * fs); ++i) sum += (double) s[i] * std::polar (1.0, -2.0 * st::dsp::kPi * 2100.0 * ((double) i - offset) / fs);
            return std::arg (sum);
        };
        const double moved = std::remainder (phase (x[0], latency) - phase (quiet[0], 0.0), 2.0 * st::dsp::kPi) / (2.0 * st::dsp::kPi * 2100.0) * fs;
        std::cout << "  " << fs << " Hz: latency " << latency << ", loud tone " << held << " dB (shown " << shown << "), quiet one " << left << " dB (shown " << between
                  << "), average of the band " << eq.dynamicDb (0) << " dB, timing off by " << moved << " samples" << std::endl;
        test::check (held < -6.0f && std::abs (held - shown) < 0.7f, "the loud tone isn't held back as shown: " + juce::String (held) + " / " + juce::String (shown));
        test::check (std::abs (left) < 0.5f && std::abs (between) < 0.5f, "the quiet tone is touched: " + juce::String (left));
        test::check (std::abs (moved) < 0.05, "not aligned: " + juce::String (moved));
        test::check (eq.dynamicDb (0) < -0.1f && eq.dynamicDb (0) > -10.0f && std::abs (eq.detectorDb (0) + 15.0f) < 2.0f, "the meters");

        // Density at 0: the neighbourhood reacts together
        p.bands[0].density = 0.0f;
        eq.reset();
        x = loud;
        for (size_t c = 0; c < 2; ++c) for (size_t i = 0; i < x[c].size(); ++i) x[c][i] += quiet[c][i];
        run (eq, x, p);
        test::check (eq.spectralDb (0, 1400.0f) < -2.0f, "Density 0 works on single frequencies: " + juce::String (eq.spectralDb (0, 1400.0f)));
        // Tilt: the same tone an octave above the band's frequency counts 3 dB more
        p.bands[0].density = 100.0f;
        p.bands[0].tilt = true;
        p.bands[0].freq = 600.0f;
        eq.reset();
        x = loud;
        run (eq, x, p);
        test::check (std::abs (eq.detectorDb (0) + 12.0f) < 2.0f, "Tilt: " + juce::String (eq.detectorDb (0)));

        const int before = eq.latencySamples();
        p.bands[0].spectral = false;
        run (eq, x, p);
        test::check (eq.latencySamples() == before, "the latency changes with a band");
        eq.prepare (fs, false);
        test::check (eq.latencySamples() == 0 && ! eq.isSpectral(), "latency without the spectral stage");
        // asked for but not prepared yet: the whole band reacts, nothing is lost
        p.bands[0].spectral = true;
        p.bands[0].freq = 1200.0f;
        x = loud;
        run (eq, x, p);
        test::check (toneDb (x[0], fs, 1200.0, 0.7, 0.25) + 15.0f < -6.0f, "no dynamics until it is prepared");
    }
});

static test::Suite eqSuite13 ("eq: the same sound at every sample rate", []
{
    const auto f = frequencies (50, 30.0, 15000.0);
    struct Case { juce::String name; BandParams b; float most; };
    const Case cases[] = { { "bell 100", band (Shape::bell, 100.0f, 9.0f, 1.0f), 0.1f }, { "bell 12k", band (Shape::bell, 12000.0f, 9.0f, 1.0f), 0.5f },
                           { "bell 8k cut", band (Shape::bell, 8000.0f, -9.0f, 3.0f), 0.5f }, { "high shelf 10k", band (Shape::highShelf, 10000.0f, 6.0f, 0.7f), 0.5f },
                           { "tilt 1k", band (Shape::tiltShelf, 1000.0f, 6.0f, 0.7f, 0), 0.3f }, { "low cut 80", band (Shape::lowCut, 80.0f, 0.0f, 0.7f, 3), 0.1f },
                           { "high cut 5k", band (Shape::highCut, 5000.0f, 0.0f, 0.7f, 1), 99.0f } };
    juce::String text;
    for (auto& c : cases)
    {
        float worst = 0.0f;
        for (double fs : { 44100.0, 48000.0, 96000.0 })
            for (auto hz : f) worst = juce::jmax (worst, std::abs (Eq::bandDb (c.b, 1.0f, 0.0f, fs, hz) - Eq::bandDb (c.b, 1.0f, 0.0f, 192000.0, hz)));
        text << "  " << c.name << " " << juce::String (worst, 2);
        test::check (worst < c.most, c.name + " differs between sample rates by " + juce::String (worst) + " dB");
    }
    std::cout << "  largest difference to 192 kHz up to 15 kHz:" << text << " dB" << std::endl;

    // dynamics with depth: level of the result for the same tone
    float lowest = 99.0f, highest = -99.0f;
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        Eq eq;
        eq.prepare (fs, false);
        EqParams p;
        p.bands[0] = dynamic (band (Shape::bell, 2700.0f, 3.4f, 1.1f), -5.0f, -30.0f);
        p.bands[0].depth = 35.0f;
        auto x = tone (fs, 0.6, 2500.0, -20.0f);
        run (eq, x, p);
        const float v = toneDb (x[0], fs, 2500.0, 0.4, 0.15);
        lowest = juce::jmin (lowest, v);
        highest = juce::jmax (highest, v);
    }
    std::cout << "  dynamic band with depth: " << highest - lowest << " dB between the rates" << std::endl;
    test::check (highest - lowest < 0.5f, "a dynamic band depends on the sample rate");
});

static test::Suite eqSuite14 ("eq: solo and listening to the trigger", []
{
    constexpr double fs = 48000.0;
    for (bool withSpectral : { false, true })
    {
        Eq eq;
        eq.prepare (fs, withSpectral);
        EqParams p;
        p.bands[0] = band (Shape::bell, 1000.0f, 12.0f, 2.0f);
        p.bands[1] = band (Shape::lowCut, 200.0f, 0.0f, 0.7f, 3);
        p.bands[2] = band (Shape::bell, 1000.0f, 6.0f, 2.0f);
        p.bands[2].place = Placement::left;
        auto level = [&] (int alone, bool trigger, double hz, size_t channel)
        {
            eq.reset();
            eq.soloBand = alone;
            eq.soloTrigger = trigger;
            auto x = tone (fs, 0.6, hz, -20.0f);
            run (eq, x, p);
            return toneDb (x[channel], fs, hz, 0.4, 0.15) + 20.0f;
        };
        test::check (std::abs (level (0, false, 1000.0, 0)) < 0.1f && level (0, false, 100.0, 0) < -15.0f && level (0, false, 8000.0, 0) < -15.0f, "a bell alone is its region, without its gain");
        test::check (std::abs (level (1, false, 50.0, 0)) < 0.2f && level (1, false, 2000.0, 0) < -30.0f, "a low cut alone is what it takes away");
        test::check (std::abs (level (2, true, 1000.0, 0)) < 0.1f && level (2, true, 1000.0, 1) < -60.0f, "the trigger of a band on the left is the left side");
        test::check (std::abs (level (5, false, 1000.0, 1) - level (-1, false, 1000.0, 1)) < 0.01f, "a band that isn't used can't be alone");
        eq.soloBand = -1;
    }
});

//==============================================================================
namespace
{
    /** The loudest thing in the part of the spectrum where a smoothly changing tone has nothing, dB relative to the tone. */
    float clickDb (const std::vector<float>& x, double fs, bool above, size_t from, float level)
    {
        eqdsp::Cascade<4> f;
        const auto d = eqdsp::Design::make (above ? Shape::lowCut : Shape::highCut, 8, above ? 4000.0 : 400.0, 0.7071, 0.0, fs);
        f.set (d.sections.data(), d.count, false);
        std::vector<eqdsp::Pair> y (x.size());
        for (size_t i = 0; i < x.size(); ++i) y[i] = eqdsp::Pair::both (x[i]);
        f.process (y.data(), (int) y.size());
        double most = 0.0;
        for (size_t i = from; i < y.size(); ++i) most = juce::jmax (most, std::abs (y[i].l()));
        return (float) (20.0 * std::log10 (most + 1.0e-9)) - level;
    }
}

static test::Suite eqSuiteClicks ("eq: nothing clicks when a setting jumps", []
{
    constexpr double fs = 48000.0;
    struct Case { const char* name; std::function<void (EqParams&)> setup, jump; };
    auto all = [] (EqParams& p)
    {
        p.bands[0] = band (Shape::bell, 300.0f, 9.0f, 1.0f);
        p.bands[1] = band (Shape::highShelf, 3000.0f, -6.0f, 0.7f);
    };
    auto dyn = [] (EqParams& p) { p.bands[0] = dynamic (band (Shape::bell, 300.0f, 6.0f, 0.7f), -12.0f, -30.0f, 1.0f, 50.0f); };
    const std::vector<Case> cases {
        { "band on",          all, [] (EqParams& p) { p.bands[0].on = false; } },
        { "band used",        {},  all },
        { "manual light",     all, [] (EqParams& p) { p.manualOn = false; } },
        { "EQ switch",        all, [] (EqParams& p) { p.on = false; } },
        { "scale",            all, [] (EqParams& p) { p.scale = 2.0f; } },
        { "gain",             all, [] (EqParams& p) { p.bands[0].gain = -24.0f; } },
        { "gain to 0",        all, [] (EqParams& p) { p.bands[0].gain = 0.0f; } },
        { "frequency, near",  all, [] (EqParams& p) { p.bands[0].freq = 400.0f; } },
        { "frequency, far",   all, [] (EqParams& p) { p.bands[0].freq = 9000.0f; } },
        { "Q",                all, [] (EqParams& p) { p.bands[0].q = 20.0f; } },
        { "to low cut",       all, [] (EqParams& p) { p.bands[0].shape = Shape::lowCut; } },
        { "to high cut",      all, [] (EqParams& p) { p.bands[0].shape = Shape::highCut; p.bands[0].slope = 6; } },
        { "to notch",         all, [] (EqParams& p) { p.bands[0].shape = Shape::notch; } },
        { "to tilt",          all, [] (EqParams& p) { p.bands[0].shape = Shape::tiltShelf; } },
        { "slope",            [] (EqParams& p) { p.bands[0] = band (Shape::lowCut, 250.0f, 0.0f, 0.7f, 0); }, [] (EqParams& p) { p.bands[0].slope = 6; } },
        { "to mid",           all, [] (EqParams& p) { p.bands[0].place = Placement::mid; } },
        { "to the left",      all, [] (EqParams& p) { p.bands[0].place = Placement::left; } },
        { "depth",            all, [] (EqParams& p) { p.bands[0].depth = 100.0f; } },
        { "depth off",        [all] (EqParams& p) { all (p); p.bands[0].depth = 100.0f; }, [] (EqParams& p) { p.bands[0].depth = 0.0f; } },
        { "depth, gain sign", [all] (EqParams& p) { all (p); p.bands[0].depth = 100.0f; }, [] (EqParams& p) { p.bands[0].gain = -9.0f; } },
        { "dynamics on",      dyn, [] (EqParams& p) { p.bands[0].dynOn = false; } },
        { "range",            dyn, [] (EqParams& p) { p.bands[0].dynRange = 24.0f; } },
        { "threshold",        dyn, [] (EqParams& p) { p.bands[0].threshold = -5.0f; } },
        { "auto threshold",   dyn, [] (EqParams& p) { p.bands[0].dynAuto = true; } },
        { "attack, release",  dyn, [] (EqParams& p) { p.bands[0].attackMs = 0.1f; p.bands[0].releaseMs = 5.0f; } },
        { "dynamic, far",     dyn, [] (EqParams& p) { p.bands[0].freq = 2000.0f; } },
        { "dynamic, shape",   dyn, [] (EqParams& p) { p.bands[0].shape = Shape::lowShelf; } },
        { "profile on",       {},  [] (EqParams& p) { p.profile.on = false; } },
        { "profile target",   {},  [] (EqParams& p) { p.profile.target = 5; } },
        { "Blend",            {},  [] (EqParams& p) { p.profile.blend = 0.0f; } },
        { "Smooth",           {},  [] (EqParams& p) { p.profile.smooth = 1.0f; } },
        { "a whole preset",   [all] (EqParams& p) { all (p); p.profile.target = 7; }, [dyn] (EqParams& p) { p = {}; dyn (p); p.bands[4] = band (Shape::lowCut, 120.0f, 0.0f, 1.2f, 4); p.profile.target = 2; } } };

    Eq eq;
    float worst = -200.0f;
    juce::String where, list;
    auto measure = [&] (const juce::String& name, bool withSpectral, const std::function<void (EqParams&)>& setup, const std::function<void (EqParams&)>& jump)
    {
        float most = -200.0f;
        for (bool high : { false, true })
        {
            const float level = -12.0f;
            eq.soloBand = -1;
            eq.soloTrigger = false;
            eq.prepare (fs, withSpectral);
            eq.profile.setMeasured (guitarCurve (1));
            EqParams p;
            if (setup) setup (p);
            auto x = tone (fs, 0.9, high ? 5000.0 : 200.0, level, 0.7);
            for (auto& c : x) for (size_t i = 0; i < 4800; ++i) c[i] *= (float) (0.5 - 0.5 * std::cos (st::dsp::kPi * (double) i / 4800.0));
            run (eq, x, p, [&] (int pos, EqParams& q) { if (pos == 375 * 64) jump (q); });
            for (auto& c : x) most = juce::jmax (most, clickDb (c, fs, ! high, 350 * 64, level));
        }
        list << (list.isEmpty() ? "  " : ", ") << name << " " << juce::roundToInt (most);
        if (most > worst) { worst = most; where = name; }
        test::check (most < -60.0f, name + " clicks: " + juce::String (most) + " dB");
    };
    for (auto& c : cases) measure (c.name, false, c.setup, c.jump);
    measure ("solo on", false, all, [&] (EqParams&) { eq.soloBand = 1; });
    measure ("solo off", false, [&] (EqParams& p) { all (p); eq.soloBand = 0; }, [&] (EqParams&) { eq.soloBand = -1; });
    measure ("solo another", false, [&] (EqParams& p) { all (p); eq.soloBand = 0; }, [&] (EqParams&) { eq.soloBand = 1; });
    measure ("solo to the trigger", false, [&] (EqParams& p) { dyn (p); eq.soloBand = 0; }, [&] (EqParams&) { eq.soloTrigger = true; });
    measure ("solo, far", false, [&] (EqParams& p) { all (p); eq.soloBand = 0; }, [&] (EqParams& p) { p.bands[0].freq = 8000.0f; });
    auto spec = [dyn] (EqParams& p) { dyn (p); p.bands[0].spectral = true; };
    measure ("spectral on", true, dyn, spec);
    measure ("spectral off", true, spec, dyn);
    measure ("spectral range", true, spec, [] (EqParams& p) { p.bands[0].dynRange = 12.0f; });
    measure ("spectral, far", true, spec, [] (EqParams& p) { p.bands[0].freq = 2000.0f; });
    measure ("spectral solo", true, spec, [&] (EqParams&) { eq.soloBand = 0; });
    std::cout << list << "\n  worst " << worst << " dB (" << where << ")" << std::endl;
});

static test::Suite eqSuiteStress ("eq: survives anything", []
{
    juce::Random rng (20261220);
    auto any = [&rng] (EqParams& p)
    {
        auto pick = [&rng] (float lo, float hi) { return lo + (hi - lo) * rng.nextFloat(); };
        auto& b = p.bands[(size_t) rng.nextInt (limits::numBands)];
        switch (rng.nextInt (14))
        {
            case 0:  b.used = rng.nextInt (4) != 0; b.on = rng.nextInt (4) != 0; break;
            case 1:  b.shape = (Shape) rng.nextInt (shapeNames.size()); break;
            case 2:  b.freq = (float) (20.0 * std::pow (1000.0, rng.nextDouble())); break;
            case 3:  b.gain = pick (-24.0f, 24.0f); break;
            case 4:  b.q = (float) (0.1 * std::pow (300.0, rng.nextDouble())); break;
            case 5:  b.slope = rng.nextInt (slopeNames.size()); break;
            case 6:  b.place = (Placement) rng.nextInt (placementNames.size()); break;
            case 7:  b.depth = rng.nextBool() ? 0.0f : pick (0.0f, 100.0f); break;
            case 8:  b.dynRange = pick (-24.0f, 24.0f); b.dynOn = rng.nextInt (4) != 0; b.dynAuto = rng.nextBool(); break;
            case 9:  b.threshold = pick (-80.0f, 0.0f); b.attackMs = pick (0.1f, 500.0f); b.releaseMs = pick (5.0f, 3000.0f); break;
            case 10: b.spectral = rng.nextBool(); b.density = pick (0.0f, 100.0f); b.tilt = rng.nextBool(); break;
            case 11: p.scale = pick (0.0f, 2.0f); break;
            case 12: p.profile = { rng.nextInt (4) != 0, rng.nextInt (profileNames.size()), pick (0.0f, 1.0f), pick (0.0f, 1.0f) }; break;
            default: p.on = rng.nextInt (6) != 0; p.manualOn = rng.nextInt (6) != 0; break;
        }
    };
    int notFinite = 0, stuck = 0;
    float loudest = 0.0f;
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (bool withSpectral : { false, true })
        {
            Eq eq;
            eq.prepare (fs, withSpectral);
            EqParams p;
            for (int step = 0; step < 4000; ++step)
            {
                if (step % 3 == 0) any (p);
                if (step % 500 == 10) eq.profile.setMeasured (guitarCurve (rng.nextInt (kGuitars)));
                if (step % 700 == 20) eq.profile.startAnalysis();
                if (step % 900 == 30) { eq.soloBand = rng.nextInt (10) - 1; eq.soloTrigger = rng.nextBool(); }
                if (step % 900 == 300) eq.soloBand = -1;
                if (step % 1100 == 40) eq.profile.clearMeasured();
                float l[kMaxChunk], r[kMaxChunk];
                const int n = 1 + rng.nextInt (kMaxChunk), kind = (step / 100) % 6;
                for (int i = 0; i < n; ++i)
                {
                    const float noise = rng.nextFloat() * 2.0f - 1.0f;
                    l[i] = kind == 0 ? noise : kind == 1 ? 0.0f : kind == 2 ? 1.0f : kind == 3 ? 1.0e-39f * noise : kind == 4 ? 0.1f * noise : (float) (i % 2 == 0 ? 1.0 : -1.0);
                    r[i] = kind == 5 ? -l[i] : l[i];
                }
                if (step % 250 == 77) l[rng.nextInt (n)] = std::numeric_limits<float>::quiet_NaN();
                if (step % 250 == 78) r[rng.nextInt (n)] = std::numeric_limits<float>::infinity();
                if (step % 1000 == 79) r[rng.nextInt (n)] = 1.0e38f;
                float* io[2] { l, r };
                eq.process (io, n, p);
                for (int i = 0; i < n; ++i)
                {
                    if (! std::isfinite (l[i]) || ! std::isfinite (r[i])) ++notFinite;
                    else if (step % 1000 < 79 || step % 1000 > 400) loudest = juce::jmax (loudest, std::abs (l[i]), std::abs (r[i]));
                }
                for (int b = 0; b < limits::numBands; ++b)
                    if (! std::isfinite (eq.dynamicDb (b) + eq.detectorDb (b) + eq.thresholdDb (b) + eq.spectralDb (b, 1000.0f))) ++notFinite;
            }
            // afterwards it works like a new one
            eq.soloBand = -1;
            eq.profile.cancelAnalysis();
            eq.profile.setMeasured (guitarCurve (1));
            Eq fresh;
            fresh.prepare (fs, withSpectral);
            fresh.profile.setMeasured (guitarCurve (1));
            p = withProfile (2, 0.8f, 0.3f);
            p.bands[0] = band (Shape::bell, 700.0f, 5.0f, 2.0f);
            p.bands[0].depth = 40.0f;
            p.bands[6] = band (Shape::lowCut, 90.0f, 0.0f, 0.7f, 3);
            auto x = playing (fs, 1.5);
            auto y = x;
            run (eq, x, p);
            run (fresh, y, p);
            float d = 0.0f;
            for (size_t i = (size_t) (fs * 1.2); i < x[0].size(); ++i) d = juce::jmax (d, std::abs (x[0][i] - y[0][i]));
            if (d > 1.0e-4f) { ++stuck; std::cout << "  " << fs << (withSpectral ? " spectral" : "") << ": still " << d << " away from a new instance" << std::endl; }
        }
    std::cout << "  loudest sample " << loudest << std::endl;
    test::check (notFinite == 0, "values that are not numbers: " + juce::String (notFinite));
    test::check (stuck == 0, "something stays in the filters");
    test::check (loudest < 1.0e5f, "runs away: " + juce::String (loudest));
});

static test::Suite eqSuiteBlocks ("eq: chunk sizes", []
{
    // the size of the chunks doesn't change the sound
    constexpr double fs = 48000.0;
    auto p = withProfile (1, 0.8f, 0.3f);
    p.bands[0] = band (Shape::bell, 700.0f, 5.0f, 2.0f);
    p.bands[1] = dynamic (band (Shape::bell, 2500.0f, 3.0f, 1.0f), -8.0f, -30.0f, 5.0f, 80.0f);
    Stereo out[3];
    int at = 0;
    for (int chunk : { 64, 32, 7 })
    {
        Eq eq;
        eq.prepare (fs, false);
        eq.profile.setMeasured (guitarCurve (1));
        out[at] = playing (fs, 1.0);
        run (eq, out[at++], p, {}, chunk);
    }
    float d = 0.0f;
    for (int k = 1; k < 3; ++k) for (size_t i = 0; i < out[0][0].size(); ++i) d = juce::jmax (d, std::abs (out[k][0][i] - out[0][0][i]));
    std::cout << "  largest difference between chunks of 64, 32 and 7 samples: " << juce::Decibels::gainToDecibels (d) << " dBFS" << std::endl;
    test::check (d < 0.005f, "depends on the chunk size: " + juce::String (d));
});

static test::Suite eqSuiteCpu ("eq: cpu", []
{
    constexpr double fs = 48000.0;
    const auto sound = playing (fs, 4.0);
    auto cost = [&] (const char* name, bool withSpectral, bool profile, bool analysing, EqParams p, bool moving = false)
    {
        double best = 1.0e9;
        for (int round = 0; round < 3; ++round)
        {
            Eq eq;
            eq.prepare (fs, withSpectral);
            if (profile) eq.profile.setMeasured (guitarCurve (0));
            if (analysing) eq.profile.startAnalysis();
            auto x = sound;
            const auto start = juce::Time::getHighResolutionTicks();
            run (eq, x, p, [&] (int pos, EqParams& q)
            {
                if (! moving) return;
                q.profile.blend = 0.5f + 0.4f * (float) std::sin (pos * 0.0002);
                for (auto& b : q.bands) if (b.used) b.freq *= pos % 8192 < 4096 ? 1.002f : 1.0f / 1.002f;
            });
            best = juce::jmin (best, juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start));
        }
        const double percent = 100.0 * best / 4.0;
        std::cout << "  " << name << ": " << juce::String (percent, 3) << " % of one core" << std::endl;
        return percent;
    };
    const double idle = cost ("nothing to do", false, false, false, {});
    auto p = withProfile (3, 0.7f, 0.4f);
    p.bands[0] = band (Shape::lowCut, 72.0f, 0.0f, 0.8f);
    p.bands[1] = band (Shape::bell, 128.0f, 2.2f, 1.4f);
    p.bands[2] = band (Shape::bell, 430.0f, -2.4f, 1.2f);
    p.bands[3] = band (Shape::bell, 2700.0f, 3.4f, 1.1f);
    p.bands[3].dynRange = -5.0f;
    p.bands[3].depth = 35.0f;
    p.bands[4] = band (Shape::highShelf, 11000.0f, 1.6f, 0.7f);
    auto onlyProfile = withProfile (3, 0.7f, 0.4f);
    cost ("profile alone", false, true, false, onlyProfile);
    const double design = cost ("profile and 5 bands, one dynamic with depth", false, true, false, p);
    cost ("the same while everything moves", false, true, false, p, true);
    cost ("the same while it listens", false, true, true, p);
    p.bands[3].spectral = true;
    const double withSpectral = cost ("the same, the dynamic band spectral", true, true, false, p);
   #if ! JUCE_DEBUG
    // generous: the machine may be busy with other things
    test::check (idle < 0.1 && design < 3.0 && withSpectral < 6.0, "too expensive");
   #endif

    // what a display asks for in a frame: 600 points of every curve
    float sum = 0.0f;
    const auto f = frequencies (600, 20.0, 20000.0);
    const auto measured = guitarCurve (0);
    const auto start = juce::Time::getHighResolutionTicks();
    for (int frame = 0; frame < 20; ++frame)
        for (auto hz : f)
        {
            sum += Profile::appliedDb (measured, true, p.profile, hz) + Profile::rawDb (measured, 3, hz);
            for (int b = 0; b < 5; ++b) sum += Eq::bandDb (p.bands[(size_t) b], 1.0f, b == 3 ? -2.3f : 0.0f, fs, hz);
        }
    const double ms = 1000.0 * juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start) / 20.0;
    std::cout << "  all curves of the display, 600 points each: " << juce::String (ms, 3) << " ms per frame" << std::endl;
    test::check (std::isfinite (sum) && ms < 3.0, "the curves are too slow for the display");
});

namespace
{
    /** Fingerpicking: one string at a time, arpeggios over four chords, every note a little louder or softer. */
    Stereo fingerpicked (double fs, double seconds, int seed)
    {
        juce::Random rng (seed);
        static constexpr int chords[4][6] = { { 40, 47, 52, 56, 59, 64 }, { 45, 45, 52, 57, 61, 64 }, { 38, 45, 50, 57, 62, 66 }, { 43, 47, 50, 55, 59, 67 } };
        static constexpr int pattern[8] = { 0, 3, 4, 5, 2, 4, 3, 5 };
        Stereo x;
        for (auto& c : x) c.assign ((size_t) (fs * seconds), 0.0f);
        const auto step = (size_t) (fs * 0.18);
        for (size_t start = 0, note = 0; start < x[0].size(); start += step, ++note)
        {
            const int string = pattern[note % 8];
            const double hz = 440.0 * std::exp2 ((chords[(note / 16) % 4][string] - 69.0) / 12.0);
            const int length = (int) (fs / hz);
            std::vector<float> line ((size_t) length);
            const float strength = 0.25f * juce::Decibels::decibelsToGain (rng.nextFloat() * 10.0f - 5.0f);
            float lp = 0.0f, last = 0.0f;
            for (auto& v : line) { lp += 0.3f * ((rng.nextFloat() * 2.0f - 1.0f) - lp); v = strength * lp; }
            const float decay = (float) std::pow (0.001, 1.0 / (hz * 2.5));
            for (size_t i = start, k = 0; i < juce::jmin (x[0].size(), start + (size_t) (fs * 2.5)); ++i, k = (k + 1) % (size_t) length)
            {
                const float v = line[k];
                line[k] = decay * 0.5f * (v + last);
                last = v;
                x[0][i] += v;
            }
        }
        x[1] = x[0];
        return x;
    }

    /** As a microphone in a room might hear it: brighter, the left a moment later, some noise of the room. */
    Stereo throughMic (Stereo x, double fs)
    {
        juce::Random rng (2);
        st::dsp::Biquad bright;
        bright.prepare (2);
        bright.setParameters (st::dsp::BiquadType::highShelf, fs, 3000.0, 0.7071, 6.0);
        for (size_t c = 0; c < 2; ++c)
            for (auto& v : x[c]) v = bright.processSample ((int) c, v) + 0.0003f * (rng.nextFloat() * 2.0f - 1.0f);
        std::rotate (x[1].begin(), x[1].end() - 30, x[1].end());
        return x;
    }
}

static test::Suite eqSuitePlaying ("eq: analysis of fingerpicking and a microphone", []
{
    constexpr double fs = 48000.0;
    const auto picked = fingerpicked (fs, 9.6, 3);
    Eq eq;
    eq.prepare (fs, false);
    ProfileCurve plain, loud, mic, strum, strumMic;
    const double seconds = analyse (eq, fs, picked, 1.0f, plain);
    analyse (eq, fs, picked, 4.0f, loud);
    analyse (eq, fs, throughMic (picked, fs), 1.0f, mic);
    analyse (eq, fs, playing (fs, 9.6), 1.0f, strum);
    analyse (eq, fs, throughMic (playing (fs, 9.6), fs), 1.0f, strumMic);
    // what the microphone adds has to show up, as a difference, as it is
    auto shelf = [] (int b) { return 20.0f * std::log10 ((float) st::dsp::BiquadCoeffs::design (st::dsp::BiquadType::highShelf, 48000.0, 3000.0, 0.7071, 6.0).magnitude (profilebands::freq (b), 48000.0)); };
    float picking = 0.0f, strumming = 0.0f;
    for (int b = 6; b < 24; ++b)
    {
        picking = juce::jmax (picking, std::abs ((mic[(size_t) b] - mic[10]) - (plain[(size_t) b] - plain[10]) - (shelf (b) - shelf (10))));
        strumming = juce::jmax (strumming, std::abs ((strumMic[(size_t) b] - strumMic[10]) - (strum[(size_t) b] - strum[10]) - (shelf (b) - shelf (10))));
    }
    std::cout << "  fingerpicking takes " << seconds << " s; 12 dB louder changes it by " << largest (plain, loud) << " dB; a microphone's +6 dB above 3 kHz is read within "
              << picking << " dB (picked) and " << strumming << " dB (strummed)" << std::endl;
    test::check (seconds > 9.0 && seconds < 20.0, "fingerpicking takes " + juce::String (seconds) + " s");
    test::check (largest (plain, loud) < 0.2f, "depends on the level");
    test::check (picking < 1.0f && strumming < 1.0f, "doesn't hear what the microphone does");
});

static test::Suite eqSuitePlugin ("eq: in the plug-in", []
{
    StAgProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    test::designState (p);
    auto& eq = p.getEngine().eq;
    eq.profile.startAnalysis();
    test::runGuitar (p, 60);
    const float heard = eq.profile.progress();
    test::check (eq.profile.isAnalysing() && heard > 0.03f && heard < 0.1f, "the analysis in the plug-in: " + juce::String (heard));
    juce::AudioBuffer<float> b (2, 512);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    bool finite = true;
    for (int k = 0; k < 40; ++k)
    {
        TestGuitar g;
        g.render (b, 48000.0);
        p.processBlock (b, midi);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) { finite = finite && std::isfinite (b.getSample (c, i)); peak = juce::jmax (peak, std::abs (b.getSample (c, i))); }
    }
    test::check (finite && peak > 0.01f && peak < 4.0f, "the design's sound: peak " + juce::String (peak));
    test::check (std::abs (eq.dynamicDb (3)) < 5.01f && eq.detectorDb (3) > -100.0f, "the dynamic band of the design doesn't listen");
});
