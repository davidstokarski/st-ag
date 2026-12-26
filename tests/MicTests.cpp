#include "Harness.h"
#include "Guitar.h"

using namespace stag;

namespace
{
/** STAG_MIC_DUMP=<folder>: the suite "mics: dump" writes curves (csv) and renders (wav) there to look at. */
juce::File dumpFolder()
{
    const auto path = juce::SystemStats::getEnvironmentVariable ("STAG_MIC_DUMP", {});
    return path.isEmpty() ? juce::File() : juce::File (path);
}

using Buffer = juce::AudioBuffer<float>;

/** The same signal in both channels. */
Buffer both (const std::vector<float>& x)
{
    Buffer b (2, (int) x.size());
    for (int c = 0; c < 2; ++c) std::copy (x.begin(), x.end(), b.getWritePointer (c));
    return b;
}

/** Runs any of the parts over a buffer in chunks. */
template <typename F> void chunks (Buffer& b, F&& f, int size = kMaxChunk)
{
    for (int i = 0; i < b.getNumSamples(); i += size)
    {
        float* x[2] { b.getWritePointer (0, i), b.getWritePointer (1, i) };
        f (x, juce::jmin (size, b.getNumSamples() - i), i);
    }
}

/** The factory settings, switched on. */
MicsParams factoryMics()
{
    MicsParams p;
    p.on = true;
    p.mics[0] = { true, MicModel::small84, 1.1f, -0.129f, 24.0f, 15.0f, 0.0f, 0.2f };
    p.mics[1] = { true, MicModel::ribbon121, 0.17f, 0.19f, 40.0f, -10.0f, -3.0f, -0.25f };
    return p;
}
/** One mic in the middle, nothing of the pickup. */
MicsParams oneMic (MicParams m)
{
    auto p = factoryMics();
    p.blend = 1.0f;
    p.mics[0] = m;
    p.mics[0].pan = 0.0f;
    p.mics[1].on = false;
    return p;
}
MicParams place (MicModel model, float x, float y, float cm, float angle = 0.0f) { return { true, model, x, y, cm, angle, 0.0f, 0.0f }; }

void useMics (Buffer& b, double fs, const MicsParams& p, int size = kMaxChunk)
{
    VirtualMics v;
    v.setOffline (true);
    v.prepare (fs, p);
    chunks (b, [&] (float* const* x, int n, int) { v.process (x, n, p); }, size);
}

/** What the mics make of one sample (small enough to leave the dynamic part alone). */
Buffer impulse (double fs, const MicsParams& p, double seconds = 0.4)
{
    Buffer b (2, (int) (fs * seconds));
    b.clear();
    b.setSample (0, 0, 1.0e-4f);
    b.setSample (1, 0, 1.0e-4f);
    useMics (b, fs, p);
    b.applyGain (1.0e4f);
    return b;
}

/** Power spectrum of one channel, averaged over bands of `octaves`, in dB. */
struct Spectrum
{
    std::vector<double> sums;
    double hzPerBin = 1.0;
    Spectrum (const Buffer& b, int channel, double fs, int from = 0, int length = -1, bool window = false)
    {
        if (length < 0) length = b.getNumSamples() - from;
        const int order = (int) std::ceil (std::log2 ((double) length)) + 1, size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> w ((size_t) size * 2, 0.0f);
        for (int i = 0; i < length; ++i)
            w[(size_t) i] = b.getSample (channel, from + i) * (window ? 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) length) : 1.0f);
        fft.performRealOnlyForwardTransform (w.data(), true);
        sums.assign ((size_t) size / 2 + 2, 0.0);
        for (int k = 0; k <= size / 2; ++k) sums[(size_t) k + 1] = sums[(size_t) k] + juce::square ((double) w[(size_t) (2 * k)]) + juce::square ((double) w[(size_t) (2 * k + 1)]);
        hzPerBin = fs / size;
    }
    double power (double low, double high) const
    {
        const auto a = (size_t) juce::jlimit (0.0, (double) sums.size() - 2.0, std::round (low / hzPerBin)), b = (size_t) juce::jlimit (0.0, (double) sums.size() - 2.0, std::round (high / hzPerBin));
        return (sums[b + 1] - sums[a]) / (double) (b - a + 1);
    }
    double db (double hz, double octaves) const { return 10.0 * std::log10 (power (hz * std::exp2 (-0.5 * octaves), hz * std::exp2 (0.5 * octaves)) + 1.0e-30); }
};

/** Plucked strings as an undersaddle pickup gives them: stiff strings with decaying partials, the honk around 2 kHz, and the
    quack that grows with the attack. Every pluck can be placed freely. */
struct PickupGuitar
{
    double fs;
    std::vector<float> clean, quack;
    juce::Random rng { 5 };
    double inharmonicity = 6.0e-5;
    PickupGuitar (double sampleRate, double seconds) : fs (sampleRate), clean ((size_t) (sampleRate * seconds), 0.0f), quack (clean) {}

    void pluck (double at, double hz, double strength, double seconds = 3.0, double position = 0.18)
    {
        const auto start = (size_t) (at * fs);
        for (int n = 1; n <= 90; ++n)
        {
            const double f = hz * n * std::sqrt (1.0 + inharmonicity * n * n);
            if (f > juce::jmin (14000.0, fs * 0.45)) break;
            const double soft = 1.0 / (1.0 + std::pow (f / (4000.0 + 12000.0 * strength), 2.0));
            const double a = strength * 0.5 * std::sin (juce::MathConstants<double>::pi * n * position) / std::pow (n, 0.55) * soft;
            const double t60 = seconds / (1.0 + std::pow (f / 2200.0, 1.1));
            const auto turn = std::polar (std::pow (0.001, 1.0 / (t60 * fs)), juce::MathConstants<double>::twoPi * f / fs);
            std::complex<double> z = a * std::polar (1.0, rng.nextDouble() * 0.6 - 1.5);
            for (size_t i = start; i < clean.size(); ++i)
            {
                const double in = juce::jmin (1.0, (double) (i - start) / (0.0008 * fs));
                clean[i] += (float) (z.real() * in);
                z *= turn;
                if (std::norm (z) < 1.0e-14) break;
            }
        }
        for (size_t i = start; i < juce::jmin (clean.size(), start + (size_t) (0.12 * fs)); ++i)
            quack[i] += (float) (1.6 * strength * strength * (rng.nextDouble() * 2.0 - 1.0) * std::exp (-(double) (i - start) / (0.018 * fs)));
    }
    Buffer sound (bool honk = true, double hissDb = -80.0)
    {
        st::dsp::Biquad a, b;
        a.prepare (1);
        b.prepare (1);
        a.setParameters (st::dsp::BiquadType::peak, fs, 1900.0, 0.9, honk ? 7.0 : 0.0);
        b.setParameters (st::dsp::BiquadType::bandPass, fs, 2200.0, 1.2);
        std::vector<float> y (clean.size());
        const float hiss = (float) std::pow (10.0, hissDb / 20.0);
        for (size_t i = 0; i < y.size(); ++i)
            y[i] = a.processSample (0, clean[i]) + (honk ? b.processSample (0, quack[i]) : 0.0f) + hiss * (rng.nextFloat() * 2.0f - 1.0f);
        return both (y);
    }
};

/** Chords picked and strummed, hard and soft. */
Buffer pickupSound (double fs, double seconds)
{
    PickupGuitar g (fs, seconds);
    const double chords[3][6] = { { 82.4, 123.5, 164.8, 207.7, 246.9, 329.6 }, { 98.0, 123.5, 146.8, 196.0, 246.9, 392.0 }, { 110.0, 110.0, 164.8, 220.0, 277.2, 329.6 } };
    int k = 0;
    for (double t = 0.02; t < seconds - 0.1; t += 0.45, ++k)
        for (int s = 0; s < 6; ++s) g.pluck (t + s * 0.011, chords[k % 3][s], k % 2 == 0 ? 0.22 : 0.10, 2.0);
    return g.sound();
}

/** Loudness with the K curve, over the whole buffer (dB). */
double loudness (const Buffer& b, double fs, int from = 0)
{
    double sum = 0.0;
    for (int c = 0; c < 2; ++c)
    {
        st::dsp::Biquad shelf, cut;
        shelf.prepare (1);
        cut.prepare (1);
        shelf.setParameters (st::dsp::BiquadType::highShelf, fs, 1680.0, 0.7071, 4.0);
        cut.setParameters (st::dsp::BiquadType::highPass, fs, 38.0, 0.5);
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (const double v = cut.processSample (0, shelf.processSample (0, b.getSample (c, i))); i >= from) sum += v * v;
    }
    return 10.0 * std::log10 (sum / juce::jmax (1, b.getNumSamples() - from) + 1.0e-20);
}

Buffer guitarSound (double fs, double seconds, int seed = 11)
{
    TestGuitar g (seed);
    Buffer b (2, (int) (fs * seconds));
    g.render (b, fs);
    return b;
}

void writeWav (const juce::File& f, const Buffer& b, double fs)
{
    f.deleteFile();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
    if (auto w = format.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (fs).withNumChannels (2).withBitsPerSample (24)))
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}
}

static test::Suite micLatency ("mics: no latency and off is off", []
{
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        auto p = factoryMics();
        p.blend = 1.0f;
        const auto b = impulse (fs, p, 0.15);
        for (int c = 0; c < 2; ++c)
        {
            float top = 0.0f;
            for (int i = 0; i < b.getNumSamples(); ++i) top = juce::jmax (top, std::abs (b.getSample (c, i)));
            // at high rates there is nothing above 20 kHz that could jump within one sample
            float start = 0.0f;
            for (int i = 0; i <= (int) (fs / 48000.0); ++i) start = juce::jmax (start, std::abs (b.getSample (c, i)));
            test::check (std::abs (b.getSample (c, 0)) > 0.02f * top && start > 0.3f * top, "the mics answer at sample 0 at " + juce::String (fs) + ": " + juce::String (b.getSample (c, 0) / top, 3) + " and " + juce::String (start / top, 3) + " of the peak");
        }

        // blend 0 and off: bit for bit
        const auto in = guitarSound (fs, 0.5);
        p.blend = 0.0f;
        for (int k = 0; k < 2; ++k)
        {
            auto out = in;
            useMics (out, fs, p);
            int wrong = 0;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < in.getNumSamples(); ++i) wrong += juce::exactlyEqual (in.getSample (c, i), out.getSample (c, i)) ? 0 : 1;
            test::check (wrong == 0, juce::String (k == 0 ? "blend 0" : "off") + " changes samples: " + juce::String (wrong));
            p.blend = 0.7f;
            p.on = false;
        }
        // both mics off: the pickup stays
        p.on = true;
        for (auto& m : p.mics) m.on = false;
        auto out = in;
        useMics (out, fs, p);
        float most = 0.0f;
        for (int i = 0; i < in.getNumSamples(); ++i) most = juce::jmax (most, std::abs (in.getSample (0, i) - out.getSample (0, i)));
        test::check (most <= 0.0f, "no mic on is not the pickup: " + juce::String (most));
    }
});

static test::Suite micStereo ("mics: stereo input and the level of each mic", []
{
    const double fs = 48000.0;
    // a stereo pickup: the mics hear its middle, the pickup part keeps its sides
    auto stereo = guitarSound (fs, 1.0);
    const auto other = guitarSound (fs, 1.0, 5);
    for (int i = 0; i < stereo.getNumSamples(); ++i) stereo.setSample (1, i, 0.6f * stereo.getSample (1, i) + 0.5f * other.getSample (0, i));
    auto middle = stereo;
    for (int i = 0; i < middle.getNumSamples(); ++i)
    {
        const float m = 0.5f * (stereo.getSample (0, i) + stereo.getSample (1, i));
        middle.setSample (0, i, m);
        middle.setSample (1, i, m);
    }
    for (float blend : { 1.0f, 0.4f })
    {
        auto p = factoryMics();
        p.blend = blend;
        auto a = stereo, b = middle;
        useMics (a, fs, p);
        useMics (b, fs, p);
        // what is left is the pickup's sides, scaled by the pickup's share and nothing else
        double most = 0.0, sides = 0.0, gain = 0.0, weight = 0.0;
        for (int c = 0; c < 2; ++c)
            for (int i = 4800; i < a.getNumSamples(); ++i)
            {
                const double side = stereo.getSample (c, i) - middle.getSample (c, i), d = a.getSample (c, i) - b.getSample (c, i);
                gain += d * side;
                weight += side * side;
                sides = juce::jmax (sides, std::abs (side));
            }
        gain /= juce::jmax (1.0e-20, weight);
        for (int c = 0; c < 2; ++c)
            for (int i = 4800; i < a.getNumSamples(); ++i)
                most = juce::jmax (most, std::abs ((a.getSample (c, i) - b.getSample (c, i)) - gain * (stereo.getSample (c, i) - middle.getSample (c, i))));
        std::cout << "  blend " << blend << ": the sides come through at " << juce::String (gain, 3) << ", anything else " << juce::String (juce::Decibels::gainToDecibels ((float) (most / sides) + 1.0e-9f), 1) << " dB" << std::endl;
        test::check (most < 1.0e-4 * sides, "the mics hear more than the middle at blend " + juce::String (blend));
        test::check (blend > 0.9f ? std::abs (gain) < 1.0e-4 : gain > 0.2, "the pickup's sides at blend " + juce::String (blend) + ": " + juce::String (gain, 3));
    }

    // each mic's level for the rings: the louder mic shows more, a mic that is off shows nothing
    auto p = factoryMics();
    p.blend = 1.0f;
    p.mics[1].levelDb = -12.0f;
    VirtualMics v;
    v.prepare (fs, p);
    auto b = stereo;
    float rings[2] {};
    chunks (b, [&] (float* const* x, int n, int) { v.process (x, n, p); for (int m = 0; m < 2; ++m) rings[m] = juce::jmax (rings[m], v.peaks[(size_t) m].read()); });
    p.mics[1].on = false;
    { auto fade = stereo; chunks (fade, [&] (float* const* x, int n, int) { v.process (x, n, p); }); }      // let it fade
    for (auto& r : v.peaks) r.read();
    auto c = stereo;
    float off = 0.0f;
    chunks (c, [&] (float* const* x, int n, int) { v.process (x, n, p); off = juce::jmax (off, v.peaks[1].read()); });
    std::cout << "  rings: " << juce::String (juce::Decibels::gainToDecibels (rings[0]), 1) << " and " << juce::String (juce::Decibels::gainToDecibels (rings[1]), 1) << " dB, a mic that is off " << juce::String (off, 6) << std::endl;
    test::check (rings[0] > 0.01f && rings[1] > 0.0f && rings[0] > 2.0f * rings[1], "the rings don't follow the levels");
    test::check (off < 1.0e-6f, "a mic that is off still shows " + juce::String (off));
});

static test::Suite micBlend ("mics: loudness and phase over the blend", []
{
    const double fs = 48000.0;
    const Buffer sounds[] = { guitarSound (fs, 5.0), pickupSound (fs, 4.0) };
    const char* names[] = { "test guitar", "pickup guitar" };
    auto close = factoryMics();                        // both close to each other at the sound hole, the worst case for level
    close.mics[0] = place (MicModel::large87, 0.665f, 0.05f, 15.0f);
    close.mics[1] = place (MicModel::tube67, 0.6f, -0.05f, 10.0f);
    auto spread = factoryMics();
    spread.mics[0] = place (MicModel::small451, 0.256f, 0.0f, 12.0f, 30.0f);
    spread.mics[0].pan = -1.0f;
    spread.mics[1] = place (MicModel::dynamic57, 1.5f, 0.1f, 60.0f, -40.0f);
    spread.mics[1].pan = 1.0f;
    auto one = factoryMics();
    one.mics[1].on = false;
    int setup = 0;
    for (auto& settings : { factoryMics(), close, spread, one })
    {
        ++setup;
        for (int s = 0; s < 2; ++s)
        {
            const double before = loudness (sounds[s], fs, 24000);
            double lowest = 100.0, highest = -100.0;
            juce::String values;
            for (int k = 0; k <= 10; k += setup == 1 ? 1 : 5)
            {
                auto p = settings;
                p.blend = (float) k / 10.0f;
                auto b = sounds[s];
                useMics (b, fs, p);
                const double d = loudness (b, fs, 24000) - before;
                lowest = juce::jmin (lowest, d);
                highest = juce::jmax (highest, d);
                values << juce::String (d, 2) << " ";
            }
            std::cout << "  setup " << setup << ", " << names[s] << ": " << values << "dB" << std::endl;
            if (setup == 1) test::check (highest < 1.5 && lowest > -1.5, "loudness over the blend, " + juce::String (names[s]) + ": " + juce::String (lowest, 2) + " .. " + juce::String (highest, 2) + " dB");
            else test::check (highest < 4.5 && lowest > -4.5, "loudness of setup " + juce::String (setup) + ": " + juce::String (lowest, 2) + " .. " + juce::String (highest, 2) + " dB");
        }
        // nowhere hollow: in every third of an octave a mix holds about what pickup and mics hold on average
        for (bool align : { true, false })
        {
            auto p = settings;
            p.align = align;
            p.blend = 1.0f;
            const auto wet = impulse (fs, p);
            double worst = 0.0, where = 0.0;
            for (float blend : { 0.3f, 0.5f, 0.7f })
            {
                p.blend = blend;
                const auto mixed = impulse (fs, p);
                for (int c = 0; c < 2; ++c)
                {
                    const Spectrum w (wet, c, fs), m (mixed, c, fs);
                    for (double hz = 80.0; hz < 12000.0; hz *= 1.26)
                        if (const double d = m.db (hz, 0.33) - (1.0 - blend) * 0.0 - blend * w.db (hz, 0.33); d < worst) { worst = d; where = hz; }
                }
            }
            std::cout << "  setup " << setup << (align ? ", aligned" : ", not aligned") << ": deepest hole " << juce::String (worst, 1) << " dB at " << juce::roundToInt (where) << " Hz" << std::endl;
            if (align) test::check (worst > (setup == 3 ? -6.0 : -3.0), "a hole in the mix: " + juce::String (worst, 1) + " dB at " + juce::String (where, 0) + " Hz");
        }
    }
});

static test::Suite micAlign ("mics: align phase", []
{
    const double fs = 48000.0;
    // time of a response against the aligned one, from the phase between 600 Hz and 3 kHz
    auto delayMs = [fs] (const Buffer& late, const Buffer& early, int c)
    {
        constexpr int order = 15, size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> a (2 * size, 0.0f), b (a);
        for (int i = 0; i < juce::jmin (size, late.getNumSamples()); ++i) { a[(size_t) i] = late.getSample (c, i); b[(size_t) i] = early.getSample (c, i); }
        fft.performRealOnlyForwardTransform (a.data(), true);
        fft.performRealOnlyForwardTransform (b.data(), true);
        auto at = [] (const std::vector<float>& v, int k) { return std::complex<double> (v[(size_t) (2 * k)], v[(size_t) (2 * k + 1)]); };
        std::complex<double> sum;                                      // phase step from bin to bin, weighted by the energy
        for (int k = (int) (600.0 * size / fs); k < (int) (3000.0 * size / fs); ++k)
            sum += (at (a, k + 1) * std::conj (at (b, k + 1))) * std::conj (at (a, k) * std::conj (at (b, k)));
        return -std::arg (sum) / juce::MathConstants<double>::twoPi * size / fs * 1000.0;
    };
    juce::Random rng (9);
    for (int round = 0; round < 6; ++round)
    {
        auto p = factoryMics();
        if (round > 0)
            for (auto& m : p.mics)
            {
                m.x = juce::jmap (rng.nextFloat(), limits::micXMin, limits::micXMax);
                m.y = juce::jmap (rng.nextFloat(), limits::micYMin, limits::micYMax);
                m.distanceCm = juce::jmap (rng.nextFloat(), limits::micNear, limits::micFar);
            }
        p.blend = 1.0f;
        p.mics[0].pan = -1.0f;                                         // one mic per side
        p.mics[1].pan = 1.0f;
        const auto together = impulse (fs, p);
        p.align = false;
        const auto real = impulse (fs, p);
        const double one = delayMs (real, together, 0), two = delayMs (real, together, 1), shown = VirtualMics::offsetMs (p);
        if (round == 0) std::cout << "  factory places: " << juce::String (one, 3) << " and " << juce::String (two, 3) << " ms, shown " << juce::String (shown, 3) << " ms" << std::endl;
        test::check (std::abs (std::abs (one - two) - shown) < 0.02, "the time taken out: " + juce::String (one - two, 3) + " ms, shown " + juce::String (shown, 3));
        test::check (one > 0.1 && two > 0.1, "the way to the mics: " + juce::String (one, 3) + ", " + juce::String (two, 3) + " ms");
    }
});

static test::Suite micModels ("mics: each microphone sounds like its curve", []
{
    const double fs = 48000.0;
    const auto reference = impulse (fs, oneMic (place (MicModel::small81, 1.1f, 0.0f, 100.0f)));
    const Spectrum r (reference, 0, fs);
    for (int m = 0; m < (int) MicModel::count; ++m)
    {
        const auto model = (MicModel) m;
        const auto b = impulse (fs, oneMic (place (model, 1.1f, 0.0f, 100.0f)));
        const Spectrum s (b, 0, fs);
        double worst = 0.0, where = 0.0, level = 0.0, n = 0.0;
        for (int pass = 0; pass < 2; ++pass)
            for (double hz = 50.0; hz < 17000.0; hz *= 1.26)
            {
                const double d = s.db (hz, 0.3) - r.db (hz, 0.3) - (VirtualMics::modelDb (model, (float) hz) - VirtualMics::modelDb (MicModel::small81, (float) hz));
                if (pass == 0) { level += d; n += 1.0; }
                else if (std::abs (d - level / n) > std::abs (worst)) { worst = d - level / n; where = hz; }
            }
        test::check (std::abs (worst) < (model == MicModel::ribbon121 ? 1.3 : 0.6), juce::String (micName (model)) + " is off its curve by " + juce::String (worst, 2) + " dB at " + juce::String (where, 0) + " Hz");
        test::check (std::abs (VirtualMics::modelDb (model, 1000.0f)) < 0.01f, "0 dB at 1 kHz");
    }

    // in any place: what is heard follows the curve in the panel
    juce::Random rng (4);
    double worst = 0.0;
    for (int k = 0; k < 12; ++k)
    {
        MicParams a = place ((MicModel) rng.nextInt ((int) MicModel::count), juce::jmap (rng.nextFloat(), limits::micXMin, limits::micXMax), juce::jmap (rng.nextFloat(), limits::micYMin, limits::micYMax),
                             juce::jmap (rng.nextFloat(), limits::micNear, 60.0f), juce::jmap (rng.nextFloat(), -90.0f, 90.0f));
        const auto b = impulse (fs, oneMic (a));
        const Spectrum s (b, 0, fs);
        double level = 0.0, n = 0.0, sum = 0.0;
        for (int pass = 0; pass < 2; ++pass)
            for (double hz = 63.0; hz < 16000.0; hz *= 2.0)
            {
                const double d = (s.db (hz, 1.0) - r.db (hz, 1.0)) - (VirtualMics::placedDb (a, (float) hz) - VirtualMics::placedDb (place (MicModel::small81, 1.1f, 0.0f, 100.0f), (float) hz));
                if (pass == 0) { level += d; n += 1.0; } else sum += juce::square (d - level / n);
            }
        worst = juce::jmax (worst, std::sqrt (sum / n));
    }
    std::cout << "  octaves against placedDb in random places: " << juce::String (worst, 2) << " dB rms at worst" << std::endl;
    test::check (worst < 2.2, "what is heard differs from placedDb by " + juce::String (worst, 2) + " dB rms");
});

static test::Suite micPlaces ("mics: places on the guitar", []
{
    const double fs = 48000.0;
    struct Bands { double boom, warm, mid, presence, air; };
    auto bands = [fs] (const MicParams& m)
    {
        const auto b = impulse (fs, oneMic (m));
        const Spectrum s (b, 0, fs);
        auto db = [&s] (double a, double c) { return 10.0 * std::log10 (s.power (a, c)); };
        const double middle = db (500.0, 1500.0);
        return Bands { db (80.0, 130.0) - middle, db (150.0, 350.0) - middle, db (400.0, 900.0) - middle, db (3000.0, 6000.0) - middle, db (7000.0, 14000.0) - middle };
    };
    const auto m = MicModel::small81;
    const auto fret = bands (place (m, 1.107f, 0.0f, 20.0f)), hole = bands (place (m, 0.665f, 0.0f, 20.0f)), bridge = bands (place (m, 0.256f, 0.0f, 20.0f)),
               bout = bands (place (m, 0.16f, 0.22f, 20.0f)), beside = bands (place (m, 0.3f, 0.6f, 20.0f)), behind = bands (place (m, -0.15f, 0.0f, 20.0f)),
               near = bands (place (m, 1.107f, 0.0f, 6.0f)), far = bands (place (m, 1.107f, 0.0f, 100.0f)), turned = bands (place (MicModel::large87, 1.107f, 0.0f, 20.0f, 80.0f)), straight = bands (place (MicModel::large87, 1.107f, 0.0f, 20.0f));
    auto line = [] (const char* name, const Bands& b) { std::cout << "  " << juce::String (name).paddedRight (' ', 12) << "boom " << juce::String (b.boom, 1) << ", warm " << juce::String (b.warm, 1) << ", mid " << juce::String (b.mid, 1)
                                                                  << ", presence " << juce::String (b.presence, 1) << ", air " << juce::String (b.air, 1) << " dB" << std::endl; };
    line ("12th fret", fret); line ("sound hole", hole); line ("bridge", bridge); line ("lower bout", bout); line ("beside", beside); line ("behind", behind); line ("12th, 6 cm", near); line ("12th, 1 m", far);
    test::check (hole.boom > fret.boom + 5.0 && hole.boom > bridge.boom + 6.0, "the sound hole booms");
    test::check (bridge.boom < fret.boom && bridge.warm < bout.warm - 1.5, "the bridge is dry");
    test::check (bout.warm > fret.warm + 2.0 && bout.air < fret.air - 2.0, "the lower bout is warm and round");
    test::check (fret.presence > bridge.presence + 0.5 && fret.presence > bout.presence + 1.5, "the 12th fret has the detail of the strings");
    test::check (beside.air < fret.air - 5.0 && behind.air < fret.air - 5.0, "beside and behind are darker");
    test::check (near.boom > far.boom + 3.0 && near.air > far.air + 2.0, "close is fuller and clearer than far");
    test::check (turned.air < straight.air - 4.0, "turned away loses treble");

    // close mics gain bass, the ribbon most
    auto gain = [] (MicModel model) { return VirtualMics::placedDb (place (model, 1.107f, 0.0f, 8.0f), 100.0f) - VirtualMics::placedDb (place (model, 1.107f, 0.0f, 100.0f), 100.0f); };
    test::check (gain (MicModel::ribbon121) > gain (MicModel::small84) + 2.0f, "the ribbon gains most bass up close: " + juce::String (gain (MicModel::ribbon121), 1) + " against " + juce::String (gain (MicModel::small84), 1) + " dB");

    // distance: at most 6 dB, and more room from afar
    const auto sound = pickupSound (fs, 3.0);
    double level[2], late[2];
    int k = 0;
    for (float cm : { 5.0f, 100.0f })
    {
        auto b = sound;
        useMics (b, fs, oneMic (place (m, 1.107f, 0.0f, cm)));
        level[k] = loudness (b, fs);
        const auto ir = impulse (fs, oneMic (place (m, 1.107f, 0.0f, cm)));
        double early = 0.0, after = 0.0;
        for (int i = 0; i < ir.getNumSamples(); ++i) (i < 144 ? early : after) += juce::square ((double) ir.getSample (0, i));
        late[k++] = 10.0 * std::log10 (after / early);
    }
    std::cout << "  5 cm to 1 m: " << juce::String (level[1] - level[0], 1) << " dB loudness, energy after 3 ms " << juce::String (late[0], 1) << " -> " << juce::String (late[1], 1) << " dB" << std::endl;
    test::check (level[0] - level[1] > 1.0 && level[0] - level[1] < 7.0, "the level falls a little with distance: " + juce::String (level[0] - level[1], 1));
    test::check (late[1] > late[0] + 3.0, "more reflections from afar");
});

static test::Suite micHonk ("mics: the honk is gone and nothing rings on", []
{
    const double fs = 48000.0;
    auto honk = [fs] (const Buffer& b, int from, int length) { const Spectrum s (b, 0, fs, from, length, true); return 10.0 * std::log10 (s.power (1200.0, 3000.0) / s.power (150.0, 600.0)); };
    auto render = [fs] (double strength)
    {
        PickupGuitar g (fs, 1.0);
        for (int k = 0; k < 4; ++k) g.pluck (0.2 + 0.003 * k, 110.0 * std::pow (2.0, k * 5.0 / 12.0), strength);
        return g.sound();
    };
    double steady[2], attack[2];
    int k = 0;
    for (double strength : { 0.06, 0.45 })
    {
        const auto dry = render (strength);
        auto wet = dry;
        auto p = factoryMics();
        p.blend = 1.0f;
        useMics (wet, fs, p);
        attack[k] = honk (wet, (int) (0.2 * fs), 2048) - honk (dry, (int) (0.2 * fs), 2048);
        steady[k++] = honk (wet, (int) (0.45 * fs), 16384) - honk (dry, (int) (0.45 * fs), 16384);
    }
    std::cout << "  1.2 - 3 kHz against the body, soft / hard: while ringing " << juce::String (steady[0], 1) << " / " << juce::String (steady[1], 1) << " dB, in the attack " << juce::String (attack[0], 1) << " / " << juce::String (attack[1], 1) << " dB" << std::endl;
    test::check (steady[0] < -6.0 && steady[1] < -6.0, "honk while ringing");
    test::check (attack[1] < attack[0] - 1.0, "a hard attack is held back more");

    for (int shape = 0; shape < (int) GuitarShape::count; ++shape)
        for (int strings = 0; strings < 3; ++strings)
        {
            auto p = factoryMics();
            p.blend = 1.0f;
            p.guitar.shape = (GuitarShape) shape;
            p.guitar.strings = (GuitarStrings) strings;
            const auto b = impulse (fs, p, 0.5);
            double all = 0.0, late = 0.0, after120 = 0.0;
            for (int i = 0; i < b.getNumSamples(); ++i) { const double e = juce::square ((double) b.getSample (0, i)); all += e; if (i > 0.12 * fs) after120 += e; if (i > 0.06 * fs) late += e; }
            test::check (10.0 * std::log10 (late / all + 1e-20) < -22.0 && 10.0 * std::log10 (after120 / all + 1e-20) < -70.0, juce::String (guitarShapeNames[shape]) + " rings too long: " + juce::String (10.0 * std::log10 (late / all), 1) + " dB after 60 ms");
        }
});

static test::Suite micRates ("mics: the same at every sample rate", []
{
    auto p = factoryMics();
    p.blend = 1.0f;
    const auto reference = impulse (48000.0, p);
    const Spectrum r (reference, 0, 48000.0);
    for (double fs : { 44100.0, 88200.0, 96000.0, 192000.0 })
    {
        const auto b = impulse (fs, p);
        const Spectrum s (b, 0, fs);
        double worst = 0.0, where = 0.0;
        for (double hz = 50.0; hz < 16000.0; hz *= 1.12)
        {
            // power per Hz: a longer transform gathers more bins, not more level
            const double d = s.db (hz, 0.17) - r.db (hz, 0.17);
            if (std::abs (d) > std::abs (worst)) { worst = d; where = hz; }
        }
        test::check (std::abs (worst) < 0.8, juce::String (fs) + " Hz differs by " + juce::String (worst, 2) + " dB at " + juce::String (where, 0) + " Hz");
    }
});

static test::Suite micMoves ("mics: moving a mic", []
{
    const double fs = 48000.0;
    // Two steady tones: what is not near them is a click. First offline, where every step is the same each time.
    auto tones = [fs] (double seconds)
    {
        Buffer b (2, (int) (fs * seconds));
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / fs;
            const float v = (float) (0.2 * std::sin (2.0 * 3.14159265358979 * 196.0 * t) + 0.1 * std::sin (2.0 * 3.14159265358979 * 587.0 * t));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        return b;
    };
    auto dirt = [fs] (const Buffer& b)                                  // loudest moment above 5 kHz against the tones, dB
    {
        double worst = 0.0;
        for (int c = 0; c < 2; ++c)
        {
            std::array<st::dsp::Biquad, 4> cut;
            for (auto& f : cut) { f.prepare (1); f.setParameters (st::dsp::BiquadType::highPass, fs, 5000.0, 0.75); }
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                float v = b.getSample (c, i);
                for (auto& f : cut) v = f.processSample (0, v);
                if (i > 4800) worst = juce::jmax (worst, (double) std::abs (v));
            }
        }
        return 20.0 * std::log10 (worst / 0.3 + 1.0e-12);
    };
    auto move = [] (MicsParams& p, double x)                            // x 0..1: across the guitar and back, everything else along
    {
        p.mics[0].x = (float) (1.1 - 1.0 * x);
        p.mics[0].distanceCm = (float) (24.0 + 50.0 * x);
        p.mics[1].y = (float) (0.19 - 0.5 * x);
        p.mics[1].angle = (float) (-10.0 + 60.0 * x);
        p.blend = (float) (0.4 + 0.6 * x);
        p.mics[1].pan = (float) (-0.25 + x);
        p.mics[0].levelDb = (float) (-6.0 * x);
    };
    auto moving = [&] (Buffer& b)
    {
        auto p = factoryMics();
        VirtualMics v;
        v.setOffline (true);
        v.prepare (fs, p);
        chunks (b, [&] (float* const* x, int n, int at) { move (p, 0.5 - 0.5 * std::cos (6.2831853 * at / fs)); v.process (x, n, p); });
    };
    auto a = tones (1.5), b = tones (1.5), still = tones (1.5);
    moving (a);
    moving (b);
    useMics (still, fs, factoryMics());
    int different = 0;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < a.getNumSamples(); ++i) different += juce::exactlyEqual (a.getSample (c, i), b.getSample (c, i)) ? 0 : 1;
    test::check (different == 0, "two bounces differ in " + juce::String (different) + " samples");
    std::cout << "  above 5 kHz: still " << juce::String (dirt (still), 1) << " dB, dragged " << juce::String (dirt (a), 1) << " dB" << std::endl;
    test::check (dirt (a) < -75.0, "clicks while moving: " + juce::String (dirt (a), 1) + " dB");

    // jumps: another microphone, another guitar, switches
    auto jumps = tones (2.0);
    {
        auto p = factoryMics();
        VirtualMics v;
        v.setOffline (true);
        v.prepare (fs, p);
        chunks (jumps, [&] (float* const* x, int n, int at)
        {
            const int k = (int) (at / (0.2 * fs));
            p.mics[0].model = k % 2 == 0 ? MicModel::small84 : MicModel::dynamic57;
            p.align = k % 3 != 1;
            p.on = k != 4 && k != 5;
            p.mics[1].on = k != 7;
            p.guitar.shape = k > 2 ? GuitarShape::parlor : GuitarShape::dreadnought;
            v.process (x, n, p);
        });
    }
    std::cout << "  jumps: " << juce::String (dirt (jumps), 1) << " dB" << std::endl;
    test::check (dirt (jumps) < -66.0, "clicks on jumps: " + juce::String (dirt (jumps), 1) + " dB");

    // live: the worker designs while the sound runs; it ends on the last setting, whatever came in between
    {
        auto p = factoryMics();
        VirtualMics v;
        v.prepare (fs, p);
        auto live = tones (1.0);
        int at64 = 0;
        chunks (live, [&] (float* const* x, int n, int at)
        {
            move (p, juce::jmin (1.0, at / (0.8 * fs)));
            v.process (x, n, p);
            if (++at64 % 8 == 0) juce::Thread::sleep (10);
        });
        test::check (dirt (live) < -75.0, "clicks while dragging live: " + juce::String (dirt (live), 1) + " dB");
        for (int k = 0; k < 60; ++k)
        {
            Buffer quiet (2, 512);
            quiet.clear();
            chunks (quiet, [&] (float* const* x, int n, int) { v.process (x, n, p); });
            juce::Thread::sleep (3);
        }
        Buffer tail (2, 19200);
        tail.clear();
        tail.setSample (0, 0, 1.0e-4f);
        tail.setSample (1, 0, 1.0e-4f);
        chunks (tail, [&] (float* const* x, int n, int) { v.process (x, n, p); });
        auto wanted = impulse (fs, p);
        float most = 0.0f;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 9600; ++i) most = juce::jmax (most, std::abs (1.0e4f * tail.getSample (c, i) - wanted.getSample (c, i)));
        test::check (most < 1.0e-3f, "ends on the last setting, off by " + juce::String (most, 6));
    }

    // off fades, then is free and exact; on again comes up without a click
    {
        auto p = factoryMics();
        VirtualMics v;
        v.setOffline (true);
        v.prepare (fs, p);
        auto b2 = tones (1.0);
        const auto in = b2;
        chunks (b2, [&] (float* const* x, int n, int at) { p.on = at < 12000 || at > 30000; v.process (x, n, p); });
        test::check (dirt (b2) < -70.0, "clicks when switching: " + juce::String (dirt (b2), 1) + " dB");
        int wrong = 0;
        for (int i = 15000; i < 30000; ++i) wrong += juce::exactlyEqual (in.getSample (0, i), b2.getSample (0, i)) ? 0 : 1;
        test::check (wrong == 0, "off is not exact: " + juce::String (wrong) + " samples");
    }
});

static test::Suite micStress ("mics: stress", []
{
    juce::Random rng (21);
    for (double fs : { 44100.0, 192000.0 })
    {
        auto p = factoryMics();
        VirtualMics v;
        v.setOffline (true);
        v.prepare (fs, p);
        float top = 0.0f;
        bool finite = true;
        for (int k = 0; k < (fs > 100000.0 ? 250 : 600); ++k)
        {
            Buffer b (2, 1 + rng.nextInt (64));
            const int kind = k / 20 % 5;                              // silence, noise, DC, next to nothing, broken samples
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < b.getNumSamples(); ++i)
                    b.setSample (c, i, kind == 0 ? 0.0f : kind == 1 ? rng.nextFloat() * 2.0f - 1.0f : kind == 2 ? 0.9f : kind == 3 ? 1.0e-38f : rng.nextInt (50) == 0 ? std::numeric_limits<float>::quiet_NaN() : 0.1f);
            if (rng.nextInt (6) == 0)
                for (auto& m : p.mics)
                    m = { rng.nextInt (5) > 0, (MicModel) rng.nextInt (8), juce::jmap (rng.nextFloat(), limits::micXMin, limits::micXMax), juce::jmap (rng.nextFloat(), limits::micYMin, limits::micYMax),
                          juce::jmap (rng.nextFloat(), limits::micNear, limits::micFar), juce::jmap (rng.nextFloat(), -90.0f, 90.0f), juce::jmap (rng.nextFloat(), -24.0f, 8.0f), rng.nextFloat() * 2.0f - 1.0f };
            if (rng.nextInt (9) == 0) { p.on = rng.nextInt (4) > 0; p.align = rng.nextBool(); p.blend = rng.nextFloat(); p.guitar.shape = (GuitarShape) rng.nextInt (5); p.guitar.strings = (GuitarStrings) rng.nextInt (3); }
            if (rng.nextInt (60) == 0) v.reset();
            float* x[2] { b.getWritePointer (0), b.getWritePointer (1) };
            v.process (x, b.getNumSamples(), p);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    if (p.on) finite = finite && std::isfinite (b.getSample (c, i));
                    if (std::isfinite (b.getSample (c, i))) top = juce::jmax (top, std::abs (b.getSample (c, i)));
                }
        }
        test::check (finite, "broken samples get through at " + juce::String (fs));
        test::check (top < 40.0f, "peak under stress at " + juce::String (fs) + ": " + juce::String (top));
    }
});

#if JUCE_MAC
#include <pthread.h>
extern "C" void (*malloc_logger) (uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t);
#endif
namespace
{
/** Counts what this thread allocates or frees while it lives (macOS). What the system calls for every allocation must not
    allocate itself: a thread_local would, the first time another thread comes by, and that call would call it again without end. */
struct MemoryWatch
{
    static inline int count = 0;
   #if JUCE_MAC
    static inline pthread_t watched {};
    static void seen (uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t) { if (pthread_equal (pthread_self(), watched) != 0) ++count; }
    MemoryWatch() { count = 0; watched = pthread_self(); malloc_logger = seen; }
    ~MemoryWatch() { malloc_logger = nullptr; }
   #endif
};

/** Percent of one core for 64-sample chunks at 48 kHz stereo (best of a few rounds: other work on the machine doesn't count). */
template <typename F> double cpuPercent (const Buffer& sound, double fs, F&& f)
{
    double best = 1.0e9;
    for (int round = 0; round < 5; ++round)
    {
        auto b = sound;
        const auto t = juce::Time::getHighResolutionTicks();
        chunks (b, f);
        best = juce::jmin (best, juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t));
    }
    return 100.0 * best / (sound.getNumSamples() / fs);
}
}

static test::Suite micCost ("mics: cost and memory", []
{
    for (double fs : { 48000.0, 192000.0 })
    {
        const auto sound = guitarSound (fs, 2.0);
        auto p = factoryMics();
        VirtualMics v;
        v.prepare (fs, p);
        const double on = cpuPercent (sound, fs, [&] (float* const* x, int n, int) { v.process (x, n, p); });
        int touched = 0;
        {
            auto b = sound;
            const MemoryWatch watch;
            chunks (b, [&] (float* const* x, int n, int at) { p.mics[0].x = 1.0f + 0.5f * (float) at / (float) b.getNumSamples(); p.on = at < 60000; v.process (x, n, p); if (at % 6400 == 0) juce::Thread::sleep (4); });
            touched = MemoryWatch::count;
        }
        p.on = false;
        const double off = cpuPercent (sound, fs, [&] (float* const* x, int n, int) { v.process (x, n, p); });
        const auto t = juce::Time::getMillisecondCounterHiRes();
        v.prepare (fs, p);
        const double prepare = juce::Time::getMillisecondCounterHiRes() - t;
        std::cout << "  " << juce::roundToInt (fs) << " Hz: " << juce::String (on, 2) << " % of a core, off " << juce::String (off, 3) << " %, prepare with design " << juce::String (prepare, 1) << " ms" << std::endl;
        test::check (touched == 0, "the audio thread touches memory " + juce::String (touched) + " times");
        test::check (on < (fs > 100000.0 ? 12.0 : 2.5), "too expensive: " + juce::String (on, 2) + " %");
    }
});

//==============================================================================
static test::Suite bodyEffect ("mics: body effect", []
{
    juce::Random rng (8);
    double worst = 0.0, where = 0.0;
    auto impulseOf = [] (double fs, const BodyParams& p)
    {
        Body body;
        body.prepare (fs);
        Buffer b (2, (int) (fs * 0.5));
        b.clear();
        b.setSample (0, 0, 1.0e-3f);                                // too small for Tame Boom
        b.setSample (1, 0, 1.0e-3f);
        chunks (b, [&] (float* const* x, int n, int) { body.process (x, n, p); });
        b.applyGain (1.0e3f);
        return b;
    };
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int k = 0; k < 6; ++k)
        {
            BodyParams p;
            p.amount = k == 0 ? 1.0f : rng.nextFloat();
            p.size = k == 0 ? 0.5f : rng.nextFloat();
            p.warmth = k == 0 ? 1.0f : rng.nextFloat() * 2.0f - 1.0f;
            p.guitar = { (GuitarShape) rng.nextInt (5), (GuitarStrings) rng.nextInt (3), GuitarStyle::strum, rng.nextInt (3) > 0 };
            const auto b = impulseOf (fs, p);
            constexpr int order = 18;
            juce::dsp::FFT fft (order);
            std::vector<float> w (2 << order, 0.0f);
            for (int i = 0; i < b.getNumSamples(); ++i) w[(size_t) i] = b.getSample (0, i);
            fft.performRealOnlyForwardTransform (w.data(), true);
            for (double hz = 25.0; hz < juce::jmin (20000.0, fs * 0.45); hz *= 1.05)
            {
                const int bin = juce::roundToInt (hz * (1 << order) / fs);
                const double db = 10.0 * std::log10 (juce::square ((double) w[(size_t) (2 * bin)]) + juce::square ((double) w[(size_t) (2 * bin + 1)]) + 1e-20);
                const double d = db - Body::responseDb (p, fs, (float) (bin * fs / (1 << order)));
                if (std::abs (d) > std::abs (worst)) { worst = d; where = hz; }
            }
        }
    std::cout << "  measured against responseDb: " << juce::String (worst, 3) << " dB at worst" << std::endl;
    test::check (std::abs (worst) < 0.5, "Body is off its curve by " + juce::String (worst, 2) + " dB at " + juce::String (where, 0) + " Hz");

    // as loud as before, on both guitars
    const double fs = 48000.0;
    const Buffer sounds[] = { guitarSound (fs, 4.0), pickupSound (fs, 4.0) };
    for (int s = 0; s < 2; ++s)
        for (int k = 0; k < 5; ++k)
        {
            BodyParams p;
            p.amount = k == 0 ? 0.5f : 1.0f;
            p.warmth = k == 2 ? 1.0f : k == 3 ? -1.0f : 0.0f;
            p.guitar.pluggedIn = k != 4;
            Body body;
            body.prepare (fs);
            auto b = sounds[s];
            chunks (b, [&] (float* const* x, int n, int) { body.process (x, n, p); });
            const double d = loudness (b, fs) - loudness (sounds[s], fs);
            std::cout << (k == 0 ? (s == 0 ? "  loudness, test guitar:" : "  loudness, pickup guitar:") : "") << " " << juce::String (d, 2) << (k == 4 ? " dB\n" : "");
            test::check (std::abs (d) < 1.5, "Body changes the loudness by " + juce::String (d, 2) + " dB (setup " + juce::String (k) + ")");
        }

    // amount 0 or off: bit for bit, even with everything else turned up
    for (int k = 0; k < 2; ++k)
    {
        BodyParams p;
        p.warmth = p.boom = p.size = 1.0f;
        p.on = k == 0;
        p.amount = k == 0 ? 0.0f : 1.0f;
        Body body;
        body.prepare (fs);
        auto b = sounds[0];
        chunks (b, [&] (float* const* x, int n, int) { body.process (x, n, p); });
        int wrong = 0;
        for (int i = 0; i < b.getNumSamples(); ++i) wrong += juce::exactlyEqual (b.getSample (0, i), sounds[0].getSample (0, i)) ? 0 : 1;
        test::check (wrong == 0, juce::String (k == 0 ? "amount 0" : "off") + " changes " + juce::String (wrong) + " samples");
    }

    // off after it ran: exact again
    {
        BodyParams p;
        p.amount = p.boom = 1.0f;
        Body body;
        body.prepare (fs);
        auto b = sounds[1];
        chunks (b, [&] (float* const* x, int n, int at) { p.on = at < 48000; body.process (x, n, p); });
        int wrong = 0;
        for (int i = 48000 * 2; i < b.getNumSamples(); ++i) wrong += juce::exactlyEqual (b.getSample (0, i), sounds[1].getSample (0, i)) ? 0 : 1;
        test::check (wrong == 0, "off after running changes " + juce::String (wrong) + " samples");
    }
});

static test::Suite bodyBoom ("mics: tame boom", []
{
    const double fs = 48000.0;
    // a bass run; the body resonates at 110 Hz, so the A booms and the others don't
    const double notes[] = { 82.4, 98.0, 110.0, 130.8, 146.8, 164.8 };
    PickupGuitar g (fs, 6.2);
    for (int k = 0; k < 6; ++k) g.pluck (0.1 + k, notes[k], 0.3, 0.9, 0.3);
    auto dry = g.sound (false);
    st::dsp::Biquad ring;
    ring.prepare (2);
    ring.setParameters (st::dsp::BiquadType::peak, fs, 110.0, 9.0, 15.0);
    for (int c = 0; c < 2; ++c) ring.process (dry.getWritePointer (c), dry.getNumSamples(), c);

    BodyParams p;
    p.amount = 0.2f;
    auto flat = dry;
    { Body body; body.prepare (fs); chunks (flat, [&] (float* const* x, int n, int) { body.process (x, n, p); }); }
    p.boom = 1.0f;
    Body body;
    body.prepare (fs);
    float deepest = 0.0f, at110 = 0.0f;
    auto wet = dry;
    chunks (wet, [&] (float* const* x, int n, int) { body.process (x, n, p); if (const float d = body.boomDb.load(); d < deepest) { deepest = d; at110 = body.boomHz.load(); } });
    juce::String line;
    for (int k = 0; k < 6; ++k)
    {
        const int from = (int) ((0.1 + k + 0.15) * fs);
        const Spectrum a (flat, 0, fs, from, 24000, true), b (wet, 0, fs, from, 24000, true);
        const double d = b.db (notes[k], 0.2) - a.db (notes[k], 0.2), above = b.db (notes[k] * 4, 0.5) - a.db (notes[k] * 4, 0.5);
        line << juce::String (notes[k], 0) << " Hz " << juce::String (d, 1) << ", ";
        if (k == 2) test::check (d < -5.0 && d > -13.0, "the booming note comes down by " + juce::String (d, 1) + " dB");
        else test::check (d > -1.6, "a note that doesn't boom loses " + juce::String (d, 1) + " dB");
        test::check (std::abs (above) < 0.8, "its overtones change by " + juce::String (above, 1) + " dB");
    }
    std::cout << "  " << line << "shown " << juce::String (deepest, 1) << " dB at " << juce::roundToInt (at110) << " Hz" << std::endl;
    test::check (deepest < -5.0f && std::abs (at110 - 110.0f) < 15.0f, "what is shown");
});

//==============================================================================
namespace
{
/** A finger sliding along a wound string: noise rings through narrow resonances whose pitch glides (the windings pass under
    the finger faster or slower), with their overtones, swelling and dying away within a fifth of a second. */
std::vector<float> squeakSound (double fs, double seconds, std::vector<double> at, double level, juce::Random& rng, double from = 2600.0, double to = 1500.0)
{
    std::vector<float> y ((size_t) (fs * seconds), 0.0f);
    for (double t0 : at)
    {
        st::dsp::Svf a, b, c;
        for (auto* f : { &a, &b, &c }) f->prepare (fs, 1);
        const int length = (int) (0.18 * fs);
        for (int i = 0; i < length && (size_t) i + (size_t) (t0 * fs) < y.size(); ++i)
        {
            const double t = i / (double) length, hz = from * std::pow (to / from, t);
            a.setParameters (st::dsp::SvfMode::bandPass, hz, 18.0);
            b.setParameters (st::dsp::SvfMode::bandPass, 2.0 * hz, 18.0);
            c.setParameters (st::dsp::SvfMode::bandPass, 3.0 * hz, 18.0);
            const float noise = (rng.nextFloat() * 2.0f - 1.0f) * (float) std::sqrt (fs / 48000.0);      // the same density at any rate
            const double env = std::sin (juce::MathConstants<double>::pi * std::pow (t, 0.6)) * (0.8 + 0.2 * std::sin (90.0 * t));
            y[(size_t) i + (size_t) (t0 * fs)] += (float) (level * env * (a.processSample (0, noise) + 0.6 * b.processSample (0, noise) + 0.3 * c.processSample (0, noise)));
        }
    }
    return y;
}

/** Picking, strumming and harmonics that ring: what Squeak must leave alone. */
Buffer squeakFreeGuitar (double fs, double seconds)
{
    PickupGuitar g (fs, seconds);
    const double notes[] = { 82.4, 110.0, 146.8, 196.0, 246.9, 329.6, 440.0, 659.3 };
    double t = 0.05;
    for (int k = 0; k < 8; ++k, t += 0.22) g.pluck (t, notes[k], k % 3 == 0 ? 0.35 : 0.12, 2.5, 0.12 + 0.03 * k);                // picked, hard and soft
    for (int k = 0; k < 3; ++k, t += 0.4) for (int s = 0; s < 6; ++s) g.pluck (t + 0.012 * s, notes[s], 0.25, 2.0);        // strums
    for (int k = 0; k < 3; ++k, t += 0.5) g.pluck (t, notes[k] * 2.0, 0.08, 3.0, 0.5);                                       // harmonics: only even partials
    return g.sound();
}
}

static test::Suite squeakTest ("mics: squeak", []
{
    for (double fs : { 48000.0, 96000.0 })
    {
        // plucks and strums alone; then the same kind of playing with a slide to each next chord, while the last one still rings
        const auto plucks = squeakFreeGuitar (fs, 5.2);
        const double seconds = 5.0;
        PickupGuitar g (fs, seconds);
        const double chords[2][6] = { { 82.4, 123.5, 164.8, 207.7, 246.9, 329.6 }, { 110.0, 164.8, 220.0, 277.2, 329.6, 440.0 } };
        std::vector<double> times;
        for (int k = 0; k < 6; ++k)
        {
            const double t = 0.05 + 0.8 * k;
            if (k % 2 == 0) for (int s = 0; s < 6; ++s) g.pluck (t + 0.011 * s, chords[k / 2 % 2][s], 0.2, 2.0);
            else g.pluck (t, chords[k / 2 % 2][k % 6], 0.25, 2.0);
            times.push_back (t + 0.45);
        }
        const auto played = g.sound();
        juce::Random rng (3);
        const auto squeaks = squeakSound (fs, seconds, times, 0.5, rng, 3000.0, 1700.0);
        auto withSqueaks = played;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < played.getNumSamples(); ++i) withSqueaks.addSample (c, i, squeaks[(size_t) i]);
        if (fs < 50000.0) std::cout << "  peaks: playing " << juce::String (juce::Decibels::gainToDecibels (played.getMagnitude (0, 0, played.getNumSamples())), 1) << " dB, squeaks " << juce::String (juce::Decibels::gainToDecibels (both (squeaks).getMagnitude (0, 0, played.getNumSamples())), 1) << " dB" << std::endl;

        auto run = [fs] (Buffer b, float amount, float sense = 0.5f, bool listen = false, GuitarInfo guitar = {})
        {
            SqueakParams p;
            p.amount = amount;
            p.sense = sense;
            p.listen = listen;
            p.guitar = guitar;
            Squeak s;
            s.prepare (fs);
            chunks (b, [&] (float* const* x, int n, int) { s.process (x, n, p); });
            return b;
        };
        // plucks alone: within half a dB, also right after each attack
        const auto same = run (plucks, 1.0f, 1.0f);
        double worst = 0.0, where = 0.0;
        for (int from = 0; from + 2048 < plucks.getNumSamples(); from += 1024)
        {
            const Spectrum a (plucks, 0, fs, from, 2048, true), b (same, 0, fs, from, 2048, true);
            const double level = 10.0 * std::log10 (a.power (100.0, 12000.0) + 1e-20);
            for (double hz = 1600.0; hz < 9000.0; hz *= 1.26)
                if (10.0 * std::log10 (a.power (hz / 1.12, hz * 1.12) + 1e-20) > level - 30.0)
                    if (const double d = b.db (hz, 0.33) - a.db (hz, 0.33); std::abs (d) > std::abs (worst)) { worst = d; where = from / fs; }
        }
        std::cout << "  " << juce::roundToInt (fs) << " Hz: plucks, strums, harmonics change by " << juce::String (worst, 2) << " dB at worst (" << juce::String (where, 2) << " s)";
        test::check (std::abs (worst) < 0.5, "Squeak changes plucks by " + juce::String (worst, 2) + " dB at " + juce::String (where, 2) + " s");

        // the squeaks: what comes out minus what the plucks alone give, in the range during each squeak
        auto taken = [&] (float amount, float sense, GuitarInfo guitar)
        {
            const auto out = run (withSqueaks, amount, sense, false, guitar);
            const auto alone = run (played, amount, sense, false, guitar);
            double before = 0.0, after = 0.0;
            for (double t : times)
            {
                const int from = (int) (t * fs), length = (int) (0.18 * fs);
                auto energy = [&] (const Buffer& b) { return Spectrum (b, 0, fs, from, length).power (1500.0, 9500.0); };
                before += energy (withSqueaks) - energy (played);
                after += juce::jmax (0.0, energy (out) - energy (alone));
            }
            return 10.0 * std::log10 (after / before + 1.0e-6);
        };
        for (float amount : { 1.0f, 0.5f })
        {
            const double d = taken (amount, 0.5f, {});
            std::cout << ", squeaks at " << juce::roundToInt (amount * 100) << " %: " << juce::String (d, 1) << " dB";
            test::check (amount > 0.9f ? d < -10.0 : (d < -4.0 && d > -11.0), "squeaks at amount " + juce::String (amount) + " come down by " + juce::String (d, 1) + " dB");
        }
        if (fs < 50000.0)
        {
            // Sense: how eagerly; nylon (softer squeaks) a little less, fingers (every squeak bare) a little more
            const double shy = taken (1.0f, 0.1f, {}), eager = taken (1.0f, 0.9f, {}), plain = taken (1.0f, 0.5f, {});
            const double nylon = taken (1.0f, 0.5f, { GuitarShape::classical, GuitarStrings::nylon, GuitarStyle::strum, true });
            const double fingers = taken (1.0f, 0.5f, { GuitarShape::dreadnought, GuitarStrings::steel, GuitarStyle::fingers, true });
            std::cout << "\n    sense 10 % " << juce::String (shy, 1) << " dB, 90 % " << juce::String (eager, 1) << " dB; nylon " << juce::String (nylon, 1)
                      << " dB, fingers " << juce::String (fingers, 1) << " dB (steel, strummed: " << juce::String (plain, 1) << " dB)";
            test::check (eager < shy - 1.0, "Sense makes no difference");
            test::check (nylon >= plain - 0.05 && nylon < plain + 4.0 && fingers <= plain + 0.05 && fingers > plain - 4.0, "nylon and fingers differ by more than a little");
        }
        std::cout << std::endl;
    }

    // listen = what is taken away; amount 0 = untouched; the display shows what happens
    const double fs = 48000.0;
    juce::Random rng (5);
    const auto squeaks = squeakSound (fs, 1.0, { 0.3 }, 0.1, rng);
    const auto in = both (squeaks);
    SqueakParams p;
    p.amount = 1.0f;
    p.listen = true;
    Squeak s;
    s.prepare (fs);
    auto heard = in;
    float deepest = 0.0f, hz = 0.0f, shown = 0.0f;
    chunks (heard, [&] (float* const* x, int n, int at)
    {
        s.process (x, n, p);
        if (s.reductionDb.load() < deepest) { deepest = s.reductionDb.load(); hz = s.reductionHz.load(); shown = s.responseDb (hz); }
        juce::ignoreUnused (at);
    });
    auto alone = in;
    p.listen = false;
    { Squeak t; t.prepare (fs); chunks (alone, [&] (float* const* x, int n, int) { t.process (x, n, p); }); }
    float most = 0.0f;
    for (int i = 0; i < in.getNumSamples(); ++i) most = juce::jmax (most, std::abs (heard.getSample (0, i) - (in.getSample (0, i) - alone.getSample (0, i))));
    test::check (most < 1.0e-6f, "listen is not what is taken away: " + juce::String (most));
    std::cout << "  shown: " << juce::String (deepest, 1) << " dB at " << juce::roundToInt (hz) << " Hz, curve there " << juce::String (shown, 1) << " dB" << std::endl;
    // the bells sit in a row, so where one is deepest its neighbours add to it
    test::check (deepest < -6.0f && hz > 1400.0f && hz < 3000.0f && shown <= deepest + 0.1f && shown > 3.0f * deepest && s.responseDb (300.0f) > -0.5f, "what is shown");
    p.amount = 0.0f;
    auto untouched = in;
    { Squeak t; t.prepare (fs); chunks (untouched, [&] (float* const* x, int n, int) { t.process (x, n, p); }); }
    int wrong = 0;
    for (int i = 0; i < in.getNumSamples(); ++i) wrong += juce::exactlyEqual (in.getSample (0, i), untouched.getSample (0, i)) ? 0 : 1;
    test::check (wrong == 0, "amount 0 changes " + juce::String (wrong) + " samples");
});

//==============================================================================
namespace
{
/** What a tuner shows over a stretch of a sound, read after every chunk. */
struct TunerLog
{
    std::vector<Tuner::Reading> readings;
    std::vector<double> times;
};

TunerLog listen (const Buffer& sound, double fs, float ref = 440.0f)
{
    Tuner t;
    t.prepare (fs);
    TunerLog log;
    auto b = sound;
    chunks (b, [&] (float* const* x, int n, int at) { t.process (x, n, ref); log.readings.push_back (t.read()); log.times.push_back ((at + n) / fs); });
    return log;
}
}

static test::Suite tunerAccuracy ("mics: tuner reads plucked strings", []
{
    // detuned by odd amounts so that rounding hides nothing; stiffer strings lower down
    struct Case { const char* name; double hz, cents, stiffness, position; };
    const Case cases[] = { { "C2 (12-string)", 65.406, -13.7, 1.6e-4, 0.15 }, { "E2", 82.407, 7.3, 1.3e-4, 0.18 }, { "A2", 110.0, -3.1, 1.0e-4, 0.12 },
                           { "D3", 146.83, 18.4, 8.0e-5, 0.2 }, { "G3", 196.0, -24.6, 6.0e-5, 0.18 }, { "B3", 246.94, 2.2, 5.0e-5, 0.25 },
                           { "E4", 329.63, -9.9, 4.0e-5, 0.18 }, { "A4", 440.0, 31.0, 3.0e-5, 0.1 }, { "E5", 659.26, -5.5, 3.0e-5, 0.3 }, { "B5", 987.77, 11.0, 3.0e-5, 0.2 } };
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        double worstError = 0.0, worstSpread = 0.0, slowest = 0.0;
        int wrongNotes = 0;
        juce::String table;
        for (const auto& c : cases)
        {
            PickupGuitar g (fs, 2.6);
            g.inharmonicity = c.stiffness;
            const double hz = c.hz * std::pow (2.0, c.cents / 1200.0);
            g.pluck (0.1, hz, 0.25, 2.5, c.position);
            const auto log = listen (g.sound (true, -75.0), fs);
            // what a tuner should read: the first partial, which the stiffness raises a little
            const double midi = 69.0 + 12.0 * std::log2 (hz * std::sqrt (1.0 + c.stiffness) / 440.0);
            const int expected = (int) std::lround (midi);
            const double expectedCents = 100.0 * (midi - expected);
            const double end = 0.1 + 0.75 * 2.5 / (1.0 + std::pow (hz / 2200.0, 1.1));
            double first = -1.0, error = 0.0, low = 1.0e9, high = -1.0e9, sum = 0.0;
            int wrong = 0, count = 0;
            for (size_t i = 0; i < log.readings.size(); ++i)
            {
                const auto r = log.readings[i];
                const double t = log.times[i];
                if (first < 0.0 && r.note == expected) first = t - 0.1;
                if (t < 0.55 || t > end) continue;          // from shortly after the pluck until it has died away by 45 dB
                if (r.note != expected) { ++wrong; continue; }
                error = juce::jmax (error, std::abs (r.cents - expectedCents));
                low = juce::jmin (low, (double) r.cents);
                high = juce::jmax (high, (double) r.cents);
                sum += r.cents;
                ++count;
            }
            const double spread = count > 0 ? high - low : 0.0;
            worstError = juce::jmax (worstError, error);
            worstSpread = juce::jmax (worstSpread, spread);
            slowest = juce::jmax (slowest, first);
            wrongNotes += wrong;
            if (fs == 48000.0)
                table << "    " << juce::String (c.name).paddedRight (' ', 15) << " true " << juce::String (expectedCents, 2).paddedLeft (' ', 6) << " c, read "
                      << juce::String (count > 0 ? sum / count : 0.0, 2).paddedLeft (' ', 6) << " c, worst " << juce::String (error, 2) << " c, spread "
                      << juce::String (spread, 2) << " c, shown after " << juce::roundToInt (first * 1000.0) << " ms" << (wrong > 0 ? ", WRONG NOTE " + juce::String (wrong) + " times" : juce::String()) << "\n";
            test::check (wrong == 0, juce::String (c.name) + " at " + juce::String (fs) + ": the wrong note (or none) " + juce::String (wrong) + " times");
            test::check (error <= 1.0, juce::String (c.name) + " at " + juce::String (fs) + ": off by " + juce::String (error, 2) + " cents");
            test::check (spread <= 0.6, juce::String (c.name) + " at " + juce::String (fs) + ": the reading wanders " + juce::String (spread, 2) + " cents");
            test::check (first > 0.0 && first < 0.5, juce::String (c.name) + " at " + juce::String (fs) + ": shown after " + juce::String (first, 2) + " s");
        }
        std::cout << "  " << juce::roundToInt (fs) << " Hz: worst " << juce::String (worstError, 2) << " cents, wanders " << juce::String (worstSpread, 2)
                  << " cents, wrong notes " << wrongNotes << ", shown within " << juce::roundToInt (slowest * 1000.0) << " ms" << std::endl;
        if (table.isNotEmpty()) std::cout << table;
    }
});

static test::Suite tunerPlaying ("mics: tuner while tuning", []
{
    for (double fs : { 44100.0, 96000.0 })
    {
        auto readAt = [] (const TunerLog& log, double from, double to, int note, double& lowCents, double& highCents)
        {
            int right = 0, all = 0;
            lowCents = 1.0e9;
            highCents = -1.0e9;
            for (size_t i = 0; i < log.readings.size(); ++i)
                if (log.times[i] >= from && log.times[i] <= to)
                {
                    ++all;
                    if (log.readings[i].note != note) continue;
                    ++right;
                    lowCents = juce::jmin (lowCents, (double) log.readings[i].cents);
                    highCents = juce::jmax (highCents, (double) log.readings[i].cents);
                }
            return right == all;
        };
        double low = 0.0, high = 0.0;
        // a twelve-string's low course: the string and its octave string together read as the low one
        {
            PickupGuitar g (fs, 2.5);
            g.inharmonicity = 1.4e-4;
            g.pluck (0.1, 65.406, 0.25, 2.5, 0.15);
            g.inharmonicity = 5.0e-5;
            g.pluck (0.1, 130.81 * std::pow (2.0, 1.5 / 1200.0), 0.18, 2.2, 0.15);
            const auto log = listen (g.sound(), fs);
            const double expected = 100.0 * std::log2 (std::sqrt (1.0 + 1.4e-4));
            test::check (readAt (log, 0.55, 1.6, 36, low, high), "a twelve-string course is not read as C2 at " + juce::String (fs));
            test::check (std::abs (low - expected) < 1.0 && std::abs (high - expected) < 1.0, "the course reads " + juce::String (low, 2) + " .. " + juce::String (high, 2) + " cents");
        }
        // string after string, the last one still ringing
        {
            PickupGuitar g (fs, 4.5);
            const double strings[] = { 82.407, 110.0, 146.83, 196.0 };
            for (int k = 0; k < 4; ++k) g.pluck (0.1 + 1.0 * k, strings[k] * std::pow (2.0, (k - 1.5) * 3.0 / 1200.0), 0.25, 3.0);
            const auto log = listen (g.sound(), fs);
            for (int k = 0; k < 4; ++k)
            {
                const bool right = readAt (log, 0.1 + 1.0 * k + 0.45, 0.1 + 1.0 * k + 1.0, 40 + 5 * k, low, high);
                const double expected = (k - 1.5) * 3.0 + 100.0 * std::log2 (std::sqrt (1.0 + 6.0e-5));
                test::check (right && std::abs (low - expected) < 1.0 && std::abs (high - expected) < 1.0,
                             "string " + juce::String (k + 1) + " after the one before: " + (right ? juce::String (low, 2) + " .. " + juce::String (high, 2) + " cents" : juce::String ("the wrong note")));
            }
        }
        // the reference pitch moves the reading
        {
            PickupGuitar g (fs, 1.6);
            g.pluck (0.1, 442.0 / std::sqrt (1.0 + 6.0e-5), 0.25, 2.5);
            const auto log = listen (g.sound(), fs, 442.0f);
            test::check (readAt (log, 0.5, 1.2, 69, low, high) && std::abs (low) < 0.5 && std::abs (high) < 0.5, "A at 442 Hz with 442 Hz as A reads " + juce::String (low, 2) + " .. " + juce::String (high, 2) + " cents");
        }
        // soft, with hiss 50 dB under it
        {
            PickupGuitar g (fs, 2.0);
            g.pluck (0.1, 196.0, 0.03, 2.5);
            const auto log = listen (g.sound (true, -65.0), fs);
            test::check (readAt (log, 0.5, 1.2, 55, low, high) && std::abs (low - 0.05) < 1.0 && std::abs (high - 0.05) < 1.0, "a soft G3 over hiss reads " + juce::String (low, 2) + " .. " + juce::String (high, 2) + " cents");
        }
    }
});

static test::Suite tunerQuiet ("mics: tuner shows nothing for silence or noise or chords", []
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        const int length = (int) (2.5 * fs);
        auto count = [] (const TunerLog& log, double from, double to)
        {
            int shown = 0, changes = 0, last = -2;
            for (size_t i = 0; i < log.readings.size(); ++i)
                if (log.times[i] >= from && log.times[i] <= to)
                {
                    shown += log.readings[i].note >= 0 ? 1 : 0;
                    changes += last != -2 && log.readings[i].note != last ? 1 : 0;
                    last = log.readings[i].note;
                }
            return std::pair<int, int> (shown, changes);
        };
        // silence, hiss, loud noise
        Buffer silence (2, length);
        silence.clear();
        test::check (count (listen (silence, fs), 0.0, 2.5).first == 0, "silence shows a note");
        juce::Random rng (9);
        for (float noiseDb : { -70.0f, -40.0f, -12.0f })
        {
            Buffer noise (2, length);
            const float a = juce::Decibels::decibelsToGain (noiseDb);
            for (int i = 0; i < length; ++i) { const float v = a * (rng.nextFloat() * 2.0f - 1.0f); noise.setSample (0, i, v); noise.setSample (1, i, v); }
            const auto [shown, changes] = count (listen (noise, fs), 0.0, 2.5);
            test::check (shown == 0, "noise at " + juce::String (noiseDb) + " dB shows a note " + juce::String (shown) + " times");
        }
        // strummed chords: nothing, and no flicker, while they ring
        const double chords[5][6] = { { 82.4, 123.5, 164.8, 207.7, 246.9, 329.6 }, { 82.4, 110.0, 164.8, 220.0, 261.6, 329.6 }, { 98.0, 123.5, 146.8, 196.0, 293.7, 392.0 },
                                      { 130.8, 164.8, 196.0, 261.6, 329.6, 0.0 }, { 146.8, 220.0, 293.7, 370.0, 0.0, 0.0 } };
        juce::String line;
        int worst = 0;
        for (const auto& chord : chords)
        {
            PickupGuitar g (fs, 2.5);
            int s = 0;
            for (double hz : chord) if (hz > 0.0) g.pluck (0.1 + 0.012 * s++, hz, 0.22, 2.2);
            const auto [shown, changes] = count (listen (g.sound(), fs), 0.1, 2.0);
            worst = juce::jmax (worst, shown);
            line << shown << " ";
            test::check (shown == 0 && changes == 0, "a chord shows a note " + juce::String (shown) + " times, changes " + juce::String (changes) + " times at " + juce::String (fs));
        }
        std::cout << "  " << juce::roundToInt (fs) << " Hz: readings shown during five chords: " << line << std::endl;

        // after a chord, a single string is read again
        PickupGuitar g (fs, 4.0);
        for (int s = 0; s < 6; ++s) g.pluck (0.1 + 0.012 * s, chords[0][s], 0.22, 2.2);
        g.pluck (2.0, 110.0, 0.3, 2.5);
        const auto log = listen (g.sound(), fs);
        int a2 = 0, all = 0;
        for (size_t i = 0; i < log.readings.size(); ++i)
            if (log.times[i] > 2.6 && log.times[i] < 3.6) { ++all; a2 += log.readings[i].note == 45 ? 1 : 0; }
        test::check (a2 == all, "after a chord, A2 is read " + juce::String (a2) + " of " + juce::String (all) + " times");
    }
});

//==============================================================================
static test::Suite effectsStress ("mics: body squeak tuner under stress", []
{
    juce::Random rng (33);
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        Body body;
        Squeak squeak;
        Tuner tuner;
        body.prepare (fs);
        squeak.prepare (fs);
        tuner.prepare (fs);
        BodyParams bp;
        SqueakParams sp;
        float top = 0.0f;
        bool finite = true, readable = true;
        const int rounds = fs > 100000.0 ? 1500 : 3000;
        for (int k = 0; k < rounds; ++k)
        {
            Buffer b (2, 1 + rng.nextInt (64));
            const int kind = k / 40 % 6;                              // silence, noise, DC, next to nothing, broken samples, loud
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < b.getNumSamples(); ++i)
                    b.setSample (c, i, kind == 0 ? 0.0f : kind == 1 ? rng.nextFloat() * 2.0f - 1.0f : kind == 2 ? 0.9f : kind == 3 ? 1.0e-38f
                                     : kind == 4 ? (rng.nextInt (50) == 0 ? (rng.nextBool() ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity()) : 0.1f)
                                     : 4.0f * std::sin ((float) (k * 64 + i) * 0.05f));
            if (rng.nextInt (8) == 0)
            {
                const GuitarInfo g { (GuitarShape) rng.nextInt (5), (GuitarStrings) rng.nextInt (3), (GuitarStyle) rng.nextInt (3), rng.nextBool() };
                bp = { rng.nextInt (6) > 0, rng.nextFloat(), rng.nextFloat(), rng.nextFloat() * 2.0f - 1.0f, rng.nextFloat(), g };
                sp = { rng.nextInt (6) > 0, rng.nextInt (5) == 0, rng.nextFloat(), rng.nextFloat(), juce::jmap (rng.nextFloat(), 200.0f, 6000.0f), juce::jmap (rng.nextFloat(), 2000.0f, 20000.0f), g };
            }
            if (rng.nextInt (200) == 0) { body.reset(); squeak.reset(); tuner.reset(); }
            float* x[2] { b.getWritePointer (0), b.getWritePointer (1) };
            tuner.process (x, b.getNumSamples(), juce::jmap (rng.nextFloat(), 380.0f, 500.0f));
            body.process (x, b.getNumSamples(), bp);
            squeak.process (x, b.getNumSamples(), sp);
            const auto r = tuner.read();
            readable = readable && (r.note == -1 || (r.note >= 30 && r.note <= 90 && std::abs (r.cents) <= 50.0f));
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    finite = finite && std::isfinite (b.getSample (c, i));
                    if (std::isfinite (b.getSample (c, i))) top = juce::jmax (top, std::abs (b.getSample (c, i)));
                }
            readable = readable && std::isfinite (body.boomDb.load()) && std::isfinite (squeak.reductionDb.load()) && std::isfinite (squeak.responseDb (2000.0f));
        }
        test::check (finite, "broken samples get through at " + juce::String (fs));
        test::check (top < 12.0f, "peak under stress at " + juce::String (fs) + ": " + juce::String (top));
        test::check (readable, "what is shown goes wrong at " + juce::String (fs));
    }
});

static test::Suite effectsCost ("mics: body squeak tuner cost and memory", []
{
    for (double fs : { 48000.0, 192000.0 })
    {
        const auto sound = pickupSound (fs, 2.0);
        Body body;
        Squeak squeak;
        Tuner tuner;
        body.prepare (fs);
        squeak.prepare (fs);
        tuner.prepare (fs);
        BodyParams bp;
        bp.amount = 0.6f;
        bp.warmth = 0.3f;
        bp.boom = 0.5f;
        SqueakParams sp;
        sp.amount = 0.7f;
        double each[3] {};
        each[0] = cpuPercent (sound, fs, [&] (float* const* x, int n, int) { body.process (x, n, bp); });
        each[1] = cpuPercent (sound, fs, [&] (float* const* x, int n, int) { squeak.process (x, n, sp); });
        each[2] = cpuPercent (sound, fs, [&] (float* const* x, int n, int) { tuner.process (x, n, 440.0f); });
        int touched = 0;
        {
            auto b = sound;
            const MemoryWatch watch;
            chunks (b, [&] (float* const* x, int n, int at)
            {
                bp.size = (float) at / (float) b.getNumSamples();
                sp.highHz = 6000.0f + 6000.0f * (float) at / (float) b.getNumSamples();
                tuner.process (x, n, 440.0f);
                body.process (x, n, bp);
                squeak.process (x, n, sp);
            });
            touched = MemoryWatch::count;
        }
        // the tuner's analysis is spread over chunks: no chunk carries much of it (each one's best of three runs, so that only
        // the tuner's own work counts, not what else the machine is doing)
        std::vector<double> perChunk;
        for (int run = 0; run < 3; ++run)
        {
            Tuner t;
            t.prepare (fs);
            auto b = sound;
            size_t at = 0;
            chunks (b, [&] (float* const* x, int n, int)
            {
                const auto start = juce::Time::getHighResolutionTicks();
                t.process (x, n, 440.0f);
                const double took = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start);
                if (run == 0) perChunk.push_back (took);
                else perChunk[at] = juce::jmin (perChunk[at], took);
                ++at;
            });
        }
        const double worstChunk = *std::max_element (perChunk.begin(), perChunk.end());
        const double all = each[0] + each[1] + each[2];
        std::cout << "  " << juce::roundToInt (fs) << " Hz: tuner's busiest chunk " << juce::String (worstChunk * 1.0e6, 1) << " us (a chunk lasts " << juce::roundToInt (kMaxChunk / fs * 1.0e6) << " us)" << std::endl;
        // GitHub's shared machines are several times slower than any computer music is made on
        test::check (worstChunk < (st::paintTimeSlack() > 1.0 ? 0.25 : 0.1) * kMaxChunk / fs, "a tuner chunk takes " + juce::String (worstChunk * 1.0e6, 1) + " us");
        std::cout << "  " << juce::roundToInt (fs) << " Hz: body " << juce::String (each[0], 2) << " %, squeak " << juce::String (each[1], 2) << " %, tuner "
                  << juce::String (each[2], 2) << " %, together " << juce::String (all, 2) << " % of a core" << std::endl;
        test::check (touched == 0, "the audio thread touches memory " + juce::String (touched) + " times");
        test::check (all < (fs > 100000.0 ? 6.0 : 1.5), "too expensive: " + juce::String (all, 2) + " %");
    }
});

static test::Suite dump ("mics: dump", []
{
    const auto dir = dumpFolder();
    if (dir == juce::File()) return;
    dir.createDirectory();
    juce::String csv ("hz");
    for (int m = 0; m < (int) MicModel::count; ++m) csv << "," << micName ((MicModel) m);
    struct P { const char* name; float x, y, d, a; MicModel m; };
    const P places[] = { { "12th 24", 1.1f, -0.129f, 24, 15, MicModel::small84 }, { "body 40", 0.17f, 0.19f, 40, -10, MicModel::ribbon121 }, { "12th", 1.1f, 0, 24, 0, MicModel::small81 },
                         { "hole", 0.665f, 0, 24, 0, MicModel::small81 }, { "bridge", 0.256f, 0, 24, 0, MicModel::small81 }, { "lower bout", 0.17f, 0.22f, 24, 0, MicModel::small81 },
                         { "upper bout", 0.82f, 0.25f, 24, 0, MicModel::small81 }, { "neck", 1.6f, 0, 24, 0, MicModel::small81 }, { "behind", -0.14f, 0, 24, 0, MicModel::small81 },
                         { "12th 5", 1.1f, 0, 5, 0, MicModel::small81 }, { "12th 100", 1.1f, 0, 100, 0, MicModel::small81 }, { "12th 90deg", 1.1f, 0, 24, 90, MicModel::large87 }, { "hole 8", 0.665f, 0, 8, 0, MicModel::small81 } };
    for (auto& p : places) csv << "," << p.name;
    BodyParams b; b.amount = 1.0f;
    csv << ",body,body warm,body cold\n";
    for (int i = 0; i <= 200; ++i)
    {
        const float hz = 20.0f * std::pow (1000.0f, (float) i / 200.0f);
        csv << hz;
        for (int m = 0; m < (int) MicModel::count; ++m) csv << "," << VirtualMics::modelDb ((MicModel) m, hz);
        for (auto& where : places) { MicParams q; q.model = where.m; q.x = where.x; q.y = where.y; q.distanceCm = where.d; q.angle = where.a; csv << "," << VirtualMics::placedDb (q, hz); }
        for (float w : { 0.0f, 1.0f, -1.0f }) { b.warmth = w; csv << "," << Body::responseDb (b, 48000.0, hz); }
        csv << "\n";
    }
    dir.getChildFile ("curves.csv").replaceWithText (csv);
    writeWav (dir.getChildFile ("ir_factory.wav"), [] { auto response = impulse (48000.0, [] { auto mics = factoryMics(); mics.blend = 1.0f; return mics; }()); response.applyGain (0.25f); return response; }(), 48000.0);
    for (auto& p : places)
    {
        auto response = impulse (48000.0, oneMic (place (p.m, p.x, p.y, p.d, p.a)));
        response.applyGain (0.25f);
        writeWav (dir.getChildFile ("ir_" + juce::String (p.name).replaceCharacter (' ', '_') + ".wav"), response, 48000.0);
    }
    writeWav (dir.getChildFile ("test_dry.wav"), guitarSound (48000.0, 5.0), 48000.0);
    const auto pickup = pickupSound (48000.0, 5.0);
    writeWav (dir.getChildFile ("pickup_dry.wav"), pickup, 48000.0);
    // the pickup through the mics: the factory pair, then one mic in each place
    {
        auto wet = pickup;
        auto p = factoryMics();
        p.blend = 1.0f;
        useMics (wet, 48000.0, p);
        writeWav (dir.getChildFile ("pickup_factory.wav"), wet, 48000.0);
    }
    for (auto& where : places)
    {
        auto wet = pickup;
        auto p = oneMic (place (where.m, where.x, where.y, where.d, where.a));
        useMics (wet, 48000.0, p);
        writeWav (dir.getChildFile ("pickup_" + juce::String (where.name).replaceCharacter (' ', '_') + ".wav"), wet, 48000.0);
    }
    // Body all the way, plugged in; Squeak on slides between chords
    {
        auto wet = pickup;
        BodyParams bp;
        bp.amount = 1.0f;
        bp.boom = 0.5f;
        Body body;
        body.prepare (48000.0);
        chunks (wet, [&] (float* const* x, int n, int) { body.process (x, n, bp); });
        writeWav (dir.getChildFile ("pickup_body.wav"), wet, 48000.0);
    }
    {
        PickupGuitar g (48000.0, 5.0);
        const double chords[2][6] = { { 82.4, 123.5, 164.8, 207.7, 246.9, 329.6 }, { 110.0, 164.8, 220.0, 277.2, 329.6, 440.0 } };
        std::vector<double> times;
        for (int k = 0; k < 6; ++k)
        {
            for (int s = 0; s < 6; ++s) g.pluck (0.05 + 0.8 * k + 0.011 * s, chords[k % 2][s], 0.2, 2.0);
            times.push_back (0.05 + 0.8 * k + 0.45);
        }
        auto played = g.sound();
        juce::Random rng (3);
        const auto squeaks = squeakSound (48000.0, 5.0, times, 0.5, rng, 3000.0, 1700.0);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < played.getNumSamples(); ++i) played.addSample (c, i, squeaks[(size_t) i]);
        writeWav (dir.getChildFile ("squeaks_dry.wav"), played, 48000.0);
        SqueakParams sp;
        sp.amount = 1.0f;
        Squeak squeak;
        squeak.prepare (48000.0);
        chunks (played, [&] (float* const* x, int n, int) { squeak.process (x, n, sp); });
        writeWav (dir.getChildFile ("squeaks_taken.wav"), played, 48000.0);
    }
    std::cout << "  offset at the factory places: " << VirtualMics::offsetMs (factoryMics()) << " ms" << std::endl;
});
