#pragma once
#include "Controls.h"

namespace stag
{

/** What the pictures on the cards move with, read once per frame for all of them (the engine's taps have one reader each). */
class CardFeed
{
public:
    explicit CardFeed (StAgProcessor&);
    void tick (double dt);

    /** Level around a frequency in dB, as it goes into the EQ. */
    float levelAt (float hz) const noexcept;
    /** 0..1 over the levels a guitar has. */
    float loudness = 0.0f;                                  // of everything
    float resonance = 0.0f;                                 // of the body's range
    float mid = 0.0f, side = 0.0f;                          // out of Widen
    float chorus = 0.0f, delay = 0.0f, reverb = 0.0f;       // the effects on their own
    float compressorIn = -100.0f, reduction = 0.0f;         // dB
    float phase = 0.0f;                                     // slowly on while there is sound, 0..1

private:
    StAgProcessor& proc;
    st::SpectrumAnalyzer spectrum;
    st::LiveLevels compressor;
};

/** The small live picture on an effect's card: what the effect does, readable without opening it. All share one frame and one
    language: warm white for the guitar and what you set, purple for what is done to it. The open card shows the same picture
    larger. Repaints only when the picture changes; an effect that is off is dim and rests. */
class Miniature : public juce::Component
{
public:
    Miniature (StAgProcessor&, const CardFeed&, ModuleId);
    void tick (double dt, bool lit);
    void paint (juce::Graphics&) override;
    /** Paints since the window opened, for the tests. */
    int getNumPaints() const noexcept { return paints; }

private:
    StAgProcessor& proc;
    const CardFeed& feed;
    const ModuleId module;
    bool lit = true;
    double clock = 1.0;
    int paints = 0;
    std::vector<float> shown, now;                          // what the picture on screen was drawn from

    /** Everything the picture depends on, rounded to what can be seen. */
    void describe (std::vector<float>&) const;
    /** Design units of the small picture (59 x 75.4) that fit in here, and the weight of lines. */
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat(); }
    float weight() const { return getWidth() > 80 ? 1.18f : 1.0f; }

    // De-Noise and Squeak: bars
    int numBars() const;
    float barHz (int bar) const;
    float barHeight (int bar) const;                        // 0..1, live

    void paintNoise (juce::Graphics&, juce::Rectangle<float>) const;
    void paintSqueak (juce::Graphics&, juce::Rectangle<float>) const;
    void paintBody (juce::Graphics&, juce::Rectangle<float>) const;
    void paintEq (juce::Graphics&, juce::Rectangle<float>) const;
    void paintCompress (juce::Graphics&, juce::Rectangle<float>) const;
    void paintSaturate (juce::Graphics&, juce::Rectangle<float>) const;
    void paintWiden (juce::Graphics&, juce::Rectangle<float>) const;
    void paintChorus (juce::Graphics&, juce::Rectangle<float>) const;
    void paintDelay (juce::Graphics&, juce::Rectangle<float>) const;
    void paintReverb (juce::Graphics&, juce::Rectangle<float>) const;
};

} // namespace stag
