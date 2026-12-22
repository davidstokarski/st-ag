#include "Tuner.h"

namespace stag
{

using namespace st::dsp;

namespace
{
constexpr double kLowestHz = 56.0, kHighestHz = 1150.0;
constexpr float kGate = 3.0e-4f;          // rms of the analysed band (about -70 dBFS): quieter is silence
}

void Tuner::prepare (double sampleRate)
{
    fs = sampleRate;
    factor = juce::jmax (1, (int) std::lround (fs / 8000.0));
    rate = fs / factor;
    highPass.prepare (1);
    highPass.setParameters (BiquadType::highPass, fs, 40.0, 0.7071);
    const double qs[3] { 0.5176, 0.7071, 1.9319 };                     // sixth-order Butterworth, below the new Nyquist
    for (int k = 0; k < 3; ++k)
    {
        guard[k].prepare (1);
        guard[k].setParameters (BiquadType::lowPass, fs, 0.3 * rate, qs[k]);
    }
    frameLength = juce::jmin (kFrameMax, (int) std::lround (0.256 * rate));
    hop = (int) std::lround (0.08 * rate);
    minLag = juce::jmax (2, (int) std::floor (rate / kHighestHz));
    maxLag = juce::jmin (frameLength / 2 - 2, (int) std::ceil (rate / kLowestHz));
    ring.assign ((size_t) kRing, 0.0f);
    frame.assign ((size_t) kFrameMax, 0.0f);
    work.assign ((size_t) (2 * kFft), 0.0f);
    squares.assign ((size_t) kFrameMax + 1, 0.0);
    window.resize ((size_t) frameLength);
    for (int j = 0; j < frameLength; ++j)
        window[(size_t) j] = (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (j + 0.5) / frameLength));
    // the period is read from the low partials only: the stretched upper ones of a stiff string blur it, and the peaks stay
    // broad enough for the lag grid
    smooth.resize ((size_t) kFft / 2 + 1);
    for (int k = 0; k <= kFft / 2; ++k) smooth[(size_t) k] = (float) (1.0 / (1.0 + std::pow (k * rate / kFft / 1200.0, 8.0)));
    fft = std::make_unique<RealFft> (kFftOrder);
    for (auto* v : { &specRe, &specIm }) v->assign ((size_t) kFft / 2, 0.0f);
    reset();
}

void Tuner::reset() noexcept
{
    highPass.reset();
    for (auto& g : guard) g.reset();
    std::fill (ring.begin(), ring.end(), 0.0f);
    written = 0;
    phase = sinceHop = stage = 0;
    heardNote = shownNote = -1;
    heardTimes = missed = 0;
    shownCents = 0.0f;
    note.store (-1, std::memory_order_relaxed);
    cents.store (0.0f, std::memory_order_relaxed);
}

void Tuner::process (const float* const* x, int n, float refPitch) noexcept
{
    if (fft == nullptr) return;
    reference = juce::jlimit (380.0f, 500.0f, std::isfinite (refPitch) ? refPitch : 440.0f);
    const int64_t mask = kRing - 1;
    for (int i = 0; i < n; ++i)
    {
        float v = 0.5f * (x[0][i] + x[1][i]);
        if (! std::isfinite (v)) v = 0.0f;
        v = highPass.processSample (0, juce::jlimit (-8.0f, 8.0f, v));
        for (auto& g : guard) v = g.processSample (0, v);
        if (++phase >= factor)
        {
            phase = 0;
            ring[(size_t) (written & mask)] = v;
            ++written;
            ++sinceHop;
        }
    }
    if (stage == 0 && sinceHop >= hop)
    {
        sinceHop = 0;
        stage = 1;
    }
    if (stage > 0) analyseStep();
}

//==============================================================================
void Tuner::analyseStep() noexcept
{
    const int N = frameLength;
    switch (stage)
    {
        case 1:
        {
            // the last quarter second, without its mean
            const int64_t mask = kRing - 1, start = written - N;
            double sum = 0.0;
            for (int j = 0; j < N; ++j) sum += frame[(size_t) j] = ring[(size_t) ((start + j) & mask)];
            const auto mean = (float) (sum / N);
            squares[0] = 0.0;
            for (int j = 0; j < N; ++j)
            {
                frame[(size_t) j] -= mean;
                squares[(size_t) j + 1] = squares[(size_t) j] + (double) frame[(size_t) j] * frame[(size_t) j];
            }
            level = (float) std::sqrt (squares[(size_t) N] / N);
            // where the last attack in the frame has settled (only what follows is measured finely)
            settled = 0;
            const int piece = (int) (0.02 * rate);                       // longer than the lowest period
            for (int j = piece; j + piece <= N; j += piece)
            {
                const double before = squares[(size_t) j] - squares[(size_t) (j - piece)], after = squares[(size_t) (j + piece)] - squares[(size_t) j];
                if (after > 8.0 * before + 1.0e-12 && after > 0.05 * piece * level * level) settled = j + (int) (0.05 * rate);
            }
            if (! (level > kGate)) { clarity = harmonic = 0.0f; stage = 5; break; }
            std::fill (work.begin(), work.end(), 0.0f);
            std::copy_n (frame.begin(), N, work.begin());
            fft->forward (work.data(), specRe.data(), specIm.data());
            const float dc = specRe[0], nyquist = specIm[0];
            for (size_t k = 1; k < (size_t) kFft / 2; ++k)
            {
                specRe[k] = (specRe[k] * specRe[k] + specIm[k] * specIm[k]) * smooth[k];
                specIm[k] = 0.0f;
            }
            specRe[0] = dc * dc * smooth[0];
            specIm[0] = nyquist * nyquist * smooth[(size_t) kFft / 2];
            stage = 2;
            break;
        }
        case 2:
            fft->inverse (specRe.data(), specIm.data(), work.data());    // the autocorrelation, in work[0 .. kFft)
            stage = 3;
            break;
        case 3:
            findPeriod();
            stage = clarity > 0.0f ? 4 : 5;
            break;
        case 4:
            measureHarmonicity();
            stage = 5;
            break;
        default:
            decide();
            stage = 0;
            break;
    }
}

void Tuner::findPeriod() noexcept
{
    const int N = frameLength;
    const double total = squares[(size_t) N];
    const double scale = work[0] > 0.0f ? total / work[0] : 0.0;
    float* d = work.data() + kFft;                                      // the normalised square difference, by lag
    const int last = juce::jmin (N / 2, 2 * maxLag + 2);
    for (int t = 0; t <= last; ++t)
    {
        const double m = squares[(size_t) (N - t)] + (total - squares[(size_t) t]);
        d[t] = m > 1.0e-20 ? (float) (2.0 * scale * work[(size_t) t] / m) : 0.0f;
    }

    // the strongest peak of each lobe above zero, after the first dip below it
    struct Peak { int lag; float value; };
    std::array<Peak, 24> peaks {};
    int count = 0, t = 1;
    while (t < maxLag && d[t] > 0.0f) ++t;
    for (; t <= maxLag + 1 && count < (int) peaks.size(); ++t)
    {
        if (d[t] <= 0.0f) continue;
        Peak p { t, d[t] };
        while (t <= last - 1 && d[t] > 0.0f) { if (d[t] > p.value) p = { t, d[t] }; ++t; }
        if (p.lag >= minLag && p.lag <= maxLag && p.lag < last) peaks[(size_t) count++] = p;
    }
    clarity = 0.0f;
    if (count == 0) return;
    float best = 0.0f;
    for (int k = 0; k < count; ++k) best = juce::jmax (best, peaks[(size_t) k].value);
    Peak chosen = peaks[0];
    for (int k = 0; k < count; ++k)
        if (peaks[(size_t) k].value >= 0.88f * best) { chosen = peaks[(size_t) k]; break; }

    const int c = chosen.lag;
    const float a = d[c - 1], b = d[c], e = d[c + 1];
    const float bend = a - 2.0f * b + e;
    const float shift = std::abs (bend) > 1.0e-9f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - e) / bend) : 0.0f;
    period = (float) c + shift;
    clarity = b - 0.25f * (a - e) * shift;

    // octave errors, told by the partials themselves
    const double hz = rate / period;
    const int length = juce::jmin (N, (int) std::lround (16.0 * rate / hz));
    auto size = [&] (double f) { return std::abs (partialAt (f, N - length, length)); };
    const double whole = size (hz), second = size (hz * 2.0);
    // an octave too low: its own first and third partials are missing
    if (hz * 2.0 <= kHighestHz && whole < 0.05 * second && size (hz * 3.0) < 0.05 * second)
        period *= 0.5f;
    // an octave too high: the partials between those of the period are there after all (only far quieter ones are left out:
    // a harmonic at the twelfth fret really sounds an octave up)
    else if (hz * 0.5 >= kLowestHz && whole > 0.0)
    {
        const double half = size (hz * 0.5);
        if (half > 0.2 * whole && size (hz * 1.5) > 0.1 * whole && half > 0.05 * second) period *= 2.0f;
    }
}

void Tuner::measureHarmonicity() noexcept
{
    const int N = frameLength;
    std::fill (work.begin(), work.begin() + kFft, 0.0f);
    for (int j = 0; j < N; ++j) work[(size_t) j] = frame[(size_t) j] * window[(size_t) j];
    fft->forward (work.data(), specRe.data(), specIm.data());
    float* p = work.data();                                             // power by bin
    for (size_t k = 1; k < (size_t) kFft / 2; ++k) p[k] = specRe[k] * specRe[k] + specIm[k] * specIm[k];
    p[0] = specRe[0] * specRe[0];
    p[kFft / 2] = specIm[0] * specIm[0];

    const double binHz = rate / kFft, hz = rate / period;
    const int lo = (int) (0.6 * hz / binHz), hi = juce::jmin (kFft / 2 - 8, (int) (juce::jmin (12.5 * hz, 0.3 * rate) / binHz));
    double all = 0.0, on = 0.0;
    for (int k = lo; k <= hi; ++k) all += p[k];
    // each partial where it is (stiff strings stretch them a little), and what its window holds
    std::array<std::pair<int, int>, 16> spans {};
    int count = 0;
    double stretch = 1.0, loudest = 0.0;
    int lastEnd = lo - 1;
    for (int n = 1; n * hz < hi * binHz && count < (int) spans.size(); ++n)
    {
        const int expected = juce::jlimit (lo, hi, (int) std::lround (n * hz * stretch / binHz));
        const int reach = juce::jmax (6, (int) (0.03 * n * hz / binHz));
        int top = expected;
        for (int k = juce::jmax (lo, expected - reach); k <= juce::jmin (hi, expected + reach); ++k)
            if (p[k] > p[top]) top = k;
        const int from = juce::jmax (lastEnd + 1, top - 5), to = juce::jmin (hi, top + 5);
        for (int k = from; k <= to; ++k) on += p[k];
        spans[(size_t) count++] = { top - 7, top + 7 };
        loudest = juce::jmax (loudest, (double) p[top]);
        lastEnd = juce::jmax (lastEnd, to);
        if (p[top] > 0.0f && n <= 6) stretch = juce::jlimit (0.97, 1.05, top * binHz / (n * hz));
    }
    harmonic = all > 0.0 ? (float) (on / all) : 0.0f;
    // the loudest peak away from them: another string (a chord) stands out far more than noise or leakage
    double other = 0.0;
    int span = 0;
    for (int k = lo; k <= hi; ++k)
    {
        while (span < count && k > spans[(size_t) span].second) ++span;
        if (span < count && k >= spans[(size_t) span].first) continue;
        other = juce::jmax (other, (double) p[k]);
    }
    stray = loudest > 0.0 ? (float) (other / loudest) : 1.0f;
}

std::complex<double> Tuner::partialAt (double hz, int from, int length) const noexcept
{
    // Blackman window and the turning phasor, both by rotation
    const double w = juce::MathConstants<double>::twoPi * hz / rate, v = juce::MathConstants<double>::twoPi / (length - 1);
    std::complex<double> turn = std::polar (1.0, -w * from), step = std::polar (1.0, -w);
    std::complex<double> c1 (1.0, 0.0), c2 (1.0, 0.0);
    const std::complex<double> s1 = std::polar (1.0, v), s2 = std::polar (1.0, 2.0 * v);
    std::complex<double> sum;
    double weights = 0.0;
    for (int j = 0; j < length; ++j)
    {
        const double win = 0.42 - 0.5 * c1.real() + 0.08 * c2.real();
        sum += win * (double) frame[(size_t) (from + j)] * turn;
        weights += win;
        turn *= step;
        c1 *= s1;
        c2 *= s2;
    }
    return weights > 0.0 ? sum * (2.0 / weights) : std::complex<double>();
}

double Tuner::refine (double hz, double& size) const noexcept
{
    const int N = frameLength;
    const int length = juce::jlimit (16, N * 2 / 3, (int) std::lround (juce::jmax (8.0 * rate / hz, 0.06 * rate)));
    // first two windows half a window apart at the end of the frame (wide reach), then as far apart as the note allows (fine)
    const int near = length / 2;
    const auto b = partialAt (hz, N - length, length);
    size = std::abs (b);
    if (N - length - near < settled) return -1.0;                       // too fresh
    const auto a = partialAt (hz, N - length - near, length);
    const double first = hz + std::arg (b * std::conj (a)) * rate / (juce::MathConstants<double>::twoPi * near);
    const int far = N - length - settled;
    if (far <= near) return first;
    const auto c = partialAt (first, settled, length), e = partialAt (first, N - length, length);
    return first + std::arg (e * std::conj (c)) * rate / (juce::MathConstants<double>::twoPi * far);
}

void Tuner::decide() noexcept
{
    bool heard = false;
    float readCents = 0.0f;
    int readNote = -1;
    // one string: a clear period, nearly all the energy on its partials, nothing else standing out (another string of a chord
    // stands out by far more than 18 dB), and its first partial there
    if (level > kGate && clarity > 0.5f && harmonic > 0.82f && stray < 0.016f)
    {
        double size1 = 0.0;
        const double coarse = rate / period;
        const double hz = refine (coarse, size1);
        // a string always sounds its first partial; notes that only share a missing root (a chord) don't
        const int length = juce::jmin (frameLength, (int) std::lround (16.0 * rate / coarse));
        const double upper = juce::jmax (std::abs (partialAt (2.0 * coarse, frameLength - length, length)), std::abs (partialAt (3.0 * coarse, frameLength - length, length)));
        if (hz > 0.0 && size1 > 0.08 * upper && hz >= kLowestHz && hz <= kHighestHz && std::abs (hz / coarse - 1.0) < 0.03)
        {
            const double midi = 69.0 + 12.0 * std::log2 (hz / reference);
            readNote = (int) std::lround (midi);
            readCents = (float) (100.0 * (midi - readNote));
            heard = true;
        }
    }
    if (heard)
    {
        missed = 0;
        if (readNote == heardNote) ++heardTimes;
        else { heardNote = readNote; heardTimes = 1; }
        if (heardTimes >= 2)
        {
            shownCents = readNote == shownNote ? 0.5f * (shownCents + readCents) : readCents;
            shownNote = readNote;
        }
    }
    else
    {
        heardNote = -1;
        heardTimes = 0;
        if (++missed >= 3) shownNote = -1;
    }
    cents.store (shownCents, std::memory_order_relaxed);
    note.store (shownNote, std::memory_order_relaxed);
}

} // namespace stag
