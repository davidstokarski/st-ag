#include "EqFilter.h"

namespace stag::eqdsp
{

Design Design::make (Shape shape, int order, double hz, double q, double gainDb, double sampleRate) noexcept
{
    st::dsp::EqBandSpec s;
    s.shape = shape;
    s.freq = hz;
    s.q = q;
    s.gainDb = st::dsp::eq::hasGain (shape) ? gainDb : 0.0;
    s.order = order;
    const auto d = st::dsp::eq::designDigital (s, sampleRate);
    Design out;
    out.count = juce::jmin (d.numSections, kMaxSections);
    std::copy_n (d.sections.begin(), out.count, out.sections.begin());
    return out;
}

Design Design::between (const Design& a, const Design& b, double t) noexcept
{
    Design d;
    d.count = a.count;
    for (size_t i = 0; i < (size_t) a.count; ++i)
    {
        const auto &p = a.sections[i], &q = b.sections[i];
        d.sections[i] = { p.b0 + t * (q.b0 - p.b0), p.b1 + t * (q.b1 - p.b1), p.b2 + t * (q.b2 - p.b2), p.a1 + t * (q.a1 - p.a1), p.a2 + t * (q.a2 - p.a2) };
    }
    return d;
}

float Design::db (double hz, double sampleRate) const noexcept
{
    // |H|^2 from sin^2 (w / 2): stays exact at the lowest frequencies, where cos (w) is too close to 1
    const double s = std::sin (st::dsp::kPi * juce::jlimit (0.0, 0.5 * sampleRate, hz) / sampleRate);
    const double p1 = s * s, p0 = 1.0 - p1, p2 = 4.0 * p0 * p1;
    double num = 1.0, den = 1.0;
    for (size_t i = 0; i < (size_t) count; ++i)
    {
        const auto& c = sections[i];
        const double b = c.b0 + c.b1 + c.b2, bn = c.b0 - c.b1 + c.b2, a = 1.0 + c.a1 + c.a2, an = 1.0 - c.a1 + c.a2;
        num *= juce::jmax (0.0, b * b * p0 + bn * bn * p1 - 4.0 * c.b0 * c.b2 * p2);
        den *= juce::jmax (1.0e-30, a * a * p0 + an * an * p1 - 4.0 * c.a2 * p2);
    }
    return (float) juce::jmax (-120.0, 10.0 * std::log10 (num / den + 1.0e-30));
}

//==============================================================================
void FadingFilter::Slot::designNow (bool moving, double hz, double q, double dynamic, double sampleRate) noexcept
{
    design.set (shape, order, hz, q, gain, sampleRate);
    dyn = dynamic;
    const auto d = design.at (dyn);
    filter.set (d.sections.data(), d.count, moving);
}

void FadingFilter::Slot::start (const Want& w, double dynamic, double sampleRate) noexcept
{
    active = w.active;
    filter.reset();
    gain = w.gainDb;
    if (! active) return;
    shape = w.shape;
    order = w.order;
    place = w.place;
    octave = std::log2 ((double) w.hz);
    width = std::log2 ((double) w.q);
    designNow (false, w.hz, w.q, dynamic, sampleRate);
}

bool FadingFilter::Slot::fits (const Want& w) const noexcept
{
    if (active != w.active) return false;
    return ! active || (shape == w.shape && order == w.order && place == w.place && std::abs (std::log2 ((double) w.hz) - octave) <= 1.0);
}

void FadingFilter::Slot::glide (const Want& w, double dynamic, double amount, double sampleRate) noexcept
{
    bool moved = false;
    auto follow = [&moved, amount] (double& v, double goal, double close)
    {
        if (juce::exactlyEqual (v, goal)) return;
        v += amount * (goal - v);
        if (std::abs (goal - v) < close) v = goal;
        moved = true;
    };
    const double octaveGoal = std::log2 ((double) w.hz), widthGoal = std::log2 ((double) w.q);
    follow (octave, octaveGoal, 1.0e-4);
    follow (width, widthGoal, 1.0e-4);
    follow (gain, w.gainDb, 1.0e-3);
    if (moved)
    {
        // once it has arrived it is the design the display draws, to the last bit
        const double hz = juce::exactlyEqual (octave, octaveGoal) ? (double) w.hz : std::exp2 (octave);
        const double q = juce::exactlyEqual (width, widthGoal) ? (double) w.q : std::exp2 (width);
        designNow (true, hz, q, dynamic, sampleRate);
    }
    else if (! juce::exactlyEqual (dynamic, dyn) && (std::abs (dynamic - dyn) > 0.004 || juce::exactlyEqual (dynamic, 0.0)))
    {
        dyn = dynamic;
        const auto d = design.at (dyn);
        filter.set (d.sections.data(), d.count, true);
    }
}

void FadingFilter::follow (const Want& w, double dynamic, int n, bool atOnce) noexcept
{
    if (atOnce)
    {
        reset();
        slots[(size_t) current].start (w, dynamic, fs);
        return;
    }
    const double amount = 1.0 - std::exp (-n / (0.01 * fs));
    auto* s = &slots[(size_t) current];
    if (! isFading() && ! s->fits (w))
    {
        current ^= 1;
        fade = -0.4;                                    // it runs unheard for a moment first: what starting in the middle of a sound sets ringing dies away
        s = &slots[(size_t) current];
        s->start (w, dynamic, fs);
        return;
    }
    // a change that needs a new filter waits for the end of a fade; what is heard until then stays as it is
    if (s->active && s->fits (w)) s->glide (w, dynamic, amount, fs);
}

void FadingFilter::runChange (const Pair* x, Pair* change, int n) noexcept
{
    std::fill_n (change, n, Pair {});
    const double from = fade, to = juce::jmin (1.0, fade + n * fadeStep);
    for (int k = 0; k < 2; ++k)
    {
        const bool incoming = k == current;
        auto& s = slots[(size_t) k];
        if (! s.active || (! incoming && from >= 1.0)) continue;
        Pair in[kMaxChunk], out[kMaxChunk];
        for (int i = 0; i < n; ++i) out[i] = in[i] = pick (x[i], s.place);
        s.filter.process (out, n);
        if (from >= 1.0) { for (int i = 0; i < n; ++i) change[i] = putBack (out[i] - in[i], s.place); continue; }
        for (int i = 0; i < n; ++i)
        {
            const double m = weight (from + (i + 1) * fadeStep);
            change[i] = change[i] + Pair::both (incoming ? m : 1.0 - m) * putBack (out[i] - in[i], s.place);
        }
    }
    fade = to;
    if (from < 1.0 && to >= 1.0) slots[(size_t) (current ^ 1)].active = false;
}

void FadingFilter::runListen (const Pair* source, Pair* x, int n) noexcept
{
    const double from = fade, to = juce::jmin (1.0, fade + n * fadeStep);
    Pair sum[kMaxChunk];
    for (int k = 0; k < 2; ++k)
    {
        const bool incoming = k == current;
        auto& s = slots[(size_t) k];
        if (! incoming && from >= 1.0) continue;
        Pair out[kMaxChunk];
        if (s.active)
        {
            for (int i = 0; i < n; ++i) out[i] = pick (source[i], s.place);
            s.filter.process (out, n);
            for (int i = 0; i < n; ++i) out[i] = putBack (out[i], s.place);
        }
        else std::copy_n (x, n, out);
        for (int i = 0; i < n; ++i)
        {
            const double m = from >= 1.0 ? 1.0 : weight (from + (i + 1) * fadeStep);
            sum[i] = sum[i] + Pair::both (incoming ? m : 1.0 - m) * out[i];
        }
    }
    std::copy_n (sum, n, x);
    fade = to;
    if (from < 1.0 && to >= 1.0) slots[(size_t) (current ^ 1)].active = false;
}

} // namespace stag::eqdsp
