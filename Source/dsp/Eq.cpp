#include "Eq.h"
#include "EqFilter.h"
#include "EqSpectral.h"

namespace stag
{

using namespace st::dsp;
using namespace eqdsp;

namespace
{
    // the choices in Params.h and the shapes of the shell's designs are the same list
    static_assert ((int) Shape::bell == 0 && (int) Shape::lowShelf == 1 && (int) Shape::lowCut == 2 && (int) Shape::highShelf == 3
                   && (int) Shape::highCut == 4 && (int) Shape::notch == 5 && (int) Shape::bandPass == 6 && (int) Shape::tiltShelf == 7);

    /** How much of its range a band uses when its level is that far above the threshold (6 dB knee). */
    float amountFor (float over) noexcept
    {
        constexpr float knee = 6.0f;
        if (over <= -0.5f * knee) return 0.0f;
        const float t = over < 0.5f * knee ? (over + 0.5f * knee) * (over + 0.5f * knee) / (2.0f * knee) : over;
        return 1.0f - std::exp (-t / 8.0f);
    }

    /** The part of the sound a band works on: what its dynamics listen to, and what solo plays. */
    Want regionOf (const BandParams& p) noexcept
    {
        Want w;
        w.active = true;
        w.place = p.place;
        w.hz = p.freq;
        w.q = 0.7071f;
        switch (p.shape)
        {
            case Shape::lowShelf: case Shape::lowCut:
                w.shape = Shape::highCut; break;
            case Shape::highShelf: case Shape::highCut: case Shape::tiltShelf:
                w.shape = Shape::lowCut; break;
            case Shape::bell: case Shape::notch: case Shape::bandPass: case Shape::flatTilt: case Shape::allPass:
            default:
                w.shape = Shape::bandPass; w.q = juce::jmax (0.3f, p.q); break;
        }
        return w;
    }

    //==============================================================================
    /** Depth: what a band adds moves back (wider, with a few early reflections of a small room), what it takes away leaves the
        middle and stays at the sides. Works on the band's change to the sound, so it costs nothing without one. */
    class Depth
    {
    public:
        void prepare (double rate, int index)
        {
            static constexpr float tapMs[6] = { 5.3f, 8.9f, 13.1f, 17.6f, 23.4f, 31.2f };
            static constexpr float tapL[6] = { 0.42f, 0.10f, 0.30f, 0.07f, 0.20f, 0.08f };
            static constexpr float tapR[6] = { 0.12f, 0.38f, 0.08f, 0.27f, 0.10f, 0.16f };
            static constexpr float passMs[3] = { 1.7f, 3.1f, 4.3f };
            const int length = juce::nextPowerOfTwo ((int) std::ceil (0.034 * rate) + 4);
            room.assign ((size_t) length, 0.0f);
            mask = length - 1;
            for (size_t i = 0; i < 6; ++i) taps[i] = { juce::jmax (1, juce::roundToInt (tapMs[i] * 0.001 * rate)), tapL[i], tapR[i] };
            // a little different per band, so that neighbours don't melt into one echo
            for (size_t k = 0; k < 3; ++k) pass[k].assign ((size_t) juce::jmax (1, juce::roundToInt (passMs[k] * (1.0f + 0.037f * (float) index) * 0.001 * rate)), 0.0f);
            damping = (float) (1.0 - std::exp (-kTwoPi * 7000.0 / rate));
            step = (float) (1.0 / (0.03 * rate));
            tail = juce::roundToInt (0.2 * rate);
            reset();
        }
        void reset() noexcept
        {
            std::fill (room.begin(), room.end(), 0.0f);
            for (auto& p : pass) std::fill (p.begin(), p.end(), 0.0f);
            at = {};
            pos = quiet = 0;
            damped = 0.0f;
            depth = boost = entry = 0.0f;
            running = false;
        }
        bool isRunning() const noexcept { return running; }

        /** In place on the change of the band. `active` = the band does something (else only the room rings out). */
        void process (Pair* change, int n, float goal, bool adds, bool active, bool atOnce) noexcept
        {
            if (! running)
            {
                if (goal <= 0.0f || ! active) { depth = 0.0f; return; }
                const bool first = atOnce;
                reset();
                running = true;
                entry = juce::jmin (1.0f, entry + step);            // the room fills up gently, or its echoes would start with a click
                boost = adds ? 1.0f : 0.0f;
                if (first) { depth = goal; entry = 1.0f; }
            }
            quiet = active ? 0 : quiet + n;
            constexpr float direct = 0.6f, width = 0.42f, reflections = 0.6f, g = 0.5f;
            float* buffer = room.data();
            for (int i = 0; i < n; ++i)
            {
                depth = depth < goal ? juce::jmin (goal, depth + step) : juce::jmax (goal, depth - step);
                entry = juce::jmin (1.0f, entry + step);            // the room fills up gently, or its echoes would start with a click
                boost = adds ? juce::jmin (1.0f, boost + 2.0f * step) : juce::jmax (0.0f, boost - 2.0f * step);
                const float l = (float) change[i].l(), r = (float) change[i].r();
                const float m = 0.5f * (l + r), s = 0.5f * (l - r);

                const float into = boost * entry * m;
                damped += damping * (into - damped);
                buffer[pos] = damped;
                float roomL = 0.0f, roomR = 0.0f;
                for (const auto& t : taps)
                {
                    const float v = buffer[(pos - t.delay) & mask];
                    roomL += t.l * v;
                    roomR += t.r * v;
                }
                pos = (pos + 1) & mask;

                float x = into;                         // a copy that has nothing in common with the middle, for the sides
                for (size_t k = 0; k < 3; ++k)
                {
                    float& cell = pass[k][(size_t) at[k]];
                    const float delayed = cell, in = x + g * delayed;
                    cell = in;
                    if (++at[k] == (int) pass[k].size()) at[k] = 0;
                    x = delayed - g * in;
                }
                const float mid = m * (1.0f - depth + depth * direct * boost), side = s + depth * width * x;
                change[i] = Pair::of (mid + side + depth * reflections * roomL, mid - side + depth * reflections * roomR);
            }
            damped = flushDenormal (damped);
            if ((depth <= 0.0f && goal <= 0.0f) || quiet > tail) running = false;
        }

    private:
        struct Tap { int delay = 1; float l = 0.0f, r = 0.0f; };
        std::array<Tap, 6> taps;
        std::vector<float> room;
        std::array<std::vector<float>, 3> pass;
        std::array<int, 3> at {};
        int mask = 0, pos = 0, quiet = 0, tail = 1;
        float damped = 0.0f, damping = 0.5f, depth = 0.0f, boost = 0.0f, entry = 0.0f, step = 0.001f;
        bool running = false;
    };

    //==============================================================================
    /** What a band's dynamics hear and how much of the range that asks for. */
    class Listener
    {
    public:
        void prepare (double sampleRate) noexcept { rate = sampleRate; reset(); }
        void reset() noexcept { filter.reset(); known = false; envelope = 0.0f; average = -40.0f; heardFor = 0.0f; fresh = true; }

        /** Returns 0..1 of the range. */
        float process (const Pair* x, int n, const BandParams& p) noexcept
        {
            const auto w = regionOf (p);
            if (! known || w.shape != was.shape || w.place != was.place || ! juce::exactlyEqual (w.hz, was.hz) || ! juce::exactlyEqual (w.q, was.q))
            {
                if (! known || w.shape != was.shape || w.place != was.place) filter.reset();
                const auto d = Design::make (w.shape, w.order, w.hz, w.q, 0.0, rate);
                filter.set (d.sections.data(), d.count, known && w.shape == was.shape);
                was = w;
                known = true;
            }
            Pair y[kMaxChunk];
            for (int i = 0; i < n; ++i) y[i] = pick (x[i], w.place);
            filter.process (y, n);

            if (! juce::exactlyEqual (p.attackMs, attackMs))   { attackMs = p.attackMs;   attack = onePoleCoeff (attackMs, rate); }
            if (! juce::exactlyEqual (p.releaseMs, releaseMs)) { releaseMs = p.releaseMs; release = onePoleCoeff (releaseMs, rate); }
            float e = envelope;
            for (int i = 0; i < n; ++i)
            {
                const float a = (float) juce::jmax (std::abs (y[i].l()), std::abs (y[i].r()));
                e += (a > e ? attack : release) * (a - e);
            }
            envelope = e > 1.0e-12f && std::isfinite (e) ? e : 0.0f;

            level = fastGainToDb (envelope, -100.0f);
            const float seconds = (float) (n / rate);
            if (level > -70.0f)
            {
                // the average of the last seconds; at the start, of what there was so far
                heardFor = juce::jmin (10.0f, heardFor + seconds);
                average += (1.0f - std::exp (-seconds / juce::jlimit (0.05f, 2.5f, heardFor))) * (level - average);
            }
            const float goal = p.dynAuto ? juce::jlimit (-80.0f, 0.0f, average + 4.0f) : p.threshold;
            if (fresh) { threshold = goal; fresh = false; }
            threshold += (1.0f - std::exp (-seconds / 0.01f)) * (goal - threshold);
            if (std::abs (goal - threshold) < 0.002f) threshold = goal;
            return amountFor (level - threshold);
        }
        float levelDb() const noexcept     { return level; }
        float thresholdDb() const noexcept { return threshold; }

    private:
        double rate = 48000.0;
        Cascade<kMaxSections> filter;
        Want was;
        bool known = false, fresh = true;
        float attackMs = -1.0f, releaseMs = -1.0f, attack = 0.1f, release = 0.01f;
        float envelope = 0.0f, average = -40.0f, heardFor = 0.0f, threshold = -30.0f, level = -100.0f;
    };
}

//==============================================================================
struct Eq::Impl
{
    struct Band
    {
        FadingFilter filter;
        Listener listener;
        Depth depth;
        float range = 0.0f;                             // the dynamic range, gliding; 0 = no dynamics
        bool listening = false;
    };

    double rate = 48000.0;
    int part = 32;                                      // dynamics move in steps of at most this many samples
    std::array<Band, limits::numBands> bands;
    std::array<BandMeter, limits::numBands> meters;
    std::array<std::atomic<bool>, limits::numBands> isSpectral {};
    std::array<std::atomic<float>, limits::numBands> ranges {};
    FadingFilter solo;
    SpectralDynamics spectral;
    DelayLine dryDelay;
    bool fresh = true;                                  // after a reset everything starts at its settings instead of gliding there
    bool prepared = false;

    void prepare (double sampleRate, bool withSpectral)
    {
        rate = sampleRate;
        part = rate < 60000.0 ? 32 : kMaxChunk;
        for (int b = 0; b < limits::numBands; ++b)
        {
            auto& band = bands[(size_t) b];
            band.filter.prepare (rate);
            band.listener.prepare (rate);
            band.depth.prepare (rate, b);
        }
        solo.prepare (rate);
        if (withSpectral) spectral.prepare (rate);
        else              spectral.release();
        dryDelay.prepare (2, juce::jmax (1, spectral.latencySamples()));
        dryDelay.setDelay (spectral.latencySamples());
        prepared = true;
        reset();
    }

    void reset() noexcept
    {
        for (auto& b : bands)
        {
            b.filter.reset();
            b.listener.reset();
            b.depth.reset();
            b.range = 0.0f;
            b.listening = false;
        }
        for (auto& m : meters) { m.dynDb = 0.0f; m.levelDb = -100.0f; }
        solo.reset();
        spectral.reset();
        dryDelay.reset();
        fresh = true;
    }

    void process (float* const* x, int n, const EqParams& p, int alone, bool trigger) noexcept
    {
        if (! prepared) return;
        const bool on = p.on && p.manualOn, withSpectral = spectral.isPrepared();
        std::array<bool, limits::numBands> awake {}, dynamic {};
        bool any = false, hear = false;
        for (size_t b = 0; b < bands.size(); ++b)
        {
            const auto& q = p.bands[b];
            auto& band = bands[b];
            const bool active = on && q.isActive();
            const bool perFrequency = active && withSpectral && q.isSpectral();
            if (withSpectral) spectral.setBand ((int) b, q, p.scale, perFrequency);
            if (perFrequency != isSpectral[b].load (std::memory_order_relaxed)) isSpectral[b].store (perFrequency, std::memory_order_relaxed);
            ranges[b].store (q.dynRange, std::memory_order_relaxed);
            if (! q.dynAuto) meters[b].thresholdDb.store (q.threshold, std::memory_order_relaxed);

            dynamic[b] = active && q.isDynamic() && ! perFrequency;
            const bool moving = dynamic[b] || ! juce::exactlyEqual (band.range, 0.0f);
            awake[b] = active || moving || band.filter.isAwake() || band.depth.isRunning();
            any = any || awake[b];
            hear = hear || moving;
        }
        // Solo plays a part of what goes into the bands, at the same moment as the finished sound
        Want listen;
        const bool soloing = p.on && alone >= 0 && alone < limits::numBands && p.bands[(size_t) alone].used;
        if (soloing)
        {
            listen = regionOf (p.bands[(size_t) alone]);
            if (! trigger && listen.shape == Shape::bandPass) listen.q = juce::jmax (0.4f, listen.q);
        }
        const bool listening = soloing || solo.isAwake();

        float dry[2][kMaxChunk];
        if (withSpectral || listening) for (int c = 0; c < 2; ++c) std::copy_n (x[c], n, dry[c]);

        if (any)
        {
            Pair y[kMaxChunk], in[kMaxChunk];
            toPairs (x[0], x[1], y, n);
            if (hear) std::copy_n (y, n, in);
            for (int pos = 0; pos < n; pos += part)
            {
                const int k = juce::jmin (part, n - pos);
                for (size_t b = 0; b < bands.size(); ++b) if (awake[b]) runBand (b, y + pos, in + pos, k, p.bands[b], on, dynamic[b], p.scale);
                fresh = false;
            }
            if (std::isfinite (y[n - 1].l() + y[n - 1].r())) fromPairs (y, x[0], x[1], n);
            else
            {
                // what is not a number would stay in the filters for good
                for (auto& b : bands) { b.filter.reset(); b.listener.reset(); b.depth.reset(); }
                for (int c = 0; c < 2; ++c) std::fill_n (x[c], n, 0.0f);
            }
        }
        if (withSpectral)
        {
            const float* heard[2] { dry[0], dry[1] };
            spectral.process (x, heard, n);
            for (int c = 0; c < 2; ++c) dryDelay.processChannel (c, dry[c], n);
            dryDelay.advance (n);
        }
        if (listening)
        {
            Pair source[kMaxChunk], y[kMaxChunk];
            toPairs (dry[0], dry[1], source, n);
            toPairs (x[0], x[1], y, n);
            solo.follow (listen, 0.0, n, false);
            solo.runListen (source, y, n);
            fromPairs (y, x[0], x[1], n);
        }
        fresh = false;
    }

    void runBand (size_t index, Pair* x, const Pair* in, int n, const BandParams& q, bool on, bool dynamic, float scale) noexcept
    {
        auto& band = bands[index];
        auto& meter = meters[index];

        // dynamics: the range glides in and out, the listener only works while there is one
        double dyn = 0.0;
        const float goal = dynamic ? q.dynRange : 0.0f;
        if (! juce::exactlyEqual (band.range, goal))
        {
            if (fresh) band.range = goal;
            else band.range += (1.0f - std::exp (-(float) n / (float) (rate * 0.008))) * (goal - band.range);
            if (std::abs (band.range - goal) < 0.005f) band.range = goal;
        }
        if (dynamic || ! juce::exactlyEqual (band.range, 0.0f))
        {
            if (! band.listening) { band.listener.reset(); band.listening = true; }
            const float now = band.range * band.listener.process (in, n, q);
            dyn = (double) now * scale;
            meter.dynDb.store (now, std::memory_order_relaxed);
            meter.levelDb.store (band.listener.levelDb(), std::memory_order_relaxed);
            meter.thresholdDb.store (band.listener.thresholdDb(), std::memory_order_relaxed);
        }
        else if (band.listening)
        {
            band.listening = false;
            meter.dynDb.store (0.0f, std::memory_order_relaxed);
            meter.levelDb.store (-100.0f, std::memory_order_relaxed);
        }

        Want w;
        const bool hasGain = st::dsp::eq::hasGain (q.shape);
        w.gainDb = hasGain ? q.gain * scale : 0.0f;
        // a band with gain that has none does nothing: left out, so the sound passes untouched
        w.active = on && q.isActive() && (! hasGain || ! juce::exactlyEqual (w.gainDb, 0.0f) || band.listening);
        w.shape = q.shape;
        w.order = st::dsp::eq::hasSlope (q.shape) ? slopeToOrder (q.slope) : 2;
        w.place = q.place;
        w.hz = q.freq;
        w.q = q.q;
        band.filter.follow (w, hasGain ? dyn : 0.0, n, fresh);

        const float depth = juce::jlimit (0.0f, 1.0f, q.depth * 0.01f);
        const bool filtering = band.filter.isAwake();
        if (filtering && ! band.depth.isRunning() && depth <= 0.0f && band.filter.isPlain()) { band.filter.runPlain (x, n); return; }
        if (! filtering && ! band.depth.isRunning()) return;
        Pair change[kMaxChunk];
        if (filtering) band.filter.runChange (x, change, n);
        band.depth.process (change, n, depth, hasGain && band.filter.gainNow() + dyn > 0.0, filtering, fresh);
        for (int i = 0; i < n; ++i) x[i] = x[i] + change[i];
    }
};

//==============================================================================
Eq::Eq() : impl (std::make_unique<Impl>()) {}
Eq::~Eq() = default;

void Eq::prepare (double sampleRate, bool spectral)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    spectralOn = spectral;
    profile.prepare (fs);
    impl->prepare (fs, spectral);
}

int Eq::latencySamples() const noexcept { return impl->spectral.latencySamples(); }
void Eq::reset() noexcept { profile.reset(); impl->reset(); }

void Eq::process (float* const* x, int n, const EqParams& p) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    auto layer = p.profile;
    layer.on = layer.on && p.on;
    for (int pos = 0; pos < n; pos += kMaxChunk)
    {
        const int k = juce::jmin (kMaxChunk, n - pos);
        float* y[2] { x[0] + pos, x[1] + pos };
        for (auto* c : y)
        {
            // Not a number, infinite or beyond +80 dBFS: none of that may get into a filter. (Their bits are the largest.)
            constexpr float limit = 1.0e4f;
            uint32_t most = 0;
            for (int i = 0; i < k; ++i) most = std::max (most, std::bit_cast<uint32_t> (c[i]) & 0x7fffffffu);
            if (most > std::bit_cast<uint32_t> (limit))
                for (int i = 0; i < k; ++i) c[i] = std::isfinite (c[i]) ? juce::jlimit (-limit, limit, c[i]) : 0.0f;
        }
        profile.process (y, k, layer);
        impl->process (y, k, p, soloBand.load (std::memory_order_relaxed), soloTrigger.load (std::memory_order_relaxed));
    }
}

//==============================================================================
float Eq::bandDb (const BandParams& p, float scale, float dynDb, double sampleRate, float hz) noexcept
{
    // The same designs as in the filters: the band with its own gain, and whole dB steps from there with what lies between
    // interpolated. They are kept per thread, as a display asks for hundreds of frequencies of a few bands.
    struct Entry
    {
        float freq = -1.0f, q = 0.0f, gain = 0.0f;
        int shape = -1, order = 0, step = 0;
        double rate = 0.0;
        Design design;
    };
    static thread_local std::array<Entry, 128> kept;
    const bool hasGain = st::dsp::eq::hasGain (p.shape);
    const int order = st::dsp::eq::hasSlope (p.shape) ? slopeToOrder (p.slope) : 2;
    const float gain = hasGain ? p.gain * scale : 0.0f;
    auto find = [&] (int step) -> const Design&
    {
        auto mix = [] (uint32_t h, uint32_t v) { h = (h ^ v) * 0x9E3779B1u; return h ^ (h >> 15); };
        uint32_t h = mix ((uint32_t) p.shape * 16u + (uint32_t) order, std::bit_cast<uint32_t> (p.freq));
        h = mix (mix (h, std::bit_cast<uint32_t> (p.q)), std::bit_cast<uint32_t> (gain));
        auto& e = kept[(size_t) ((h + (uint32_t) step) & 127u)];
        if (e.shape != (int) p.shape || e.order != order || e.step != step || ! juce::exactlyEqual (e.freq, p.freq) || ! juce::exactlyEqual (e.q, p.q)
            || ! juce::exactlyEqual (e.gain, gain) || ! juce::exactlyEqual (e.rate, sampleRate))
        {
            e.shape = (int) p.shape; e.order = order; e.step = step;
            e.freq = p.freq; e.q = p.q; e.gain = gain; e.rate = sampleRate;
            e.design = Design::make (p.shape, order, p.freq, p.q, (double) gain + step, sampleRate);
        }
        return e.design;
    };
    const double dyn = hasGain ? (double) dynDb * scale : 0.0, down = std::floor (dyn);
    if (juce::exactlyEqual (down, dyn)) return hasGain && juce::exactlyEqual ((double) gain + dyn, 0.0) ? 0.0f : find ((int) down).db (hz, sampleRate);
    const auto low = find ((int) down);
    return Design::between (low, find ((int) down + 1), dyn - down).db (hz, sampleRate);
}

float Eq::dynamicDb (int b) const noexcept
{
    if (b < 0 || b >= limits::numBands) return 0.0f;
    const auto i = (size_t) b;
    return (impl->isSpectral[i].load (std::memory_order_relaxed) ? impl->spectral.meters[i] : impl->meters[i]).dynDb.load (std::memory_order_relaxed);
}

float Eq::spectralDb (int b, float hz) const noexcept
{
    if (b < 0 || b >= limits::numBands) return 0.0f;
    const auto i = (size_t) b;
    if (! impl->isSpectral[i].load (std::memory_order_relaxed)) return dynamicDb (b);
    const float x = juce::jlimit (0.0f, (float) SpectralDynamics::kGrid - 1.001f, (std::log10 (juce::jmax (1.0f, hz) / 20.0f) / 3.0f) * (float) (SpectralDynamics::kGrid - 1));
    const auto k = (size_t) x;
    const auto& a = impl->spectral.amount[i];
    const float lo = a[k].load (std::memory_order_relaxed), hi = a[k + 1].load (std::memory_order_relaxed);
    return impl->ranges[i].load (std::memory_order_relaxed) * (lo + (x - (float) k) * (hi - lo));
}

float Eq::detectorDb (int b) const noexcept
{
    if (b < 0 || b >= limits::numBands) return -100.0f;
    const auto i = (size_t) b;
    return (impl->isSpectral[i].load (std::memory_order_relaxed) ? impl->spectral.meters[i] : impl->meters[i]).levelDb.load (std::memory_order_relaxed);
}

float Eq::thresholdDb (int b) const noexcept
{
    if (b < 0 || b >= limits::numBands) return -30.0f;
    const auto i = (size_t) b;
    return (impl->isSpectral[i].load (std::memory_order_relaxed) ? impl->spectral.meters[i] : impl->meters[i]).thresholdDb.load (std::memory_order_relaxed);
}

} // namespace stag
