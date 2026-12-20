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

static test::Suite bands ("eq: bands sound as drawn", []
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
