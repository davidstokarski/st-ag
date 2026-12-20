#include "Profile.h"
#include "EqFilter.h"

namespace stag
{

using namespace st::dsp;
using eqdsp::Pair;

namespace
{
    constexpr int kBands = profilebands::count;
    constexpr int kPoints = 2 * kBands - 1;             // the curve is followed at the bands and half way between them
    constexpr double kBellQ = 3.2;

    //==============================================================================
    // Profiles: the average spectrum of finished acoustic guitar tracks per 1/3 octave
    //==============================================================================
    /** A neutral, natural track: body from 100 to 250 Hz, then 4 dB less per octave, air up to 10 kHz. */
    constexpr ProfileCurve kNeutral {
        -23.0f, -13.5f,  -5.5f,  -1.5f,  -0.2f,   0.0f,  -0.4f,  -1.1f,  -2.0f,      //  50 .. 315 Hz
         -3.1f,  -4.3f,  -5.5f,  -6.7f,  -7.8f,  -8.9f, -10.0f, -11.1f, -12.3f,      // 400 .. 2.5 kHz
        -13.6f, -15.0f, -16.5f, -18.1f, -19.8f, -22.0f, -25.4f, -30.5f };            // 3.2 .. 16 kHz
    /** Its natural slope alone, without the ends rolling off: the zero line of the thumbnails. */
    constexpr ProfileCurve kSlope {
          0.6f,   0.5f,   0.4f,   0.2f,   0.0f,  -0.1f,  -0.4f,  -1.1f,  -2.0f,
         -3.1f,  -4.3f,  -5.5f,  -6.7f,  -7.8f,  -8.9f, -10.0f, -11.1f, -12.3f,
        -13.6f, -15.0f, -16.5f, -18.1f, -19.7f, -21.3f, -22.9f, -24.5f };

    struct Point { float hz, db; };
    using Points = std::array<Point, 11>;               // ends with the first 0 Hz
    /** In the order of profileNames, as differences to the neutral track. */
    constexpr std::array<Points, 8> kDifferences { {
        /* Balanced     */ { { { 1000, 0.0f } } },
        /* Warm         */ { { { 50, 1.0f }, { 80, 2.0f }, { 125, 3.8f }, { 190, 4.4f }, { 270, 3.0f }, { 450, 1.0f }, { 1000, 0.0f }, { 2500, -1.0f }, { 5000, -3.2f }, { 9000, -5.5f }, { 16000, -8.5f } } },
        /* Bright Strum */ { { { 50, -12.0f }, { 80, -9.0f }, { 115, -6.0f }, { 170, -4.2f }, { 270, -3.0f }, { 450, -2.0f }, { 1000, -0.3f }, { 2500, 1.2f }, { 5000, 4.0f }, { 8500, 5.8f }, { 16000, 5.5f } } },
        /* Fingerstyle  */ { { { 50, 2.5f }, { 85, 3.2f }, { 125, 2.6f }, { 230, 0.5f }, { 420, -1.8f }, { 900, -0.8f }, { 2000, 2.0f }, { 3000, 3.0f }, { 5000, 0.8f }, { 8000, 0.6f }, { 14000, 3.4f } } },
        /* Folk         */ { { { 50, -9.0f }, { 80, -5.5f }, { 125, -2.8f }, { 210, 0.0f }, { 360, 2.6f }, { 700, 3.8f }, { 1300, 3.6f }, { 2200, 2.0f }, { 4000, 0.0f }, { 8000, -2.0f }, { 16000, -5.0f } } },
        /* Pop Layer    */ { { { 50, -34.0f }, { 80, -26.0f }, { 120, -17.5f }, { 175, -9.5f }, { 260, -5.6f }, { 400, -6.2f }, { 620, -4.0f }, { 1400, 0.0f }, { 3500, 3.0f }, { 8000, 6.2f }, { 16000, 8.0f } } },
        /* Solo         */ { { { 50, 9.0f }, { 80, 4.8f }, { 120, 3.4f }, { 200, 0.8f }, { 400, -2.2f }, { 800, -1.2f }, { 2000, 1.2f }, { 3800, 2.4f }, { 7000, 2.2f }, { 11000, 4.0f }, { 16000, 7.0f } } },
        /* Vintage      */ { { { 50, -16.0f }, { 70, -10.0f }, { 95, -4.5f }, { 150, -0.5f }, { 300, 1.8f }, { 650, 3.4f }, { 1300, 3.6f }, { 2600, 1.6f }, { 4500, -1.0f }, { 7500, -6.0f }, { 16000, -20.0f } } } } };

    float differenceDb (const Points& points, double hz) noexcept
    {
        if (hz <= points[0].hz) return points[0].db;
        for (size_t i = 1; i < points.size() && points[i].hz > 0.0f; ++i)
            if (hz <= points[i].hz)
            {
                const double x = std::log (hz / points[i - 1].hz) / std::log ((double) points[i].hz / points[i - 1].hz);
                return points[i - 1].db + (float) (x * x * (3.0 - 2.0 * x)) * (points[i].db - points[i - 1].db);
            }
        size_t last = 0;
        while (last + 1 < points.size() && points[last + 1].hz > 0.0f) ++last;
        return points[last].db;
    }

    /** How the ear weighs a frequency in loudness (the filter of the usual loudness meters), in dB. */
    double loudnessWeight (double hz) noexcept
    {
        const double f = hz / 1681.97, g = hz / 38.135;
        const std::complex<double> shelf = std::complex<double> (1.0 - 1.5849 * f * f, 1.2587 * f / 0.7072) / std::complex<double> (1.0 - f * f, f / 0.7072);
        const std::complex<double> lowCut = std::complex<double> (-g * g, 0.0) / std::complex<double> (1.0 - g * g, g / 0.5003);
        return 20.0 * std::log10 (std::abs (shelf * lowCut));
    }

    /** Power response of a bell: (y + high) / (y + low) with y = (f / f0 - f0 / f)^2. */
    struct Bell
    {
        double high = 1.0, low = 1.0;
        static Bell of (double gainDb) noexcept
        {
            const double a = std::exp (gainDb * 0.11512925464970228), q = 1.0 / (kBellQ * kBellQ);
            return { a * q, q / a };
        }
        double power (double y) const noexcept { return (y + high) / (y + low); }
    };
    double distance (double hz, double centre) noexcept { const double r = hz / centre - centre / hz; return r * r; }

    /** What never changes: the profiles per band, and how the bells add up. Built on first use (prepare() makes sure of it). */
    struct Tables
    {
        std::array<ProfileCurve, 8> spectrum, thumbnail;
        std::array<double, (size_t) kBands> centre, weight;         // Hz; loudness as a power factor
        std::array<float, (size_t) kBands> mostBoost;
        std::array<std::array<double, (size_t) kBands>, (size_t) kPoints> apart;         // distance (point, bell)
        std::array<std::array<float, (size_t) kPoints>, (size_t) kBands> fit;            // wanted curve -> gains of the bells

        Tables()
        {
            for (int b = 0; b < kBands; ++b)
            {
                const double hz = profilebands::freq (b);
                centre[(size_t) b] = hz;
                weight[(size_t) b] = std::pow (10.0, 0.1 * loudnessWeight (hz));
                for (size_t t = 0; t < spectrum.size(); ++t)
                {
                    spectrum[t][(size_t) b] = kNeutral[(size_t) b] + differenceDb (kDifferences[t], hz);
                    thumbnail[t][(size_t) b] = spectrum[t][(size_t) b] - kSlope[(size_t) b];
                }
                // below the lowest string there is only rumble, at the very top mostly hiss
                const float low = juce::jlimit (0.0f, 1.0f, (float) std::log2 (hz / 40.0));
                const float high = juce::jlimit (0.0f, 1.0f, (float) std::log2 (hz / 10000.0) * 1.2f);
                mostBoost[(size_t) b] = 8.5f * (0.15f + 0.85f * low) * (1.0f - 0.45f * high);
            }
            // The bells overlap. Least squares over the bands and the points between them (a small price on the gains keeps
            // neighbours from working against each other) turns a wanted curve into the gains that add up to it.
            constexpr size_t n = (size_t) kBands, m = (size_t) kPoints;
            std::vector<std::array<double, n>> a (m);
            const auto bell = Bell::of (4.0);
            for (size_t p = 0; p < m; ++p)
                for (size_t b = 0; b < n; ++b)
                {
                    apart[p][b] = distance (50.0 * std::exp2 ((double) p / 6.0), centre[b]);
                    a[p][b] = 10.0 * std::log10 (bell.power (apart[p][b])) / 4.0;
                }
            std::vector<std::vector<double>> s (n, std::vector<double> (n + m, 0.0));
            for (size_t i = 0; i < n; ++i)
            {
                for (size_t j = 0; j < n; ++j) for (size_t p = 0; p < m; ++p) s[i][j] += a[p][i] * a[p][j];
                s[i][i] += 1.0e-3;
                for (size_t p = 0; p < m; ++p) s[i][n + p] = a[p][i];
            }
            for (size_t i = 0; i < n; ++i)                          // positive definite: no pivoting needed
            {
                const double d = s[i][i];
                for (auto& v : s[i]) v /= d;
                for (size_t r = 0; r < n; ++r)
                {
                    const double k = s[r][i];
                    if (r != i) for (size_t c = i; c < n + m; ++c) s[r][c] -= k * s[i][c];
                }
            }
            for (size_t i = 0; i < n; ++i) for (size_t p = 0; p < m; ++p) fit[i][p] = (float) s[i][n + p];
        }
    };
    const Tables& tables() { static const Tables t; return t; }

    const ProfileCurve& spectrumOf (int target) noexcept { return tables().spectrum[(size_t) juce::jlimit (0, 7, target)]; }

    double loudness (const ProfileCurve& c) noexcept
    {
        double sum = 1.0e-12;
        for (size_t b = 0; b < c.size(); ++b) sum += tables().weight[b] * std::exp (0.23025850929940457 * c[b]);
        return 4.342944819032518 * std::log (sum);
    }

    /** Comes closer and closer to the limit instead of stopping at it. */
    float limited (float v, float most) noexcept
    {
        constexpr float straight = 0.6f;
        if (most <= 0.0f) return 0.0f;
        const float r = v / most;
        return r <= straight ? v : most * (straight + (1.0f - straight) * std::tanh ((r - straight) / (1.0f - straight)));
    }

    /** The most each band may be boosted for this guitar: nothing where nothing was heard. */
    ProfileCurve boostLimits (const ProfileCurve& guitar) noexcept
    {
        const float top = *std::max_element (guitar.begin(), guitar.end());
        ProfileCurve c;
        for (int b = 0; b < kBands; ++b)
        {
            // what a string's neighbour leaves in an empty band is further up in the bass than hiss is at the top
            const float nothing = b < 4 ? -32.0f : -58.0f;
            c[(size_t) b] = tables().mostBoost[(size_t) b] * juce::jlimit (0.0f, 1.0f, (guitar[(size_t) b] - top - nothing) / 12.0f);
        }
        return c;
    }
    constexpr float kMostCut = 12.0f;

    /** The full match per band: the profile at the loudness of the guitar, minus the guitar. */
    ProfileCurve match (const ProfileCurve& guitar, int target, const ProfileCurve& boost) noexcept
    {
        const auto& goal = spectrumOf (target);
        const float level = (float) (loudness (guitar) - loudness (goal));
        ProfileCurve c;
        for (size_t b = 0; b < c.size(); ++b)
        {
            const float d = goal[b] + level - guitar[b];
            c[b] = d > 0.0f ? limited (d, boost[b]) : -limited (-d, kMostCut);
        }
        return c;
    }

    /** Gains of the bells and the level that goes with them: the whole correction. */
    struct Correction
    {
        std::array<float, (size_t) kBands> gain {};
        float levelDb = 0.0f;
    };

    /** The curve that is wanted: evened out over frequency and scaled, but not yet level-matched. */
    ProfileCurve wanted (const ProfileCurve& guitar, const ProfileParams& p) noexcept
    {
        const auto boost = boostLimits (guitar);
        const auto raw = match (guitar, p.target, boost);
        // Smooth: a bell over log frequency, from a seventh of an octave (the bands as they are) to an octave and a half
        const float sigma = 3.0f * 0.14f * std::pow (11.0f, juce::jlimit (0.0f, 1.0f, p.smooth));        // in bands
        std::array<float, (size_t) kBands> w;
        for (size_t o = 0; o < w.size(); ++o) w[o] = std::exp (-0.5f * (float) (o * o) / (sigma * sigma));
        ProfileCurve out;
        for (int b = 0; b < kBands; ++b)
        {
            float sum = 0.0f, weight = 0.0f;
            for (int i = 0; i < kBands; ++i)
            {
                const float v = w[(size_t) std::abs (i - b)];
                sum += v * raw[(size_t) i];
                weight += v;
            }
            const float v = sum / weight;
            out[(size_t) b] = juce::jlimit (0.0f, 1.0f, p.blend) * (v > 0.0f ? juce::jmin (v, boost[(size_t) b]) : v);
        }
        return out;
    }

    float throughBands (const ProfileCurve& c, double position) noexcept
    {
        const double x = juce::jlimit (0.0, (double) kBands - 1.0, position);
        const int i = juce::jlimit (0, kBands - 2, (int) x);
        const float t = (float) (x - i), t2 = t * t, t3 = t2 * t;
        const float a = c[(size_t) juce::jmax (0, i - 1)], b = c[(size_t) i], d = c[(size_t) i + 1], e = c[(size_t) juce::jmin (kBands - 1, i + 2)];
        const float m1 = 0.5f * (d - a), m2 = 0.5f * (e - b);
        return (2 * t3 - 3 * t2 + 1) * b + (t3 - 2 * t2 + t) * m1 + (-2 * t3 + 3 * t2) * d + (t3 - t2) * m2;
    }

    Correction correct (const ProfileCurve& guitar, const ProfileParams& p) noexcept
    {
        Correction c;
        if (! p.on || p.blend <= 0.0f) return c;
        const auto& t = tables();
        const auto want = wanted (guitar, p);
        std::array<float, (size_t) kPoints> open;                   // what is still missing
        for (int i = 0; i < kPoints; ++i) open[(size_t) i] = i % 2 == 0 ? want[(size_t) (i / 2)] : throughBands (want, 0.5 * i);
        const auto goal = open;
        // bells don't scale exactly with their gain: two more rounds on what is left over
        std::array<float, (size_t) kPoints> is;
        for (int round = 0; round < 3; ++round)
        {
            for (size_t b = 0; b < (size_t) kBands; ++b)
            {
                float g = 0.0f;
                for (size_t i = 0; i < (size_t) kPoints; ++i) g += t.fit[b][i] * open[i];
                c.gain[b] = juce::jlimit (-18.0f, 18.0f, c.gain[b] + g);
            }
            std::array<Bell, (size_t) kBands> bells;
            for (size_t b = 0; b < (size_t) kBands; ++b) bells[b] = Bell::of (c.gain[b]);
            for (size_t i = 0; i < (size_t) kPoints; ++i)
            {
                double num = 1.0, den = 1.0;
                for (size_t b = 0; b < (size_t) kBands; ++b) { num *= t.apart[i][b] + bells[b].high; den *= t.apart[i][b] + bells[b].low; }
                is[i] = powerToDb ((float) (num / den));
                open[i] = goal[i] - is[i];
            }
        }
        // a profile changes the tone, not the loudness
        ProfileCurve after;
        for (size_t b = 0; b < after.size(); ++b) after[b] = guitar[b] + is[2 * b];
        c.levelDb = juce::jlimit (-9.0f, 9.0f, (float) (loudness (guitar) - loudness (after)));
        return c;
    }

    double bandPosition (double hz) noexcept { return 3.0 * std::log2 (juce::jmax (1.0, hz) / 50.0); }

    bool same (const ProfileCurve& a, const ProfileCurve& b) noexcept { return std::memcmp (a.data(), b.data(), sizeof (float) * a.size()) == 0; }
    bool same (const ProfileParams& a, const ProfileParams& b) noexcept
    {
        return a.on == b.on && a.target == b.target && juce::exactlyEqual (a.blend, b.blend) && juce::exactlyEqual (a.smooth, b.smooth);
    }

    /** The displays ask for one frequency after the other: what was worked out for the last question is kept per thread. */
    template <typename Key, typename Value>
    struct Last
    {
        Key key {};
        Value value {};
        bool valid = false;
        template <typename Make>
        const Value& get (const Key& k, Make&& make) noexcept
        {
            if (! valid || ! (key == k)) { key = k; value = make(); valid = true; }
            return value;
        }
    };
}

//==============================================================================
float Profile::curveDb (const ProfileCurve& c, float hz) noexcept { return throughBands (c, bandPosition (hz)); }

namespace
{
    /** Beyond the outermost bands the line goes on as it ends there. */
    float extended (const ProfileCurve& c, float hz) noexcept
    {
        const double x = bandPosition (hz);
        const float over = x < 0.0 ? (float) -x * (c[0] - c[1]) : x > kBands - 1 ? (float) (x - (kBands - 1)) * (c[kBands - 1] - c[kBands - 2]) : 0.0f;
        return juce::jmax (-60.0f, throughBands (c, x) + juce::jmin (0.0f, over));
    }
}
float Profile::targetDb (int target, float hz) noexcept { return extended (tables().thumbnail[(size_t) juce::jlimit (0, 7, target)], hz); }
float Profile::targetSpectrumDb (int target, float hz) noexcept { return extended (spectrumOf (target), hz); }

float Profile::rawDb (const ProfileCurve& guitar, int target, float hz) noexcept
{
    struct Key { ProfileCurve guitar; int target = -1; bool operator== (const Key& o) const noexcept { return target == o.target && same (guitar, o.guitar); } };
    static thread_local Last<Key, ProfileCurve> last;
    const auto& c = last.get ({ guitar, target }, [&] { return match (guitar, target, boostLimits (guitar)); });
    // nothing is known beyond the outermost bands: back to 0 within an octave
    const double x = bandPosition (hz);
    const float fade = (float) juce::jlimit (0.0, 1.0, 1.0 - juce::jmax (-x, x - (kBands - 1)) / 3.0);
    return throughBands (c, x) * fade * fade * (3.0f - 2.0f * fade);
}

float Profile::appliedDb (const ProfileCurve& guitar, bool isKnown, const ProfileParams& p, float hz) noexcept
{
    if (! isKnown || ! p.on || p.blend <= 0.0f) return 0.0f;
    struct Key { ProfileCurve guitar; ProfileParams params; bool operator== (const Key& o) const noexcept { return same (params, o.params) && same (guitar, o.guitar); } };
    struct Value { std::array<Bell, (size_t) kBands> bells; double level = 0.0; };
    static thread_local Last<Key, Value> last;
    const auto& v = last.get ({ guitar, p }, [&]
    {
        const auto c = correct (guitar, p);
        Value r;
        for (size_t b = 0; b < r.bells.size(); ++b) r.bells[b] = Bell::of (c.gain[b]);
        r.level = c.levelDb;
        return r;
    });
    double num = 1.0, den = 1.0;
    const double f = juce::jmax (1.0f, hz), period = 1.0 / f;
    const auto& centre = tables().centre;
    static const auto inverse = [] { std::array<double, (size_t) kBands> i; for (int b = 0; b < kBands; ++b) i[(size_t) b] = 1.0 / profilebands::freq (b); return i; }();
    for (size_t b = 0; b < v.bells.size(); ++b)
    {
        const double r = f * inverse[b] - centre[b] * period, y = r * r;
        num *= y + v.bells[b].high;
        den *= y + v.bells[b].low;
    }
    return (float) (v.level + 10.0 * std::log10 (num / den));
}

//==============================================================================
struct Profile::Impl
{
    // the correction
    static constexpr int kSteps = 18;                               // dB up and down
    std::vector<BiquadCoeffs> bells;                                // of every band at every whole dB: gliding costs no design
    int usable = 0;                                                 // bands below Nyquist
    std::array<float, (size_t) kBands> gain {}, goal {};
    float level = 0.0f, levelGoal = 0.0f, levelGain = 1.0f;
    eqdsp::Cascade<kBands> filter;
    ProfileParams last;
    uint32_t lastVersion = 0;
    bool fresh = true, awake = false;

    // listening
    std::vector<eqdsp::Cascade<2>> ears;                            // 1/3-octave band passes
    std::array<double, (size_t) kBands> earGain {};
    static constexpr int kLevels = 100;                             // dB steps below +10 dBFS
    struct Heap { int frames = 0; std::array<double, (size_t) kBands> power {}; };
    std::vector<Heap> heaps;                                        // frames sorted by how loud they were
    std::array<double, (size_t) kBands> framePower {};
    double frameEnergy = 0.0;
    int frameLength = 960, frameFill = 0;
    std::array<float, (size_t) kBands> shown {};

    const BiquadCoeffs& bell (int band, int db) const noexcept { return bells[(size_t) (band * (2 * kSteps + 1) + db + kSteps)]; }

    void designBells (double rate)
    {
        usable = 0;
        while (usable < kBands && profilebands::freq (usable) < rate * 0.45) ++usable;
        bells.assign ((size_t) (kBands * (2 * kSteps + 1)), {});
        for (int b = 0; b < usable; ++b)
            for (int g = -kSteps; g <= kSteps; ++g)
            {
                auto& c = bells[(size_t) (b * (2 * kSteps + 1) + g + kSteps)];
                c = eqdsp::Design::make (Shape::bell, 2, profilebands::freq (b), kBellQ, g, rate).sections[0];
                if (g == 0) { c.b0 = 1.0; c.b1 = c.a1; c.b2 = c.a2; }          // really nothing
            }
    }

    void designEars (double rate)
    {
        ears.resize ((size_t) kBands);
        for (int b = 0; b < usable; ++b)
        {
            // Butterworth band pass of fourth order, 1/3 octave wide, as two resonances next to each other
            const double width = std::exp2 (1.0 / 6.0) - std::exp2 (-1.0 / 6.0);
            const std::complex<double> p = std::polar (width, 0.75 * kPi), root = std::sqrt (p * p - 4.0);
            BiquadCoeffs c[2];
            for (int k = 0; k < 2; ++k)
            {
                const auto s = 0.5 * (p + (k == 0 ? root : -root));
                c[k] = BiquadCoeffs::design (BiquadType::bandPass, rate, juce::jmin (0.49 * rate, profilebands::freq (b) * std::abs (s)), std::abs (s) / (-2.0 * s.real()));
            }
            ears[(size_t) b].set (c, 2, false);
            // A filter near Nyquist gets narrower: counted so that an even spectrum reads the same in every band, at every rate.
            double sum = 0.0;
            constexpr int steps = 600;
            for (int i = 0; i < steps; ++i)
            {
                const double hz = profilebands::freq (b) * std::exp2 (4.0 * (i + 0.5) / steps - 2.0);
                if (hz < 0.5 * rate) sum += std::norm (c[0].response (hz, rate) * c[1].response (hz, rate));
            }
            earGain[(size_t) b] = 1.0 / (sum * 4.0 / steps * 3.0);
        }
    }

    void resetEars() noexcept
    {
        for (auto& e : ears) e.reset();
        framePower.fill (0.0);
        frameEnergy = 0.0;
        frameFill = 0;
    }
    void forget() noexcept
    {
        resetEars();
        for (auto& h : heaps) { h.frames = 0; h.power.fill (0.0); }
        shown.fill (kFloorDb);
    }

    /** The average of all frames with playing in them, and how many they are. */
    int average (ProfileCurve& out) const noexcept
    {
        // Playing = what is at most 24 dB below the loud frames; quieter ones are pauses or chords ringing out. Loud is what
        // at least 0.3 s of frames reach, so plugging the cable in doesn't count.
        int top = 0, frames = 0;
        for (; top < kLevels; ++top) if ((frames += heaps[(size_t) top].frames) >= 15) break;
        out.fill (kFloorDb);
        frames = 0;
        std::array<double, (size_t) kBands> sum {};
        for (int h = 0; h < juce::jmin (kLevels, top + 24); ++h)
        {
            if (heaps[(size_t) h].frames == 0) continue;
            frames += heaps[(size_t) h].frames;
            for (size_t b = 0; b < sum.size(); ++b) sum[b] += heaps[(size_t) h].power[b];
        }
        if (frames == 0) return 0;
        const double loudest = *std::max_element (sum.begin(), sum.end());
        if (loudest <= 0.0) return 0;
        for (size_t b = 0; b < sum.size(); ++b) out[b] = (float) juce::jmax ((double) kFloorDb, 10.0 * std::log10 (sum[b] / loudest + 1.0e-12));
        return frames;
    }
};

Profile::Profile() : impl (std::make_unique<Impl>()) { for (auto& b : bars) b.store (kFloorDb); }
Profile::~Profile() = default;

void Profile::prepare (double sampleRate)
{
    auto& d = *impl;
    tables();
    const double rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    if (! juce::exactlyEqual (rate, fs) || d.bells.empty())
    {
        fs = rate;
        d.designBells (fs);
        d.designEars (fs);
    }
    d.frameLength = juce::jmax (1, juce::roundToInt (fs * 0.02));
    if (d.heaps.empty()) { d.heaps.resize ((size_t) Impl::kLevels); d.forget(); }
    reset();
}

void Profile::reset() noexcept
{
    auto& d = *impl;
    d.filter.reset();
    d.resetEars();
    d.fresh = true;
    d.awake = false;
}

void Profile::setMeasured (const ProfileCurve& c) noexcept
{
    for (size_t i = 0; i < c.size(); ++i) curve[i].store (std::isfinite (c[i]) ? c[i] : -120.0f);
    known.store (true);
    ++version;
}

void Profile::clearMeasured() noexcept { known.store (false); ++version; }
ProfileCurve Profile::measured() const noexcept { ProfileCurve c; for (size_t i = 0; i < c.size(); ++i) c[i] = curve[i].load(); return c; }

ProfileCurve Profile::listening() const noexcept
{
    ProfileCurve c;
    if (isAnalysing()) { for (size_t i = 0; i < c.size(); ++i) c[i] = bars[i].load (std::memory_order_relaxed); return c; }
    c.fill (kFloorDb);
    if (! hasMeasured()) return c;
    const auto m = measured();
    const float top = *std::max_element (m.begin(), m.end());
    for (size_t i = 0; i < c.size(); ++i) c[i] = juce::jmax (kFloorDb, m[i] - top);
    return c;
}

void Profile::finish (const ProfileCurve& c) noexcept
{
    setMeasured (c);
    heard.store (1.0f);
    analysing.store (false);
    finished.store (true);
}

void Profile::listen (const float* const* x, int n) noexcept
{
    auto& d = *impl;
    constexpr int framesNeeded = 500;                               // ten seconds of playing
    for (int pos = 0; pos < n;)
    {
        const int k = juce::jmin (n - pos, d.frameLength - d.frameFill, kMaxChunk);
        Pair in[kMaxChunk], y[kMaxChunk];
        eqdsp::toPairs (x[0] + pos, x[1] + pos, in, k);
        auto energy = [k] (const Pair* p) noexcept
        {
            Pair sum;
            for (int i = 0; i < k; ++i) sum = Pair::mulAdd (p[i], p[i], sum);
            return 0.5 * (sum.l() + sum.r());
        };
        d.frameEnergy += energy (in);
        for (int b = 0; b < d.usable; ++b)
        {
            std::copy_n (in, k, y);
            d.ears[(size_t) b].process (y, k);
            d.framePower[(size_t) b] += energy (y);
        }
        pos += k;
        if ((d.frameFill += k) < d.frameLength) continue;

        // Anything below -60 dBFS is silence, however quietly somebody plays. A frame weighs by the root of its power: loud
        // notes count more, but a few hard strokes don't decide alone.
        const double level = d.frameEnergy / d.frameLength;
        if (level > 1.0e-6)
        {
            auto& heap = d.heaps[(size_t) juce::jlimit (0, Impl::kLevels - 1, (int) (10.0 - 10.0 * std::log10 (level)))];
            const double w = 1.0 / (std::sqrt (level) * d.frameLength);
            ++heap.frames;
            for (size_t b = 0; b < (size_t) d.usable; ++b) heap.power[b] += d.framePower[b] * d.earGain[b] * w;
        }
        d.framePower.fill (0.0);
        d.frameEnergy = 0.0;
        d.frameFill = 0;

        ProfileCurve now;
        const int frames = d.average (now);
        heard.store (juce::jmin (1.0f, (float) frames / (float) framesNeeded), std::memory_order_relaxed);
        if (frames >= framesNeeded) { finish (now); return; }
        // the bars rise to what has been heard in about a tenth of a second and then follow the average
        for (size_t b = 0; b < now.size(); ++b)
        {
            d.shown[b] += 0.18f * (now[b] - d.shown[b]);
            bars[b].store (d.shown[b], std::memory_order_relaxed);
        }
    }
}

void Profile::process (float* const* x, int n, const ProfileParams& p) noexcept
{
    auto& d = *impl;
    if (d.bells.empty() || n <= 0) return;
    if (command.load (std::memory_order_relaxed) != 0)
    {
        const int c = command.exchange (0);
        d.forget();
        for (auto& b : bars) b.store (kFloorDb, std::memory_order_relaxed);
        heard.store (0.0f);
        analysing.store (c == 1);
    }
    if (analysing.load (std::memory_order_relaxed)) listen (x, n);

    const uint32_t v = version.load();
    if (d.fresh || v != d.lastVersion || ! same (p, d.last))
    {
        d.lastVersion = v;
        d.last = p;
        const auto c = known.load() ? correct (measured(), p) : Correction {};
        d.goal = c.gain;
        d.levelGoal = c.levelDb;
        if (d.fresh) { d.gain.fill (0.0f); d.level = 0.0f; d.levelGain = 1.0f; }
    }
    bool wanted = ! juce::exactlyEqual (d.levelGoal, 0.0f);
    for (auto g : d.goal) wanted = wanted || ! juce::exactlyEqual (g, 0.0f);
    if (! wanted && ! d.awake) { d.fresh = false; return; }

    // glide to the goals; a start from silence is there at once
    const float amount = d.fresh ? 1.0f : 1.0f - std::exp (-(float) n / (float) (fs * 0.04));
    bool moved = d.fresh || ! d.awake, still = true;
    auto follow = [&] (float& value, float goal)
    {
        if (juce::exactlyEqual (value, goal)) return;
        value += amount * (goal - value);
        if (std::abs (goal - value) < 0.002f) value = goal;
        moved = true;
    };
    for (size_t b = 0; b < d.gain.size(); ++b) { follow (d.gain[b], d.goal[b]); still = still && juce::exactlyEqual (d.gain[b], 0.0f); }
    const float levelFrom = d.levelGain;
    if (! juce::exactlyEqual (d.level, d.levelGoal)) { follow (d.level, d.levelGoal); d.levelGain = dbToGain (d.level); }
    still = still && juce::exactlyEqual (d.level, 0.0f);

    if (moved)
    {
        std::array<BiquadCoeffs, (size_t) kBands> c;
        for (int b = 0; b < d.usable; ++b)
        {
            const float g = juce::jlimit ((float) -Impl::kSteps, (float) Impl::kSteps, d.gain[(size_t) b]);
            const int down = juce::jlimit (-Impl::kSteps, Impl::kSteps - 1, (int) std::floor (g));
            const double t = g - (float) down;
            const auto &lo = d.bell (b, down), &hi = d.bell (b, down + 1);
            c[(size_t) b] = { lo.b0 + t * (hi.b0 - lo.b0), lo.b1 + t * (hi.b1 - lo.b1), lo.b2 + t * (hi.b2 - lo.b2), lo.a1 + t * (hi.a1 - lo.a1), lo.a2 + t * (hi.a2 - lo.a2) };
        }
        d.filter.set (c.data(), d.usable, ! d.fresh && d.awake);
    }
    const float from = d.fresh ? d.levelGain : levelFrom;
    d.fresh = false;
    d.awake = true;

    for (int pos = 0; pos < n; pos += kMaxChunk)
    {
        const int k = juce::jmin (kMaxChunk, n - pos);
        Pair y[kMaxChunk];
        eqdsp::toPairs (x[0] + pos, x[1] + pos, y, k);
        d.filter.process (y, k);
        eqdsp::fromPairs (y, x[0] + pos, x[1] + pos, k);
    }
    if (! juce::exactlyEqual (from, d.levelGain))
    {
        const float step = (d.levelGain - from) / (float) n;
        float g = from;
        for (int i = 0; i < n; ++i) { g += step; x[0][i] *= g; x[1][i] *= g; }
    }
    else if (! juce::exactlyEqual (d.levelGain, 1.0f))
        for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::multiply (x[c], d.levelGain, n);

    // what is not a number stays in a filter for good, so the last sample tells
    if (! std::isfinite (x[0][n - 1]) || ! std::isfinite (x[1][n - 1])) { d.filter.reset(); std::fill_n (x[0], n, 0.0f); std::fill_n (x[1], n, 0.0f); }
    // Back to nothing: once the filters don't ring any more they are left out, and the input passes as it is.
    else if (still && ! wanted && d.filter.ringing() < 1.0e-8) { d.awake = false; d.filter.reset(); }
}

} // namespace stag
