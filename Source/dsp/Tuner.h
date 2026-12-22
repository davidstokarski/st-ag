#pragma once
#include "Settings.h"

namespace stag
{

/** Reads the note that is ringing (from a 12-string's low C up to about 1 kHz) for the tuner in the strip. */
class Tuner
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    /** Listens only. */
    void process (const float* const* x, int n, float refPitch) noexcept;

    struct Reading { int note = -1; float cents = 0.0f; };       // MIDI note, -1 = nothing to read
    Reading read() const noexcept { const int n = note.load (std::memory_order_relaxed); return { n, cents.load (std::memory_order_relaxed) }; }

private:
    double fs = 48000.0;
    std::atomic<int> note { -1 };
    std::atomic<float> cents { 0.0f };

    /*  How it listens: the middle of the input, low-passed and taken down to about 8 kHz, goes into a ring. About twelve times
        a second the last quarter second is analysed, one step per audio chunk, so no chunk carries much:
          1  copy, level, spectrum of the raw frame          2  back: the autocorrelation
          3  normalised square difference: the period (the first strong peak) and how clear it is
          4  spectrum through a window: how much of the energy sits on the partials of that period, and how loud the loudest
             peak away from them is (another string of a chord)
          5  the exact frequency of the first partial, from the turn of its phase between two windows (so the stretched upper
             partials of a stiff string don't pull it up), then what is shown: a note shows once it has been heard twice in
             a row, and goes after a few analyses without one. */
    static constexpr int kRing = 4096, kFrameMax = 2048, kFftOrder = 12, kFft = 1 << kFftOrder;
    st::dsp::Biquad highPass, guard[3];
    int factor = 6, phase = 0;
    double rate = 8000.0;                       // of the analysis
    int frameLength = 2048, hop = 640, sinceHop = 0, stage = 0, minLag = 7, maxLag = 140;
    std::vector<float> ring, frame, work, window, smooth;
    std::vector<float> specRe, specIm;          // a spectrum, packed as st::dsp::RealFft does
    std::vector<double> squares;
    int64_t written = 0;
    std::unique_ptr<st::dsp::RealFft> fft;

    // one analysis
    float level = 0.0f, period = 0.0f, clarity = 0.0f, harmonic = 0.0f, stray = 1.0f;
    int settled = 0;                            // where the last attack in the frame has settled
    // what is shown
    int heardNote = -1, heardTimes = 0, missed = 0, shownNote = -1;
    float shownCents = 0.0f, reference = 440.0f;

    void analyseStep() noexcept;
    void findPeriod() noexcept;
    void measureHarmonicity() noexcept;
    void decide() noexcept;
    /** Complex amplitude of a partial at `hz` in a window of the frame (Blackman), phase referred to the frame's start. */
    std::complex<double> partialAt (double hz, int from, int length) const noexcept;
    /** Frequency of the partial near `hz` from the turn of its phase over the end of the frame; its size goes to `size`. */
    double refine (double hz, double& size) const noexcept;
};

} // namespace stag
