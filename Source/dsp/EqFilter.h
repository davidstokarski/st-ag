#pragma once
#include "Settings.h"
#if defined (__aarch64__) || defined (_M_ARM64)
 #include <arm_neon.h>
#elif defined (__SSE2__) || defined (_M_X64)
 #include <emmintrin.h>
#endif

/** Building blocks that only the EQ uses (Eq.cpp, Profile.cpp): filters that run left and right at once, the design of a band
    (the same for what is heard and what is drawn), and a filter that changes into another one without a click. */
namespace stag::eqdsp
{

using st::dsp::BiquadCoeffs;

/** Two doubles side by side: left and right (or mid and side) take the same way through a filter, for the price of one. */
struct Pair
{
   #if defined (__aarch64__) || defined (_M_ARM64)
    float64x2_t v = vdupq_n_f64 (0.0);
    static Pair of (double a, double b) noexcept { Pair p; p.v = vsetq_lane_f64 (b, vdupq_n_f64 (a), 1); return p; }
    static Pair both (double a) noexcept { Pair p; p.v = vdupq_n_f64 (a); return p; }
    double l() const noexcept { return vgetq_lane_f64 (v, 0); }
    double r() const noexcept { return vgetq_lane_f64 (v, 1); }
    friend Pair operator+ (Pair a, Pair b) noexcept { a.v = vaddq_f64 (a.v, b.v); return a; }
    friend Pair operator- (Pair a, Pair b) noexcept { a.v = vsubq_f64 (a.v, b.v); return a; }
    friend Pair operator* (Pair a, Pair b) noexcept { a.v = vmulq_f64 (a.v, b.v); return a; }
    /** a * b + c, and c - a * b */
    static Pair mulAdd (Pair a, Pair b, Pair c) noexcept { c.v = vfmaq_f64 (c.v, a.v, b.v); return c; }
    static Pair mulSub (Pair a, Pair b, Pair c) noexcept { c.v = vfmsq_f64 (c.v, a.v, b.v); return c; }
   #elif defined (__SSE2__) || defined (_M_X64)
    __m128d v = _mm_setzero_pd();
    static Pair of (double a, double b) noexcept { Pair p; p.v = _mm_set_pd (b, a); return p; }
    static Pair both (double a) noexcept { Pair p; p.v = _mm_set1_pd (a); return p; }
    double l() const noexcept { return _mm_cvtsd_f64 (v); }
    double r() const noexcept { return _mm_cvtsd_f64 (_mm_unpackhi_pd (v, v)); }
    friend Pair operator+ (Pair a, Pair b) noexcept { a.v = _mm_add_pd (a.v, b.v); return a; }
    friend Pair operator- (Pair a, Pair b) noexcept { a.v = _mm_sub_pd (a.v, b.v); return a; }
    friend Pair operator* (Pair a, Pair b) noexcept { a.v = _mm_mul_pd (a.v, b.v); return a; }
    static Pair mulAdd (Pair a, Pair b, Pair c) noexcept { return a * b + c; }
    static Pair mulSub (Pair a, Pair b, Pair c) noexcept { return c - a * b; }
   #else
    double v[2] { 0.0, 0.0 };
    static Pair of (double a, double b) noexcept { Pair p; p.v[0] = a; p.v[1] = b; return p; }
    static Pair both (double a) noexcept { return of (a, a); }
    double l() const noexcept { return v[0]; }
    double r() const noexcept { return v[1]; }
    friend Pair operator+ (Pair a, Pair b) noexcept { return of (a.v[0] + b.v[0], a.v[1] + b.v[1]); }
    friend Pair operator- (Pair a, Pair b) noexcept { return of (a.v[0] - b.v[0], a.v[1] - b.v[1]); }
    friend Pair operator* (Pair a, Pair b) noexcept { return of (a.v[0] * b.v[0], a.v[1] * b.v[1]); }
    static Pair mulAdd (Pair a, Pair b, Pair c) noexcept { return a * b + c; }
    static Pair mulSub (Pair a, Pair b, Pair c) noexcept { return c - a * b; }
   #endif
};

inline void toPairs (const float* l, const float* r, Pair* x, int n) noexcept   { for (int i = 0; i < n; ++i) x[i] = Pair::of (l[i], r[i]); }
inline void fromPairs (const Pair* x, float* l, float* r, int n) noexcept       { for (int i = 0; i < n; ++i) { l[i] = (float) x[i].l(); r[i] = (float) x[i].r(); } }

/** Sections in series (transposed direct form II) on pairs. New coefficients are reached in a straight line over a block, so
    moving filters don't zip. Four sections share one loop: the processor overlaps them, and a whole chain costs little more
    than its longest wait. */
template <int maxSections>
class Cascade
{
public:
    void reset() noexcept { z1.fill ({}); z2.fill ({}); }
    int size() const noexcept { return count; }

    /** `glide`: over the next process() call. Otherwise at once (for a start from silence). */
    void set (const BiquadCoeffs* c, int number, bool glide) noexcept
    {
        if (number != count) { reset(); glide = false; }
        count = juce::jmin (number, maxSections);
        std::copy_n (c, count, goal.begin());
        if (! glide) now = goal;
        moving = glide;
    }

    void process (Pair* x, int n) noexcept
    {
        if (n <= 0) return;
        for (int s = 0; s < count; s += 4)
            switch (juce::jmin (4, count - s))
            {
                case 1:  run<1> (x, n, s); break;
                case 2:  run<2> (x, n, s); break;
                case 3:  run<3> (x, n, s); break;
                default: run<4> (x, n, s); break;
            }
        if (moving) { now = goal; moving = false; }
        for (int s = 0; s < count; ++s)
        {
            z1[(size_t) s] = settled (z1[(size_t) s]);
            z2[(size_t) s] = settled (z2[(size_t) s]);
        }
    }

    /** The largest value left in the filter's memory: how loud it still rings. */
    double ringing() const noexcept
    {
        double m = 0.0;
        for (int s = 0; s < count; ++s)
            for (auto& z : { z1[(size_t) s], z2[(size_t) s] }) m = juce::jmax (m, std::abs (z.l()), std::abs (z.r()));
        return m;
    }

private:
    std::array<BiquadCoeffs, (size_t) maxSections> now, goal;
    std::array<Pair, (size_t) maxSections> z1, z2;
    int count = 0;
    bool moving = false;

    static Pair settled (Pair z) noexcept { return Pair::of (st::dsp::flushDenormal (z.l()), st::dsp::flushDenormal (z.r())); }

    template <int K>
    void run (Pair* x, int n, int first) noexcept
    {
        Pair s1[K], s2[K];
        for (int k = 0; k < K; ++k) { s1[k] = z1[(size_t) (first + k)]; s2[k] = z2[(size_t) (first + k)]; }
        if (! moving)
        {
            Pair b0[K], b1[K], b2[K], a1[K], a2[K];
            for (int k = 0; k < K; ++k)
            {
                const auto& c = goal[(size_t) (first + k)];
                b0[k] = Pair::both (c.b0); b1[k] = Pair::both (c.b1); b2[k] = Pair::both (c.b2);
                a1[k] = Pair::both (c.a1); a2[k] = Pair::both (c.a2);
            }
            for (int i = 0; i < n; ++i)
            {
                Pair v = x[i];
                for (int k = 0; k < K; ++k)
                {
                    const Pair y = Pair::mulAdd (b0[k], v, s1[k]);
                    s1[k] = Pair::mulSub (a1[k], y, Pair::mulAdd (b1[k], v, s2[k]));
                    s2[k] = Pair::mulSub (a2[k], y, b2[k] * v);
                    v = y;
                }
                x[i] = v;
            }
        }
        else
        {
            BiquadCoeffs c[K], d[K];
            const double step = 1.0 / n;
            for (int k = 0; k < K; ++k)
            {
                const auto& g = goal[(size_t) (first + k)];
                c[k] = now[(size_t) (first + k)];
                d[k] = { (g.b0 - c[k].b0) * step, (g.b1 - c[k].b1) * step, (g.b2 - c[k].b2) * step, (g.a1 - c[k].a1) * step, (g.a2 - c[k].a2) * step };
            }
            for (int i = 0; i < n; ++i)
            {
                Pair v = x[i];
                for (int k = 0; k < K; ++k)
                {
                    auto& q = c[k];
                    q.b0 += d[k].b0; q.b1 += d[k].b1; q.b2 += d[k].b2; q.a1 += d[k].a1; q.a2 += d[k].a2;
                    const Pair y = Pair::mulAdd (Pair::both (q.b0), v, s1[k]);
                    s1[k] = Pair::mulSub (Pair::both (q.a1), y, Pair::mulAdd (Pair::both (q.b1), v, s2[k]));
                    s2[k] = Pair::mulSub (Pair::both (q.a2), y, Pair::both (q.b2) * v);
                    v = y;
                }
                x[i] = v;
            }
        }
        for (int k = 0; k < K; ++k) { z1[(size_t) (first + k)] = s1[k]; z2[(size_t) (first + k)] = s2[k]; }
    }
};

//==============================================================================
constexpr int kMaxSections = 4;                         // 48 dB/oct

/** One band as digital sections. */
struct Design
{
    std::array<BiquadCoeffs, (size_t) kMaxSections> sections;
    int count = 0;

    static Design make (Shape, int order, double hz, double q, double gainDb, double sampleRate) noexcept;
    /** Between two designs of the same shape and order (t = 0..1). Both are stable, so everything between them is. */
    static Design between (const Design& a, const Design& b, double t) noexcept;
    /** dB at a frequency. */
    float db (double hz, double sampleRate) const noexcept;
};

/** The design of a band whose gain moves (dynamics): whole dB steps around its own gain are designed when they are needed and
    kept, what lies between two steps is interpolated. A design costs a few microseconds, this next to nothing. */
class MovingDesign
{
public:
    void set (Shape s, int slopeOrder, double frequency, double resonance, double gain, double sampleRate) noexcept
    {
        shape = s; order = slopeOrder; hz = frequency; q = resonance; gainDb = gain; fs = sampleRate;
        for (auto& t : step) t = kNone;
    }
    /** With `dyn` dB on top of the band's own gain. */
    Design at (double dyn) noexcept
    {
        const double down = std::floor (dyn);
        const auto& a = cell ((int) down);
        if (juce::exactlyEqual (down, dyn)) return a;
        const Design low = a;                           // the next line may take its place
        return Design::between (low, cell ((int) down + 1), dyn - down);
    }

private:
    static constexpr int kCells = 16, kNone = 1 << 20;
    std::array<Design, (size_t) kCells> cells;
    std::array<int, (size_t) kCells> step = [] { std::array<int, (size_t) kCells> a; a.fill (kNone); return a; }();
    Shape shape = Shape::bell;
    int order = 2;
    double hz = 1000.0, q = 1.0, gainDb = 0.0, fs = 48000.0;

    const Design& cell (int i) noexcept
    {
        const auto slot = (size_t) (i & (kCells - 1));
        if (step[slot] != i) { step[slot] = i; cells[slot] = Design::make (shape, order, hz, q, gainDb + i, fs); }
        return cells[slot];
    }
};

//==============================================================================
/** What a filter should be. */
struct Want
{
    bool active = false;                                // false: lets everything through
    Shape shape = Shape::bell;
    int order = 2;
    Placement place = Placement::stereo;
    float hz = 1000.0f, gainDb = 0.0f, q = 1.0f;
};

/** The part of the signal a placement works on, and the way back. Mid and side fill both lanes; the second is not used. */
inline Pair pick (Pair x, Placement p) noexcept
{
    switch (p)
    {
        case Placement::left:   return Pair::both (x.l());
        case Placement::right:  return Pair::both (x.r());
        case Placement::mid:    return Pair::both (0.5 * (x.l() + x.r()));
        case Placement::side:   return Pair::both (0.5 * (x.l() - x.r()));
        case Placement::stereo:
        default:                return x;
    }
}
inline Pair putBack (Pair x, Placement p) noexcept
{
    switch (p)
    {
        case Placement::left:   return Pair::of (x.l(), 0.0);
        case Placement::right:  return Pair::of (0.0, x.l());
        case Placement::side:   return Pair::of (x.l(), -x.l());
        case Placement::mid:
        case Placement::stereo:
        default:                return x;
    }
}

/** A filter that follows its settings without clicks. Frequency, gain and Q glide; what cannot glide (on / off, another shape,
    slope or placement, a jump of more than an octave) starts a second filter from silence and fades over to it. */
class FadingFilter
{
public:
    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        fadeStep = 1.0 / (0.02 * fs);
        reset();
    }
    void reset() noexcept { for (auto& s : slots) { s.active = false; s.filter.reset(); } fade = 1.0; }

    /** Once per block, before run(). `dyn`: dB on top of the gain. `atOnce`: start with these settings (after a reset). */
    void follow (const Want&, double dyn, int n, bool atOnce) noexcept;
    bool isFading() const noexcept { return fade < 1.0; }
    /** Something to do: not just letting everything through. */
    bool isAwake() const noexcept  { return slots[(size_t) current].active || isFading(); }
    /** The gain it has right now, without dynamics. */
    double gainNow() const noexcept { return slots[(size_t) current].gain; }
    bool isPlain() const noexcept   { return ! isFading() && slots[(size_t) current].place == Placement::stereo; }

    /** The short way: one stereo filter, in place. Only when isPlain(). */
    void runPlain (Pair* x, int n) noexcept { slots[(size_t) current].filter.process (x, n); }
    /** change = what the filter does to x (its output minus x), each placement put back into left and right. */
    void runChange (const Pair* x, Pair* change, int n) noexcept;
    /** x = what the filter lets through of `source`; x itself where no filter is active (listening to one band). */
    void runListen (const Pair* source, Pair* x, int n) noexcept;

private:
    struct Slot
    {
        bool active = false;
        Shape shape = Shape::bell;
        int order = 2;
        Placement place = Placement::stereo;
        double octave = 0.0, gain = 0.0, width = 0.0;   // gliding: log2 of the frequency, dB, log2 of Q
        double dyn = 0.0;
        MovingDesign design;
        Cascade<kMaxSections> filter;

        void start (const Want&, double dynamic, double sampleRate) noexcept;
        void glide (const Want&, double dynamic, double amount, double sampleRate) noexcept;
        bool fits (const Want&) const noexcept;
        void designNow (bool moving, double hz, double q, double dynamic, double sampleRate) noexcept;
    };
    std::array<Slot, 2> slots;
    int current = 0;
    double fade = 1.0, fadeStep = 0.001, fs = 48000.0;

    static double weight (double t) noexcept { t = juce::jlimit (0.0, 1.0, t); return t * t * (3.0 - 2.0 * t); }
};

} // namespace stag::eqdsp
