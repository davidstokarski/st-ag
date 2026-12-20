#include "EqSpectral.h"

namespace stag
{

using namespace st::dsp;

namespace
{
    constexpr int kDesignPoints = 384;                  // the range curve is worked out on a log grid, then read per bin
    constexpr double kGridLow = 5.0;

    st::dsp::eq::Analog analog (const BandParams& p, double gainDb) noexcept
    {
        EqBandSpec s;
        s.shape = p.shape;
        s.freq = p.freq;
        s.q = p.q;
        s.gainDb = gainDb;
        s.order = slopeToOrder (p.slope);
        return st::dsp::eq::designAnalog (s);
    }

    /** All that the design of a band depends on (its threshold and placement are read every frame). */
    bool same (const BandParams& a, const BandParams& b) noexcept
    {
        using juce::exactlyEqual;
        return a.shape == b.shape && a.slope == b.slope && a.tilt == b.tilt && exactlyEqual (a.freq, b.freq) && exactlyEqual (a.gain, b.gain) && exactlyEqual (a.q, b.q)
            && exactlyEqual (a.dynRange, b.dynRange) && exactlyEqual (a.attackMs, b.attackMs) && exactlyEqual (a.releaseMs, b.releaseMs) && exactlyEqual (a.density, b.density);
    }

    /** How much of the range a level above the threshold asks for (6 dB knee). */
    float amountFor (float over) noexcept
    {
        constexpr float knee = 6.0f;
        if (over <= -0.5f * knee) return 0.0f;
        const float t = over < 0.5f * knee ? (over + 0.5f * knee) * (over + 0.5f * knee) / (2.0f * knee) : over;
        return 1.0f - fastExp2 (-t * (1.4426950f / 8.0f));
    }
}

void SpectralDynamics::prepare (double sampleRate)
{
    fs = sampleRate;
    int order = 11;                                     // 2048 at 44.1 / 48 kHz: fine enough to tell the strings' tones apart
    for (int r = juce::nextPowerOfTwo (juce::roundToInt (fs / 48000.0)); r > 1; r >>= 1) ++order;
    stft.prepare (juce::jmin (order, 14), 2, 2);
    bins = stft.getNumBins();
    plain.prepare (2, stft.getLatencySamples());
    plain.setDelay (stft.getLatencySamples());
    mix.prepare (fs, 30.0);

    const auto size = (size_t) bins;
    octave.resize (size);
    gridPlace.resize (size);
    smooth.assign (size, 0.0f);
    const double step = std::log (juce::jmax (2.0 * kGridLow, 0.5 * fs) / kGridLow) / (kDesignPoints - 1);
    for (int k = 0; k < bins; ++k)
    {
        const double hz = juce::jmax (k, 1) * fs / stft.getFftSize();
        octave[(size_t) k] = (float) std::log2 (hz);
        gridPlace[(size_t) k] = (float) juce::jlimit (0.0, kDesignPoints - 1.001, std::log (juce::jmax (kGridLow, hz) / kGridLow) / step);
    }
    for (auto& p : power) p.assign (size, 0.0f);
    for (auto& g : gainDb) g.assign (size, 0.0f);
    for (auto& b : bands)
    {
        for (auto* v : { &b.change, &b.offset, &b.spread }) v->assign (size, 0.0f);
        b.level.assign (size, -100.0f);
        b.dirty = true;
    }
    auto binAt = [this] (int i) { return juce::jlimit (1, bins - 1, juce::roundToInt (gridHz (i) * (double) stft.getFftSize() / fs)); };
    for (int i = 0; i < kGrid; ++i)
    {
        const int here = binAt (i);
        gridBins[(size_t) i] = { juce::jmin (here, binAt (i - 1) + 1), juce::jmax (here, binAt (i + 1) - 1) };
    }
    reset();
}

void SpectralDynamics::release()
{
    stft.release();
    for (int b = 0; b < limits::numBands; ++b) { bands[(size_t) b].on = bands[(size_t) b].wasOn = false; silence (b); }
}

void SpectralDynamics::reset() noexcept
{
    if (! stft.isPrepared()) return;
    stft.reset();
    plain.reset();
    mix.setCurrentAndTarget (0.0f);
    running = false;
    filling = 0;
    for (auto& b : bands)
    {
        std::fill (b.level.begin(), b.level.end(), -100.0f);
        b.average = -60.0f;
        b.heardFor = 0.0f;
        b.wasOn = false;
    }
}

void SpectralDynamics::silence (int band) noexcept
{
    meters[(size_t) band].dynDb.store (0.0f, std::memory_order_relaxed);
    meters[(size_t) band].levelDb.store (-100.0f, std::memory_order_relaxed);
    for (auto& a : amount[(size_t) band]) a.store (0.0f, std::memory_order_relaxed);
}

void SpectralDynamics::setBand (int index, const BandParams& p, float scale, bool on) noexcept
{
    auto& b = bands[(size_t) index];
    if (! on) { if (b.on) { b.on = b.wasOn = false; silence (index); } return; }
    b.on = true;
    if (! same (p, b.params) || ! juce::exactlyEqual (scale, b.scale)) { b.scale = scale; b.dirty = true; }
    b.params = p;
}

void SpectralDynamics::design (Band& b) noexcept
{
    const auto& p = b.params;
    const auto own = analog (p, p.gain * b.scale), full = analog (p, (p.gain + p.dynRange) * b.scale);
    std::array<float, (size_t) kDesignPoints> grid {};
    const double step = std::log (juce::jmax (2.0 * kGridLow, 0.5 * fs) / kGridLow) / (kDesignPoints - 1);
    for (int i = 0; i < kDesignPoints; ++i)
    {
        const double hz = kGridLow * std::exp (step * i);
        grid[(size_t) i] = (float) (full.magnitudeDb (hz) - own.magnitudeDb (hz));
    }
    float most = 0.0f;
    for (int k = 0; k < bins; ++k)
    {
        const float x = gridPlace[(size_t) k];
        const auto i = (size_t) x;
        b.change[(size_t) k] = grid[i] + (x - (float) i) * (grid[i + 1] - grid[i]);
        most = juce::jmax (most, std::abs (b.change[(size_t) k]));
    }
    const float least = juce::jmax (0.02f, most * 0.01f);
    b.first = bins;
    b.last = -1;
    for (int k = 1; k < bins; ++k) if (std::abs (b.change[(size_t) k]) > least) { b.first = juce::jmin (b.first, k); b.last = k; }

    const float octaves = (1.0f / 3.0f) * std::pow (1.0f - juce::jlimit (0.0f, 100.0f, p.density) * 0.01f, 1.5f);
    const float centre = std::log2 (juce::jmax (20.0f, p.freq));
    for (int k = 0; k < bins; ++k)
    {
        b.offset[(size_t) k] = p.tilt ? 3.0f * (octave[(size_t) k] - centre) : 0.0f;
        b.spread[(size_t) k] = std::exp (-1.0f / juce::jmax (0.25f, octaves * (float) juce::jmax (1, k) * 0.6931f));
    }
    const double hop = stft.getHopSize() / fs;
    b.attack  = (float) (1.0 - std::exp (-hop / juce::jmax (1.0e-4, p.attackMs * 0.001)));
    b.release = (float) (1.0 - std::exp (-hop / juce::jmax (1.0e-3, p.releaseMs * 0.001)));
    b.dirty = false;
}

const float* SpectralDynamics::powerOf (Placement place) noexcept
{
    auto& out = power[(size_t) place];
    if (powerReady[(size_t) place]) return out.data();
    powerReady[(size_t) place] = true;
    const auto *l = stft.getSideSpectrum (0), *r = stft.getSideSpectrum (1);
    const float norm = stft.getSineNormalisation() * stft.getSineNormalisation();
    for (int k = 0; k < bins; ++k)
    {
        float v = 0.0f;
        switch (place)
        {
            case Placement::left:   v = std::norm (l[k]); break;
            case Placement::right:  v = std::norm (r[k]); break;
            case Placement::mid:    v = std::norm (0.5f * (l[k] + r[k])); break;
            case Placement::side:   v = std::norm (0.5f * (l[k] - r[k])); break;
            case Placement::stereo:
            default:                v = juce::jmax (std::norm (l[k]), std::norm (r[k])); break;
        }
        out[(size_t) k] = v * norm;
    }
    return out.data();
}

void SpectralDynamics::process (float* const* x, const float* const* heard, int n) noexcept
{
    if (! stft.isPrepared()) return;
    bool wanted = false;
    for (auto& b : bands) wanted = wanted || b.on;
    if (wanted && ! running)
    {
        // the frames have to fill up before they may be heard
        running = true;
        stft.reset();
        filling = 2 * stft.getFftSize();
        for (auto& b : bands) b.wasOn = false;
    }
    filling = juce::jmax (0, filling - n);
    mix.setTarget (wanted && filling == 0 ? 1.0f : 0.0f);
    if (! wanted && running && mix.getCurrent() <= 0.0f) running = false;

    float wet[2][kMaxChunk];
    if (running)
    {
        for (int c = 0; c < 2; ++c) std::copy_n (x[c], n, wet[c]);
        float* io[2] { wet[0], wet[1] };
        stft.process (io, 2, heard, 2, n, [this] (StftProcessor&) { frame(); });
    }
    for (int c = 0; c < 2; ++c) plain.processChannel (c, x[c], n);
    plain.advance (n);
    if (! running) { mix.skip (n); return; }
    for (int i = 0; i < n; ++i)
    {
        const float m = mix.getNext();
        for (int c = 0; c < 2; ++c) x[c][i] += m * (wet[c][i] - x[c][i]);
    }
}

void SpectralDynamics::frame() noexcept
{
    powerReady.fill (false);
    firstGain.fill (bins);
    lastGain.fill (-1);
    const float hop = (float) (stft.getHopSize() / fs);

    for (int index = 0; index < limits::numBands; ++index)
    {
        auto& b = bands[(size_t) index];
        if (! b.on) continue;
        if (b.dirty) design (b);
        if (! b.wasOn) { std::fill (b.level.begin(), b.level.end(), -100.0f); b.average = -60.0f; b.heardFor = 0.0f; b.wasOn = true; }
        if (b.last < b.first) continue;
        const auto& p = b.params;
        const float* pw = powerOf (p.place);

        // even out over frequency (up and down, so nothing moves), then dB with the tilt, then attack and release
        const int s0 = juce::jmax (1, b.first - 8), s1 = juce::jmin (bins - 1, b.last + 8);
        float y = pw[s0];
        for (int k = s0; k <= s1; ++k)  { y = pw[k] + b.spread[(size_t) k] * (y - pw[k]); smooth[(size_t) k] = y; }
        for (int k = s1; k >= s0; --k)  { y = smooth[(size_t) k] + b.spread[(size_t) k] * (y - smooth[(size_t) k]); smooth[(size_t) k] = y; }
        float weights = 1.0e-9f, levels = 0.0f, loudest = -100.0f;
        for (int k = b.first; k <= b.last; ++k)
        {
            const float now = 3.01029996f * fastLog2 (smooth[(size_t) k] + 1.0e-12f) + b.offset[(size_t) k];
            float& e = b.level[(size_t) k];
            e += (now > e ? b.attack : b.release) * (now - e);
            const float w = std::abs (b.change[(size_t) k]);
            weights += w;
            levels += w * juce::jmax (-100.0f, e);
            if (e > loudest) loudest = e;
        }
        const float mean = levels / weights;
        if (mean > -90.0f)
        {
            b.heardFor += hop;
            b.average += (1.0f - std::exp (-hop / juce::jmin (2.5f, b.heardFor))) * (mean - b.average);
        }
        const float threshold = p.dynAuto ? juce::jlimit (-80.0f, 0.0f, b.average + 6.0f) : p.threshold;

        const auto place = (size_t) p.place;
        auto& g = gainDb[place];
        if (firstGain[place] > lastGain[place]) std::fill (g.begin(), g.end(), 0.0f);
        firstGain[place] = juce::jmin (firstGain[place], b.first);
        lastGain[place] = juce::jmax (lastGain[place], b.last);
        float amounts = 0.0f;
        for (int k = b.first; k <= b.last; ++k)
        {
            const float a = amountFor (b.level[(size_t) k] - threshold);
            g[(size_t) k] += b.change[(size_t) k] * a;
            amounts += a * std::abs (b.change[(size_t) k]);
        }

        auto& m = meters[(size_t) index];
        m.dynDb.store (p.dynRange * amounts / weights, std::memory_order_relaxed);
        m.levelDb.store (loudest, std::memory_order_relaxed);
        m.thresholdDb.store (threshold, std::memory_order_relaxed);
        for (int i = 0; i < kGrid; ++i)
        {
            float top = -1.0e6f;
            const int to = juce::jmin (gridBins[(size_t) i].second, b.last);
            for (int k = juce::jmax (gridBins[(size_t) i].first, b.first); k <= to; ++k) top = juce::jmax (top, b.level[(size_t) k]);
            amount[(size_t) index][(size_t) i].store (amountFor (top - threshold), std::memory_order_relaxed);
        }
    }

    // stereo / left / right per channel, then mid / side
    auto *l = stft.getSpectrum (0), *r = stft.getSpectrum (1);
    auto range = [this] (std::initializer_list<Placement> places)
    {
        int lo = bins, hi = -1;
        for (auto p : places) if (lastGain[(size_t) p] >= firstGain[(size_t) p]) { lo = juce::jmin (lo, firstGain[(size_t) p]); hi = juce::jmax (hi, lastGain[(size_t) p]); }
        return std::pair { lo, hi };
    };
    auto gain = [this] (Placement p, int k) { return lastGain[(size_t) p] >= firstGain[(size_t) p] ? gainDb[(size_t) p][(size_t) k] : 0.0f; };
    const auto [lo, hi] = range ({ Placement::stereo, Placement::left, Placement::right });
    const bool apart = range ({ Placement::left, Placement::right }).second >= 0;
    for (int k = lo; k <= hi; ++k)
    {
        const float both = gain (Placement::stereo, k);
        if (! apart) { const float f = fastDbToGain (both); l[k] *= f; r[k] *= f; continue; }
        l[k] *= fastDbToGain (both + gain (Placement::left, k));
        r[k] *= fastDbToGain (both + gain (Placement::right, k));
    }
    const auto [lo2, hi2] = range ({ Placement::mid, Placement::side });
    for (int k = lo2; k <= hi2; ++k)
    {
        const auto m = 0.5f * (l[k] + r[k]) * fastDbToGain (gain (Placement::mid, k));
        const auto s = 0.5f * (l[k] - r[k]) * fastDbToGain (gain (Placement::side, k));
        l[k] = m + s;
        r[k] = m - s;
    }
}

} // namespace stag
