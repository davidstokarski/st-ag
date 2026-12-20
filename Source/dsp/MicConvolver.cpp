#include "MicConvolver.h"

namespace stag
{

void MicConvolver::prepare (int partitionSize, int maxLength, int fadeSamples)
{
    P = partitionSize;
    parts = juce::jmax (1, (maxLength + P - 1) / P - 1);
    stride = 2 * (P + 1);
    fadeLength = juce::jmax (1, (fadeSamples + P - 1) / P) * P;
    const int order = juce::roundToInt (std::log2 (2.0 * P));
    fftAudio = std::make_unique<juce::dsp::FFT> (order);
    fftWriter = std::make_unique<juce::dsp::FFT> (order);
    for (auto& s : slots)
        for (size_t m = 0; m < numMics; ++m)
        {
            s.head[m].assign ((size_t) P, 0.0f);
            s.spectra[m].assign ((size_t) (parts * stride), 0.0f);
            s.balance = {};
        }
    shared.store (2);
    writerSlot = 3; active = 0; previous = 1;
    history.assign ((size_t) (2 * P), 0.0f);
    past.assign ((size_t) (parts * stride), 0.0f);
    for (auto* t : { &tail, &tailBefore }) for (auto& v : *t) v.assign ((size_t) P, 0.0f);
    work.assign ((size_t) (4 * P), 0.0f);
    writerWork.assign ((size_t) (4 * P), 0.0f);
    sum.assign ((size_t) stride, 0.0f);
    newest = fill = fadeLeft = 0;
}

void MicConvolver::reset() noexcept
{
    std::fill (history.begin(), history.end(), 0.0f);
    std::fill (past.begin(), past.end(), 0.0f);
    for (auto* t : { &tail, &tailBefore }) for (auto& v : *t) std::fill (v.begin(), v.end(), 0.0f);
    fill = fadeLeft = 0;
    if ((shared.load (std::memory_order_acquire) & kFresh) != 0)
        active = shared.exchange (active, std::memory_order_acq_rel) & 3;
}

void MicConvolver::write (const std::array<std::vector<float>, numMics>& irs, const MicBalance& b)
{
    auto& slot = slots[(size_t) writerSlot];
    for (size_t m = 0; m < numMics; ++m)
    {
        const auto& ir = irs[m];
        for (int i = 0; i < P; ++i) slot.head[m][(size_t) i] = i < (int) ir.size() ? ir[(size_t) i] : 0.0f;
        for (int p = 0; p < parts; ++p)
        {
            std::fill (writerWork.begin(), writerWork.end(), 0.0f);
            const int start = (p + 1) * P, n = juce::jmin (P, (int) ir.size() - start);
            for (int i = 0; i < n; ++i) writerWork[(size_t) i] = ir[(size_t) (start + i)];
            fftWriter->performRealOnlyForwardTransform (writerWork.data(), true);
            float* r = slot.spectra[m].data() + p * stride;
            for (int k = 0; k <= P; ++k) { r[k] = writerWork[(size_t) (2 * k)]; r[P + 1 + k] = writerWork[(size_t) (2 * k + 1)]; }
        }
    }
    slot.balance = b;
    writerSlot = shared.exchange (writerSlot | kFresh, std::memory_order_acq_rel) & 3;
}

void MicConvolver::process (const float* in, float* const* out, int n) noexcept
{
    for (int pos = 0; pos < n;)
    {
        // new responses start with a partition, so that head and tail always belong together
        if (fill == 0 && fadeLeft == 0 && (shared.load (std::memory_order_acquire) & kFresh) != 0)
        {
            const int fresh = shared.exchange (previous, std::memory_order_acq_rel) & 3;
            previous = active;
            active = fresh;
            fadeLeft = fadeLength;
            std::swap (tail, tailBefore);
            makeTail (slots[(size_t) active], tail);
        }

        const int m = juce::jmin (n - pos, P - fill);
        float* now = history.data() + P + fill;
        std::copy_n (in + pos, m, now);

        auto render = [&] (const Slot& slot, const Tails& late, size_t mic, float* d)
        {
            std::copy_n (late[mic].data() + fill, m, d);
            const float* h = slot.head[mic].data();
            // four taps at a time
            for (int k = 0; k + 3 < P; k += 4)
            {
                const float a = h[k], b = h[k + 1], c = h[k + 2], e = h[k + 3];
                const float* x = now - k;
                for (int i = 0; i < m; ++i) d[i] += a * x[i] + b * x[i - 1] + c * x[i - 2] + e * x[i - 3];
            }
        };
        for (size_t mic = 0; mic < numMics; ++mic)
        {
            float* d = out[mic] + pos;
            render (slots[(size_t) active], tail, mic, d);
            if (fadeLeft > 0)
            {
                float before[kMaxChunk];
                render (slots[(size_t) previous], tailBefore, mic, before);
                const float stepAngle = 0.5f * juce::MathConstants<float>::pi / (float) fadeLength;
                for (int i = 0; i < m; ++i)
                {
                    const float s = std::sin (stepAngle * (float) (fadeLeft - i - 1));      // weight of the old one
                    d[i] += s * s * (before[i] - d[i]);
                }
            }
        }
        if (fadeLeft > 0) fadeLeft -= m;
        fill += m;
        pos += m;
        if (fill == P) { fill = 0; nextPartition(); }
    }
}

void MicConvolver::nextPartition() noexcept
{
    newest = newest + 1 == parts ? 0 : newest + 1;
    std::copy (history.begin(), history.end(), work.begin());
    std::fill (work.begin() + 2 * P, work.end(), 0.0f);
    fftAudio->performRealOnlyForwardTransform (work.data(), true);
    float* x = past.data() + newest * stride;
    for (int k = 0; k <= P; ++k) { x[k] = work[(size_t) (2 * k)]; x[P + 1 + k] = work[(size_t) (2 * k + 1)]; }
    std::copy (history.begin() + P, history.end(), history.begin());

    makeTail (slots[(size_t) active], tail);
    if (fadeLeft > 0) makeTail (slots[(size_t) previous], tailBefore);
}

void MicConvolver::makeTail (const Slot& slot, Tails& late) noexcept
{
    const int half = P + 1;
    for (size_t mic = 0; mic < numMics; ++mic)
    {
        std::fill (sum.begin(), sum.end(), 0.0f);
        float* __restrict yr = sum.data();
        float* __restrict yi = sum.data() + half;
        for (int p = 0; p < parts; ++p)
        {
            const int at = newest - p < 0 ? newest - p + parts : newest - p;
            const float* xr = past.data() + at * stride;
            const float* xi = xr + half;
            const float* hr = slot.spectra[mic].data() + p * stride;
            const float* hi = hr + half;
            for (int k = 0; k < half; ++k)
            {
                yr[k] += xr[k] * hr[k] - xi[k] * hi[k];
                yi[k] += xr[k] * hi[k] + xi[k] * hr[k];
            }
        }
        for (int k = 0; k <= P; ++k) { work[(size_t) (2 * k)] = yr[k]; work[(size_t) (2 * k + 1)] = yi[k]; }
        for (int k = 1; k < P; ++k) { work[(size_t) (2 * (2 * P - k))] = yr[k]; work[(size_t) (2 * (2 * P - k) + 1)] = -yi[k]; }
        fftAudio->performRealOnlyInverseTransform (work.data());
        std::copy (work.begin() + P, work.begin() + 2 * P, late[mic].begin());
    }
}

} // namespace stag
