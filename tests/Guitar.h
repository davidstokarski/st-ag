#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

/** A synthetic acoustic guitar for tests and snapshots: plucked strings (tuned delay loops) strumming four chords, as a
    bridge pickup hears them, with some hiss. Seeded and deterministic. */
class TestGuitar
{
public:
    explicit TestGuitar (int seed = 11, float noiseDb = -72.0f) : rng (seed), noise (juce::Decibels::decibelsToGain (noiseDb)) {}

    /** Plucks a string (0 = low E) at a MIDI note. */
    void pluck (int string, double midiNote, float strength)
    {
        auto& s = strings[(size_t) string];
        const double hz = 440.0 * std::exp2 ((midiNote - 69.0) / 12.0);
        s.period = fs / hz - 0.5;
        s.length = (int) s.period + 1;
        s.line.resize (4096, 0.0f);
        float lp = 0.0f;
        for (int i = 0; i < s.length; ++i)
        {
            lp += 0.55f * ((rng.nextFloat() * 2.0f - 1.0f) - lp);
            s.line[(size_t) i] = strength * lp * (float) std::sin (juce::MathConstants<double>::pi * (double) i / s.length);
        }
        s.pos = 0;
        s.last = 0.0f;
        s.decay = (float) std::pow (0.001, 1.0 / (hz * (string < 3 ? 4.5 : 3.0)));
    }

    void render (juce::AudioBuffer<float>& b, double sampleRate)
    {
        fs = sampleRate;
        static constexpr int chords[4][6] = { { 40, 47, 52, 56, 59, 64 }, { 45, 45, 52, 57, 61, 64 }, { 38, 45, 50, 57, 62, 66 }, { 43, 47, 50, 55, 59, 67 } };
        for (int i = 0; i < b.getNumSamples(); ++i, ++clock)
        {
            const double t = (double) clock / fs;
            for (int k = 0; k < 6; ++k)
            {
                const double at = strum * 0.3 + (strum % 2 == 0 ? k : 5 - k) * 0.012;
                if (! done[(size_t) k] && t >= at)
                {
                    pluck (k, chords[(strum / 8) % 4][k], strum % 4 == 0 ? 0.5f : 0.32f);
                    done[(size_t) k] = true;
                }
            }
            if (t >= strum * 0.3 + 0.29) { ++strum; done.fill (false); }
            float v = 0.0f;
            for (auto& s : strings) v += s.next();
            dc += 0.002f * (v - dc);
            v = (v - dc) * 0.45f + noise * (rng.nextFloat() * 2.0f - 1.0f);
            for (int c = 0; c < b.getNumChannels(); ++c) b.setSample (c, i, v);
        }
    }

private:
    struct String
    {
        std::vector<float> line;
        double period = 100.0;
        int length = 0, pos = 0;
        float last = 0.0f, decay = 0.99f;
        float next() noexcept
        {
            if (length == 0) return 0.0f;
            const float x = line[(size_t) pos];
            line[(size_t) pos] = decay * 0.5f * (x + last);
            last = x;
            pos = pos + 1 == length ? 0 : pos + 1;
            return x;
        }
    };
    std::array<String, 6> strings;
    juce::Random rng;
    float noise, dc = 0.0f;
    double fs = 48000.0;
    int64_t clock = 0;
    int strum = 0;
    std::array<bool, 6> done {};
};
