#pragma once
#include "Settings.h"

namespace stag
{

/** One broken sample from a host must not live on in filters for ever. */
inline void makeFinite (float* const* x, int n) noexcept
{
    for (int c = 0; c < 2; ++c)
    {
        float sum = 0.0f;
        for (int i = 0; i < n; ++i) sum += x[c][i] * 0.0f;                    // 0, or not a number
        if (! (std::abs (sum) <= 0.0f)) for (int i = 0; i < n; ++i) if (! std::isfinite (x[c][i])) x[c][i] = 0.0f;
    }
}

/** A bell or shelf for two channels whose settings may move while it runs. At 0 dB it returns its input bit for bit. */
struct MovingFilter
{
    using Mode = st::dsp::SvfMode;
    void set (Mode mode, double fs, float hz, float q, float db) noexcept { c = st::dsp::SvfCoeffs::design (mode, fs, juce::jmin ((double) hz, fs * 0.49), q, db); }
    void reset() noexcept { for (auto* s : { s1, s2 }) s[0] = s[1] = 0.0; }
    void process (float* const* x, int n) noexcept { for (int ch = 0; ch < 2; ++ch) process (ch, x[ch], n); }
    void process (int ch, float* d, int n) noexcept
    {
        const double a1 = c.a1, a2 = c.a2, a3 = c.a3, m0 = c.m0, m1 = c.m1, m2 = c.m2;
        double z1 = s1[ch], z2 = s2[ch];
        for (int i = 0; i < n; ++i)
        {
            const double v0 = d[i], v3 = v0 - z2;
            const double v1 = a1 * z1 + a2 * v3, v2 = z2 + a2 * z1 + a3 * v3;
            z1 = 2.0 * v1 - z1;
            z2 = 2.0 * v2 - z2;
            d[i] = (float) (m0 * v0 + m1 * v1 + m2 * v2);
        }
        s1[ch] = st::dsp::flushDenormal (z1);
        s2[ch] = st::dsp::flushDenormal (z2);
    }
    st::dsp::SvfCoeffs c;
    double s1[2] {}, s2[2] {};
};

} // namespace stag
