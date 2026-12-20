#include "VirtualMics.h"
#include "MicConvolver.h"
#include "MovingFilter.h"

namespace stag
{

using namespace st::dsp;

namespace
{
    /** The latest settings, from the audio thread to the worker, without locks. */
    struct Mailbox
    {
        void put (const MicsParams& p) noexcept { slots[(size_t) writing] = p; writing = shared.exchange (writing | 4, std::memory_order_acq_rel) & 3; }
        bool take (MicsParams& p) noexcept
        {
            if ((shared.load (std::memory_order_acquire) & 4) == 0) return false;
            reading = shared.exchange (reading, std::memory_order_acq_rel) & 3;
            p = slots[(size_t) reading];
            return true;
        }
        std::array<MicsParams, 3> slots;
        std::atomic<int> shared { 1 };
        int writing = 0, reading = 2;
    };

    /** A hard pick makes a pickup quack: for a moment the middle stands far above what it was before. Holds back just that. */
    struct Quack
    {
        void prepare (double sampleRate) noexcept
        {
            fs = sampleRate;
            band.prepare (1);
            band.setParameters (BiquadType::bandPass, fs, 2100.0, 0.6);
            rise = onePoleCoeff (0.4, fs);
            fall = onePoleCoeff (45.0, fs);
            usual = onePoleCoeff (350.0, fs);
            down = onePoleCoeff (1.2, fs / kStep);
            up = onePoleCoeff (30.0, fs / kStep);
            reset();
        }
        void reset() noexcept { band.reset(); filter.reset(); peak = 0.0f; level = 0.0f; db = 0.0f; runs = false; }
        void process (float* x, int n, float most) noexcept
        {
            for (int pos = 0; pos < n; pos += kStep)
            {
                const int m = juce::jmin (kStep, n - pos);
                for (int i = 0; i < m; ++i)
                {
                    const float v = std::abs (band.processSample (0, x[pos + i]));
                    peak += (v > peak ? rise : fall) * (v - peak);
                    level += usual * (v - level);
                }
                const float over = fastGainToDb (peak) - juce::jmax (-36.0f, fastGainToDb (level)) - 11.0f;      // soft notes out of silence pass
                const float want = over > 0.0f ? -juce::jmin (most, 0.5f * over) : 0.0f;
                db += (want < db ? down : up) * (want - db);
                if (want > -0.001f && db > -0.01f) db = 0.0f;
                if (db < 0.0f) { filter.set (SvfMode::bell, fs, 2100.0f, 0.7f, db); filter.process (0, x + pos, m); runs = true; }
                else if (runs) { runs = false; filter.reset(); }
            }
        }
        static constexpr int kStep = 16;
        double fs = 48000.0;
        Biquad band;
        MovingFilter filter;
        float rise = 0, fall = 0, usual = 0, down = 0, up = 0, peak = 0, level = 0, db = 0;
        bool runs = false;
    };
}

//==============================================================================
struct VirtualMics::Impl : private juce::Thread
{
    Impl() : juce::Thread ("ST AG mics") {}
    ~Impl() override { stopThread (4000); }

    void prepare (double sampleRate, const MicsParams& p)
    {
        stopThread (4000);
        fs = sampleRate;
        const int partition = fs < 50000.0 ? 64 : fs < 100000.0 ? 128 : 256;
        const int length = juce::roundToInt (std::ceil (MicDesigner::responseMs * 0.001 * fs / partition)) * partition;
        designer.prepare (fs, length);
        for (auto& ir : irs) ir.assign ((size_t) length, 0.0f);
        convolver.prepare (partition, length, (int) (fs * 0.028));
        quack.prepare (fs);
        for (auto* g : gains()) g->prepare (fs, 25.0);
        haveDesign = false;
        makeNow (p);
        sent = p;
        reset();
        startThread (juce::Thread::Priority::normal);
    }

    void reset() noexcept
    {
        convolver.reset();
        quack.reset();
        first = true;
        running = false;
    }

    //==============================================================================
    /** Designs and hands over the responses for these settings, unless they are the ones that are there. */
    void makeNow (const MicsParams& p)
    {
        if (haveDesign && MicDesigner::same (p, designed)) return;
        designer.design (p, irs, balance);
        convolver.write (irs, balance);
        designed = p;
        haveDesign = true;
    }

    void run() override
    {
        MicsParams p;
        while (! threadShouldExit())
        {
            int pause = 16;
            if (! offline.load() && mailbox.take (p))
            {
                const auto start = juce::Time::getMillisecondCounterHiRes();
                {
                    const juce::ScopedLock sl (designing);
                    if (! offline.load()) makeNow (p);           // from then on process() takes care of it
                }
                pause = juce::jlimit (4, 33, 33 - (int) (juce::Time::getMillisecondCounterHiRes() - start));      // 30 times a second is plenty
            }
            wait (pause);
        }
    }

    /** Tells the worker about new settings. Offline the responses are made on the spot: the next ones as soon as the last ones
        have been faded in, so a bounce always comes out the same. */
    void track (const MicsParams& p) noexcept
    {
        if (offline.load())
        {
            resend = true;
            if (! p.on || convolver.isChanging()) return;
            const juce::ScopedLock sl (designing);
            makeNow (p);
        }
        else if (resend || ! MicDesigner::same (p, sent))
        {
            resend = false;
            sent = p;
            mailbox.put (p);
        }
    }

    //==============================================================================
    void process (float* const* x, int n, const MicsParams& p, std::array<PeakTap, numMics>& rings) noexcept
    {
        track (p);
        if (! p.on && ! running)
        {
            if (first) { dry.setCurrentAndTarget (1.0f); for (auto& m : wet) for (auto& w : m) w.setCurrentAndTarget (0.0f); }
            first = false;
            return;
        }
        if (! running)
        {
            // starts with an empty memory (what it still knows is from long ago) and with the newest responses
            convolver.reset();
            quack.reset();
            running = true;
        }

        setTargets (p);
        if (first)          // after a reset it starts at its levels; switched on while playing it comes up from the plain pickup
        {
            first = false;
            for (auto* g : gains()) g->setCurrentAndTarget (g->getTarget());
        }

        float in[kMaxChunk], a[kMaxChunk], b[kMaxChunk];
        makeFinite (x, n);
        for (int i = 0; i < n; ++i) in[i] = 0.5f * (x[0][i] + x[1][i]);
        quack.process (in, n, p.guitar.style == GuitarStyle::fingers ? 4.5f : 6.5f);
        float* out[numMics] { a, b };
        convolver.process (in, out, n);

        for (int m = 0; m < numMics; ++m)
        {
            float top = 0.0f;
            for (int i = 0; i < n; ++i) top = juce::jmax (top, std::abs (out[m][i]));
            rings[(size_t) m].push (top * ringLevel[m]);
        }

        bool moving = false;
        for (auto* g : gains()) moving = moving || g->isSmoothing();
        if (moving)
            for (int i = 0; i < n; ++i)
            {
                const float d = dry.getNext();
                x[0][i] = x[0][i] * d + a[i] * wet[0][0].getNext() + b[i] * wet[1][0].getNext();
                x[1][i] = x[1][i] * d + a[i] * wet[0][1].getNext() + b[i] * wet[1][1].getNext();
            }
        else
            for (int c = 0; c < 2; ++c)
            {
                const float d = dry.getCurrent(), one = wet[0][c].getCurrent(), two = wet[1][c].getCurrent();
                for (int i = 0; i < n; ++i) x[c][i] = x[c][i] * d + a[i] * one + b[i] * two;
            }

        if (! p.on && ! moving) running = false;
    }

    void setTargets (const MicsParams& p) noexcept
    {
        // A mic's level counts as it is, and together the mics are as loud as the pickup would be at the level of the louder
        // one. The balance of the responses tells how loud any mix is, so moving the blend changes the tone, not the loudness.
        const auto& s = convolver.balance();
        float g[numMics][2], loudest = 0.0f;
        for (int m = 0; m < numMics; ++m)
        {
            const auto& mic = p.mics[(size_t) m];
            const float level = mic.on ? dbToGain (mic.levelDb) : 0.0f;
            const auto [left, right] = equalPowerPan (mic.pan);
            g[m][0] = level * 1.4142136f * left;
            g[m][1] = level * 1.4142136f * right;
            const float l = level * s.distanceGain[m], l2 = l * l, l4 = l2 * l2;
            loudest += l4 * l4;
        }
        loudest = std::pow (loudest, 0.125f);
        const bool any = p.on && loudest > 1.0e-6f;
        const float b = any ? juce::jlimit (0.0f, 1.0f, p.blend) : 0.0f;

        float power = 0.0f, shared = 0.0f;
        for (int c = 0; c < 2; ++c)
        {
            power += 0.5f * (g[0][c] * g[0][c] * s.power[0] + g[1][c] * g[1][c] * s.power[1] + 2.0f * g[0][c] * g[1][c] * s.together);
            shared += 0.5f * (g[0][c] * s.withPickup[0] + g[1][c] * s.withPickup[1]);
        }
        const float norm = any ? loudest / std::sqrt (juce::jmax (1.0e-9f, power)) : 0.0f;
        const float mixed = (1.0f - b) * (1.0f - b) + 2.0f * b * (1.0f - b) * norm * shared + b * b * norm * norm * power;
        const float wanted = b > 0.0f ? std::pow (1.03f * loudest, b) : 1.0f;               // 1.03: half way between bright and dark pickups
        const float makeup = b > 0.0f ? juce::jlimit (0.25f, 4.0f, wanted / std::sqrt (juce::jmax (1.0e-9f, mixed))) : 1.0f;

        dry.setTarget (makeup * (1.0f - b));
        for (int m = 0; m < numMics; ++m)
        {
            for (int c = 0; c < 2; ++c) wet[m][c].setTarget (makeup * b * norm * g[m][c]);
            ringLevel[m] = p.mics[(size_t) m].on ? norm * dbToGain (p.mics[(size_t) m].levelDb) : 0.0f;
        }
    }

    std::array<LinearSmoother*, 5> gains() noexcept { return { &dry, &wet[0][0], &wet[0][1], &wet[1][0], &wet[1][1] }; }

    double fs = 48000.0;
    std::atomic<bool> offline { false };

    // the worker's; prepare() while it stands still and process() while offline use them too
    juce::CriticalSection designing;
    MicDesigner designer;
    std::array<std::vector<float>, numMics> irs;
    MicBalance balance;
    MicsParams designed;
    bool haveDesign = false;

    // audio thread
    Mailbox mailbox;
    MicsParams sent;
    MicConvolver convolver;
    Quack quack;
    LinearSmoother dry { 1.0f }, wet[numMics][2];
    float ringLevel[numMics] {};
    bool first = true, running = false, resend = false;
};

//==============================================================================
VirtualMics::VirtualMics() : impl (std::make_unique<Impl>()) {}
VirtualMics::~VirtualMics() = default;
void VirtualMics::prepare (double sampleRate, const MicsParams& p) { impl->prepare (sampleRate, p); }
void VirtualMics::reset() noexcept { impl->reset(); }
void VirtualMics::setOffline (bool b) noexcept { impl->offline.store (b); }
void VirtualMics::process (float* const* x, int n, const MicsParams& p) noexcept { impl->process (x, n, p, peaks); }

float VirtualMics::modelDb (MicModel model, float hz) noexcept { return sound::micDb (model, hz); }
float VirtualMics::placedDb (const MicParams& p, float hz) noexcept { return sound::PlacedTone (p).db (hz); }
float VirtualMics::offsetMs (const MicsParams& p) noexcept
{
    // between the mics; with only one of them on, between that mic and the pickup
    const float a = p.mics[0].on ? sound::pathCm (p.mics[0]) : 0.0f, b = p.mics[1].on ? sound::pathCm (p.mics[1]) : 0.0f;
    return std::abs (a - b) / sound::cmPerMs;
}

} // namespace stag
