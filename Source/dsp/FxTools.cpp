#include "FxTools.h"

namespace stag::fx
{

using namespace st::dsp;

//==============================================================================
void Cut::prepare (double sampleRate, bool isLowCut, double quality) noexcept
{
    fs = sampleRate;
    lowCut = isLowCut;
    k = 1.0 / quality;
    reset();
}

void Cut::reset() noexcept
{
    corner = -1.0;
    for (int c = 0; c < 2; ++c) s1[c] = s2[c] = 0.0;
}

void Cut::design() noexcept
{
    const double g = std::tan (kPi * juce::jmin (std::exp2 (corner), 0.45 * fs) / fs);
    a1 = 1.0 / (1.0 + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void Cut::process (float* l, float* r, int n, float hz) noexcept
{
    const double goal = std::log2 (juce::jlimit (10.0, 24000.0, (double) hz));
    if (corner < 0.0) { corner = goal; design(); }
    else if (! juce::exactlyEqual (corner, goal))
    {
        corner += (double) blockCoeff (12.0, fs, n) * (goal - corner);
        if (std::abs (goal - corner) < 0.002) corner = goal;
        design();
    }
    const double g1 = a1, g2 = a2, g3 = a3;
    const auto run = [&] (float* x, double& z1, double& z2, auto tap)
    {
        double p = z1, q = z2;
        for (int i = 0; i < n; ++i)
        {
            const double v0 = x[i], v3 = v0 - q;
            const double v1 = g1 * p + g2 * v3, v2 = q + g2 * p + g3 * v3;
            p = 2.0 * v1 - p;
            q = 2.0 * v2 - q;
            x[i] = (float) tap (v0, v1, v2);
        }
        z1 = flushDenormal (p);
        z2 = flushDenormal (q);
    };
    const double damping = k;
    const auto both = [&] (auto tap) { run (l, s1[0], s2[0], tap); if (r != nullptr) run (r, s1[1], s2[1], tap); };
    if (lowCut) both ([damping] (double v0, double v1, double v2) { return v0 - damping * v1 - v2; });
    else        both ([] (double, double, double v2) { return v2; });
}

//==============================================================================
void EchoLine::prepare (int maximum)
{
    const int size = juce::nextPowerOfTwo (maximum + 16);
    for (auto& d : data) d.assign ((size_t) size, 0.0f);
    mask = size - 1;
    pos = filled = 0;
}

//==============================================================================
void Ducker::process (float key, float* l, float* r, int n, float amount) noexcept
{
    envelope += blockCoeff (key > envelope ? 6.0 : 60.0, fs, n) * (key - envelope);
    const float x = juce::jlimit (0.0f, 1.0f, (fastGainToDb (envelope) + 46.0f) / 28.0f);         // -46 dB: free, -18 dB: fully ducked
    const float goal = amount > 0.0f ? fastDbToGain (-24.0f * amount * x * x * (3.0f - 2.0f * x)) : 1.0f;
    const float from = gain;
    // down at once, up like a breath
    gain += blockCoeff (goal < gain ? 10.0 : 150.0, fs, n) * (goal - gain);
    if (std::abs (goal - gain) < 1.0e-5f) gain = goal;
    if (from >= 1.0f && gain >= 1.0f) return;
    const float step = (gain - from) / (float) n;
    for (int i = 0; i < n; ++i)
    {
        const float g = from + step * (float) (i + 1);
        l[i] *= g;
        r[i] *= g;
    }
}

//==============================================================================
void Insert::prepare (double sampleRate) noexcept
{
    sending.prepare (sampleRate, 10.0);
    dry.prepare (sampleRate, 25.0);
    wet.prepare (sampleRate, 25.0);
    reset();
}

void Insert::reset() noexcept
{
    sending.setCurrentAndTarget (0.0f);
    dry.setCurrentAndTarget (1.0f);
    wet.setCurrentAndTarget (0.0f);
    running = active = starts = false;
    quiet = 0;
}

bool Insert::begin (bool on, float mix) noexcept
{
    active = on && mix > 0.0005f;
    starts = active && ! running;
    if (! active && ! running) return false;
    const float level = juce::jmin (1.0f, 2.0f * mix);
    if (starts) { running = true; wet.setCurrentAndTarget (level); }
    // switched off, the effect keeps its level and rings out; only the mix turns it down
    if (on) wet.setTarget (active ? level : 0.0f);
    dry.setTarget (active ? juce::jmin (1.0f, 2.0f - 2.0f * mix) : 1.0f);
    sending.setTarget (active ? 1.0f : 0.0f);
    return true;
}

void Insert::send (const float* const* x, float* l, float* r, int n) noexcept
{
    if (! sending.isSmoothing())
    {
        const float g = sending.getCurrent();
        for (int i = 0; i < n; ++i) { l[i] = g * x[0][i]; r[i] = g * x[1][i]; }
        return;
    }
    for (int i = 0; i < n; ++i)
    {
        const float g = sending.getNext();
        l[i] = g * x[0][i];
        r[i] = g * x[1][i];
    }
}

void Insert::finish (float* const* x, const float* l, const float* r, int n, int hold, PeakTap& tap) noexcept
{
    const float peak = juce::jmax (peakOf (l, n), peakOf (r, n));
    quiet = ! active && sending.getCurrent() <= 0.0f && peak < 1.0e-5f ? quiet + n : 0;
    if (dry.isSmoothing() || wet.isSmoothing())
        for (int i = 0; i < n; ++i)
        {
            const float d = dry.getNext(), w = wet.getNext();
            x[0][i] = d * x[0][i] + w * l[i];
            x[1][i] = d * x[1][i] + w * r[i];
        }
    else
    {
        const float d = dry.getCurrent(), w = wet.getCurrent();
        for (int i = 0; i < n; ++i)
        {
            x[0][i] = d * x[0][i] + w * l[i];
            x[1][i] = d * x[1][i] + w * r[i];
        }
    }
    tap.push (peak * wet.getCurrent());
    if (quiet > hold && ! dry.isSmoothing()) { running = false; quiet = 0; }
}

//==============================================================================
namespace
{
    double bessel (double x) noexcept { double sum = 1.0, t = 1.0; for (int i = 1; i < 40; ++i) { t *= x / (2.0 * i); sum += t * t; } return sum; }
}

void HalfBand::prepare (int pairs, double stopBandDb)
{
    half = juce::jlimit (1, kMaxPairs, pairs);
    const double beta = 0.1102 * (stopBandDb - 8.7), width = 2.0 * half;
    double sum = 0.0;
    std::array<double, kMaxPairs> h {};
    for (int j = 0; j < half; ++j)
    {
        const double away = 2.0 * j + 1.0;                                              // distance from the middle; even ones are zero
        h[(size_t) j] = std::sin (0.5 * kPi * away) / (kPi * away) * bessel (beta * std::sqrt (1.0 - (away / width) * (away / width))) / bessel (beta);
        sum += 2.0 * h[(size_t) j];
    }
    for (int j = 0; j < half; ++j) taps[(size_t) j] = (float) (h[(size_t) j] * 0.5 / sum);      // both halves pass DC alike: no image of it
    reset();
}

void HalfBand::reset() noexcept { upLine.fill (0.0f); evenLine.fill (0.0f); oddLine.fill (0.0f); }

void HalfBand::up (const float* in, float* out, int n) noexcept
{
    const int length = 2 * half;
    std::copy_n (in, n, upLine.data() + length);
    float sum[kMaxIn] {};
    for (int j = 0; j < half; ++j)
    {
        const float h = 2.0f * taps[(size_t) j];
        const float* a = upLine.data() + length - (half - 1 - j);
        const float* b = upLine.data() + length - (half + j);
        for (int i = 0; i < n; ++i) sum[i] += h * (a[i] + b[i]);
    }
    const float* middle = upLine.data() + length - (half - 1);
    for (int i = 0; i < n; ++i) { out[2 * i] = sum[i]; out[2 * i + 1] = middle[i]; }
    std::copy_n (upLine.data() + n, length, upLine.data());
}

void HalfBand::down (const float* in, float* out, int n) noexcept
{
    const int length = 2 * half;
    for (int i = 0; i < n; ++i) { evenLine[(size_t) (length + i)] = in[2 * i]; oddLine[(size_t) (length + i)] = in[2 * i + 1]; }
    const float* middle = oddLine.data() + length - half;
    for (int i = 0; i < n; ++i) out[i] = 0.5f * middle[i];
    for (int j = 0; j < half; ++j)
    {
        const float h = taps[(size_t) j];
        const float* a = evenLine.data() + length - (half - 1 - j);
        const float* b = evenLine.data() + length - (half + j);
        for (int i = 0; i < n; ++i) out[i] += h * (a[i] + b[i]);
    }
    std::copy_n (evenLine.data() + n, length, evenLine.data());
    std::copy_n (oddLine.data() + n, length, oddLine.data());
}

} // namespace stag::fx
