#pragma once
#include "MicDesign.h"

namespace stag
{

/** One input, one impulse response per mic, no latency: the first samples of the responses run as a plain filter, the rest in
    partitions through the FFT. New responses come from another thread without locks and are faded in. */
class MicConvolver
{
public:
    /** partitionSize: a power of two. maxLength: of the responses, a multiple of it. */
    void prepare (int partitionSize, int maxLength, int fadeSamples);
    /** Audio thread: forgets the past and any fade; responses that are waiting are taken over at once. */
    void reset() noexcept;

    /** One other thread at a time: hands over new responses of maxLength samples each. */
    void write (const std::array<std::vector<float>, numMics>& irs, const MicBalance&);

    /** Audio thread, n <= kMaxChunk. */
    void process (const float* in, float* const* out, int n) noexcept;
    /** Of the responses that are heard or being faded in. */
    const MicBalance& balance() const noexcept { return slots[(size_t) active].balance; }
    /** True while responses are waiting or being faded in. */
    bool isChanging() const noexcept { return fadeLeft > 0 || (shared.load (std::memory_order_acquire) & kFresh) != 0; }

private:
    struct Slot
    {
        std::array<std::vector<float>, numMics> head;        // the first P samples
        std::array<std::vector<float>, numMics> spectra;     // [partition], packed as st::dsp::RealFft does, from the second partition on
        MicBalance balance;
    };
    int P = 0, parts = 0, stride = 0, fadeLength = 1;
    std::unique_ptr<st::dsp::RealFft> fftAudio, fftWriter;
    std::array<Slot, 4> slots;
    std::atomic<int> shared { 2 };
    int writerSlot = 3, active = 0, previous = 1;
    static constexpr int kFresh = 4;

    std::vector<float> history;                              // P old samples, then the current partition
    std::vector<float> past;                                 // ring of input spectra
    int newest = 0, fill = 0, fadeLeft = 0;
    using Tails = std::array<std::vector<float>, numMics>;
    Tails tail, tailBefore;                                  // what the later partitions add to the current one
    std::vector<float> work, writerWork, sum;

    void nextPartition() noexcept;
    void makeTail (const Slot&, Tails&) noexcept;
};

} // namespace stag
