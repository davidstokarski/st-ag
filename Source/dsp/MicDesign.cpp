#include "MicDesign.h"

namespace stag
{

using sound::PlacedTone;

namespace
{
    /** Small generator of its own, so that a guitar sounds the same for ever. */
    struct Dice
    {
        uint32_t s;
        explicit Dice (uint32_t seed) : s (seed * 2654435761u + 12345u) { for (int i = 0; i < 8; ++i) next(); }
        float next() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s >> 8) / 16777216.0f; }
        float both() noexcept { return next() * 2.0f - 1.0f; }
    };
    constexpr float pi = juce::MathConstants<float>::pi;
    float sq (float v) noexcept { return v * v; }
}

bool MicDesigner::same (const MicsParams& a, const MicsParams& b) noexcept
{
    using juce::exactlyEqual;
    if (a.align != b.align || a.guitar.shape != b.guitar.shape || a.guitar.strings != b.guitar.strings) return false;
    for (size_t i = 0; i < numMics; ++i)
    {
        const auto& p = a.mics[i];
        const auto& q = b.mics[i];
        if (p.model != q.model || ! exactlyEqual (p.x, q.x) || ! exactlyEqual (p.y, q.y) || ! exactlyEqual (p.distanceCm, q.distanceCm) || ! exactlyEqual (p.angle, q.angle)) return false;
    }
    return true;
}

void MicDesigner::prepare (double sampleRate, int responseLength)
{
    fs = sampleRate;
    length = responseLength;
    size = juce::nextPowerOfTwo (juce::jmax (length, (int) (fs * 0.165)));
    bins = size / 2 + 1;
    fft = std::make_unique<juce::dsp::FFT> (juce::roundToInt (std::log2 ((double) size)));
    work.assign ((size_t) size * 2, 0.0f);
    for (auto* set : { &spectra, &tail, &room }) for (auto& v : *set) v.assign ((size_t) bins, Cpx {});

    for (auto* v : { &gridHz, &gridInverse, &re, &im, &curve, &smooth }) v->assign ((size_t) gridSize, 0.0f);
    sums.assign ((size_t) gridSize + 1, 0.0f);
    for (int i = 0; i < gridSize; ++i)
    {
        gridHz[(size_t) i] = gridLowest * std::exp2 ((float) i / (float) perOctave);
        gridInverse[(size_t) i] = 1.0f / gridHz[(size_t) i];
    }
    binAt.resize ((size_t) bins);
    binPart.resize ((size_t) bins);
    weights.resize ((size_t) bins);
    double sum = 0.0;
    for (int k = 0; k < bins; ++k)
    {
        const double hz = juce::jmax ((double) gridLowest, k * fs / size);
        const double at = juce::jlimit (0.0, gridSize - 1.001, std::log2 (hz / gridLowest) * perOctave);
        binAt[(size_t) k] = (int) at;
        binPart[(size_t) k] = (float) (at - (int) at);
        weights[(size_t) k] = k == 0 ? 0.0f : sound::loudnessWeight ((float) hz);
        sum += weights[(size_t) k];
    }
    for (auto& w : weights) w = (float) (w / sum);

    fadeOut.assign ((size_t) length, 1.0f);
    const int fade = length * 3 / 10;
    for (int i = 0; i < fade; ++i) fadeOut[(size_t) (length - fade + i)] = 0.5f + 0.5f * std::cos (pi * (float) (i + 1) / (float) fade);

    modes.clear();
    modes.reserve (200);
    haveModes = false;
    makeLate();
}

//==============================================================================
void MicDesigner::makeModes (const GuitarInfo& g)
{
    if (haveModes && modesFor.shape == g.shape && modesFor.strings == g.strings) return;
    haveModes = true;
    modesFor = g;
    modes.clear();
    // Above the first few (see makeCurve) the resonances of top, back and air stand close together: each with its own pattern
    // over the body, shorter the higher it is
    Dice dice (71u + 13u * (uint32_t) g.shape);
    const auto tuning = sound::bodyTuning (g.shape, g.strings);
    float hz = tuning.along * 1.22f;
    while (hz < 6800.0f && modes.size() < modes.capacity())
    {
        Mode m;
        m.hz = hz;
        m.q = 1.0f / (0.030f + 0.011f * hz / 1000.0f);
        m.level = 0.75f + 0.5f * dice.next();
        const float waves = juce::jmin (1.5f, 0.45f * std::sqrt (hz / tuning.along)), lean = dice.next() * 0.5f * pi;
        m.kx = 2.0f * pi * waves * std::cos (lean);
        m.ky = 2.0f * pi * waves * std::sin (lean) * 1.3f;
        m.px = 2.0f * pi * dice.next();
        m.py = 2.0f * pi * dice.next();
        modes.push_back (m);
        hz += (44.0f + 0.016f * hz) * (0.5f + dice.next()) * (tuning.top / 187.0f);
    }
}

void MicDesigner::makeLate()
{
    // Echoes as short soft pulses, so that they are the same at every sample rate: at `ms`, `width` ms wide
    auto add = [this] (double ms, double width, double gain)
    {
        const double centre = ms * 0.001 * fs, half = width * 0.001 * fs;
        double area = half;                                              // of a raised cosine
        for (int i = juce::jmax (0, (int) std::ceil (centre - half)); i < juce::jmin (size, (int) (centre + half) + 1); ++i)
            work[(size_t) i] += (float) (gain / area * (0.5 + 0.5 * std::cos (st::dsp::kPi * (i - centre) / half)));
    };
    auto finish = [this] (std::vector<Cpx>& out, float low, float high)
    {
        fft->performRealOnlyForwardTransform (work.data(), true);
        double power = 0.0, count = 0.0;
        for (int k = 0; k < bins; ++k)
        {
            const float hz = (float) (k * fs / size);
            const auto v = Cpx (work[(size_t) (2 * k)], work[(size_t) (2 * k + 1)]) * juce::Decibels::decibelsToGain (sound::lowCut (hz, low, 2) + sound::highCut (hz, high, 1));
            out[(size_t) k] = v;
            if (hz > 400.0f && hz < 2500.0f) { power += std::norm (v); count += 1.0; }
        }
        const float scale = (float) (1.0 / std::sqrt (juce::jmax (1.0e-12, power / count)));
        for (auto& v : out) v *= scale;
    };

    for (int m = 0; m < numMics; ++m)
    {
        // the body: dense from the start, gone after some 60 ms
        Dice dice (7u + (uint32_t) m);
        std::fill (work.begin(), work.end(), 0.0f);
        for (double t = 0.9; t < 75.0; t += 0.10 + 0.22 * dice.next())
            add (t, 0.06 + 0.0035 * t, (dice.next() < 0.5f ? -1.0 : 1.0) * (0.5 + dice.next()) * std::exp (-t / 11.0));
        finish (tail[(size_t) m], 240.0f, 5000.0f);

        // the room: single reflections first (floor, walls, ceiling), closer together later, duller each time
        Dice walls (101u + (uint32_t) m);
        std::fill (work.begin(), work.end(), 0.0f);
        for (double t = 2.6 + 0.7 * m; t < 85.0; t += juce::jmax (0.16, 2.4 * std::exp (-t / 9.0)) * (0.5 + walls.next()))
            add (t, 0.05 + 0.006 * t, (walls.next() < 0.4f ? -1.0 : 1.0) * (0.6 + 0.8 * walls.next()) * std::exp (-t / 17.0));
        finish (room[(size_t) m], 170.0f, 6000.0f);
    }
}

//==============================================================================
void MicDesigner::makeCurve (const MicParams& p, const PlacedTone& tone, const GuitarInfo& g)
{
    const auto n = (size_t) gridSize;
    const float close = 1.0f / (1.0f + sq (tone.distance / 60.0f));

    // The resonances as this place hears them
    for (size_t i = 0; i < n; ++i)
    {
        re[i] = 0.42f + 0.55f / (1.0f + sq (500.0f * gridInverse[i]));       // what comes straight from the strings and the top
        im[i] = 0.0f;
    }
    auto ring = [this] (float hz, float q, float level)
    {
        const float up = q / hz, down = q * hz;
        const float* f = gridHz.data();
        const float* inverse = gridInverse.data();
        float* r = re.data();
        float* j = im.data();
        for (int i = 0; i < gridSize; ++i)
        {
            const float x = up * f[i] - down * inverse[i], y = level / (1.0f + x * x);
            r[i] += y;
            j[i] -= x * y;
        }
    };
    const auto tuning = sound::bodyTuning (g.shape, g.strings);
    auto at = [&p] (float x, float y, float w) { return std::exp (-0.5f * (sq (p.x - x) + sq (p.y - y)) / sq (w)); };
    ring (tuning.air,   8.5f,  0.80f + 0.70f * close * at (guitar::holeX, 0.0f, 0.17f));
    ring (tuning.top,  12.0f,  0.95f + 0.45f * close * at (0.27f, 0.0f, 0.24f));
    ring (tuning.back, 15.0f,  0.40f + 0.35f * tone.outside);
    ring (tuning.cross, 16.0f, 0.15f + 0.75f * close * std::tanh (p.y / 0.12f));
    ring (tuning.along, 16.0f, 0.25f - 0.75f * close * std::tanh ((p.x - 0.42f) / 0.2f));
    const float pattern = 1.0f / (1.0f + tone.distance / 90.0f);             // the further away, the more the patterns blur
    for (auto& m : modes)
        ring (m.hz, m.q, 0.80f * m.level * std::cos (m.kx * p.x * pattern + m.px) * std::cos (m.ky * p.y * pattern + m.py));

    // In dB, without its broad shape (the tone has that) and without extremes: single notes must not stick out or go missing
    sums[0] = 0.0f;
    for (size_t i = 0; i < n; ++i) curve[i] = 4.3429448f * std::log (re[i] * re[i] + im[i] * im[i] + 1.0e-9f);
    for (int pass = 0; pass < 2; ++pass)
    {
        const auto& from = pass == 0 ? curve : smooth;
        for (size_t i = 0; i < n; ++i) sums[i + 1] = sums[i] + from[i];
        constexpr int reach = perOctave * 4 / 10;
        for (int i = 0; i < gridSize; ++i)
        {
            const int a = juce::jmax (0, i - reach), b = juce::jmin (gridSize, i + reach + 1);
            smooth[(size_t) i] = (sums[(size_t) b] - sums[(size_t) a]) / (float) (b - a);
        }
    }
    const float strength = g.strings == GuitarStrings::nylon ? 0.9f : 1.0f;
    for (size_t i = 0; i < n; ++i)
    {
        const float hz = gridHz[i], limit = 8.0f;
        const float amount = strength / ((1.0f + sq (sq (55.0f / hz))) * (1.0f + sq (sq (hz / 7500.0f))));
        curve[i] = amount * limit * std::tanh ((curve[i] - smooth[i]) / limit);
    }

    // The tone, on every eighth point: it is smooth
    auto toneAt = [&] (int i)
    {
        const float hz = gridHz[(size_t) juce::jmin (gridSize - 1, i)];
        return tone.db (hz) + sound::pickupCorrectionDb (g.strings, hz) + sound::shapeDb (g.shape, hz);
    };
    float a = toneAt (0);
    for (int i = 0; i < gridSize; i += coarse)
    {
        const float b = toneAt (i + coarse);
        for (int k = 0; k < coarse && i + k < gridSize; ++k) curve[(size_t) (i + k)] += a + (b - a) * (float) k / (float) coarse;
        a = b;
    }
}

void MicDesigner::toMinimumPhase (std::vector<Cpx>& out)
{
    // curve (dB over the grid) -> log magnitude per bin -> cepstrum, folded onto the causal side -> magnitude and phase
    constexpr float toLog = 0.11512925464970228f;
    auto* w = work.data();
    for (int k = 0; k < bins; ++k)
    {
        const auto i = (size_t) binAt[(size_t) k];
        w[2 * k] = toLog * juce::jmax (-70.0f, curve[i] + binPart[(size_t) k] * (curve[i + 1] - curve[i]));
        w[2 * k + 1] = 0.0f;
    }
    for (int k = 1; k < size / 2; ++k) { w[2 * (size - k)] = w[2 * k]; w[2 * (size - k) + 1] = 0.0f; }
    fft->performRealOnlyInverseTransform (w);
    for (int i = 1; i < size / 2; ++i) w[i] *= 2.0f;
    std::fill (w + size / 2 + 1, w + 2 * size, 0.0f);
    fft->performRealOnlyForwardTransform (w, true);
    for (int k = 0; k < bins; ++k) out[(size_t) k] = std::polar (std::exp (w[2 * k]), w[2 * k + 1]);
}

void MicDesigner::design (const MicsParams& p, std::array<std::vector<float>, numMics>& irs, MicBalance& balance)
{
    makeModes (p.guitar);
    for (size_t m = 0; m < numMics; ++m)
    {
        const auto& mic = p.mics[m];
        const PlacedTone tone (mic);
        makeCurve (mic, tone, p.guitar);
        auto& h = spectra[m];
        toMinimumPhase (h);

        // what comes late, and the way through the air when it is not taken out
        const float far = tone.distance * 0.01f, reflections = 0.38f * far / (0.75f + 0.25f * far), diffuse = 0.17f;
        const double delay = p.align ? 0.0 : (double) sound::pathCm (mic) / sound::cmPerMs * 0.001;
        const auto turn = std::polar (1.0, -st::dsp::kTwoPi * fs / size * delay);
        std::complex<double> phase (1.0, 0.0);
        float power = 0.0f;
        for (size_t k = 0; k < (size_t) bins; ++k)
        {
            h[k] *= (1.0f + reflections * room[m][k] + diffuse * tail[m][k]) * Cpx ((float) phase.real(), (float) phase.imag());
            phase *= turn;
            power += weights[k] * std::norm (h[k]);
        }
        // every place as loud as the pickup, but a little softer from afar: 5 dB between 5 cm and a metre
        const float gain = juce::Decibels::decibelsToGain (-1.2f * std::log2 (juce::jlimit (3.0f, 150.0f, mic.distanceCm) / 30.0f));
        const float scale = gain / std::sqrt (juce::jmax (1.0e-9f, power));
        for (auto& v : h) v *= scale;
        balance.distanceGain[m] = gain;

        auto* w = work.data();
        for (int k = 0; k < bins; ++k) { w[2 * k] = h[(size_t) k].real(); w[2 * k + 1] = h[(size_t) k].imag(); }
        w[1] = w[size + 1] = 0.0f;
        for (int k = 1; k < size / 2; ++k) { w[2 * (size - k)] = w[2 * k]; w[2 * (size - k) + 1] = -w[2 * k + 1]; }
        fft->performRealOnlyInverseTransform (w);
        for (size_t i = 0; i < (size_t) length; ++i) irs[m][i] = w[i] * fadeOut[i];
    }

    balance.together = balance.power[0] = balance.power[1] = balance.withPickup[0] = balance.withPickup[1] = 0.0f;
    for (size_t k = 0; k < (size_t) bins; ++k)
    {
        const auto a = spectra[0][k], b = spectra[1][k];
        const float w = weights[k];
        balance.power[0] += w * std::norm (a);
        balance.power[1] += w * std::norm (b);
        balance.together += w * (a.real() * b.real() + a.imag() * b.imag());
        balance.withPickup[0] += w * a.real();
        balance.withPickup[1] += w * b.real();
    }
}

} // namespace stag
