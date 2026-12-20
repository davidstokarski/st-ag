#include "Harness.h"

using namespace stag;

static test::Suite order ("skeleton: effect order", []
{
    // every order survives the way through a host: number -> normalised float -> number
    StAgProcessor p;
    auto& prm = p.param (ids::order);
    int wrong = 0;
    for (int i = 0; i < ModuleOrder::variants; ++i) if (juce::roundToInt (prm.convertFrom0to1 (prm.convertTo0to1 ((float) i))) != i) ++wrong;
    test::check (wrong == 0, "orders that don't survive the parameter: " + juce::String (wrong));
    int bad = 0;
    for (int i = 0; i < ModuleOrder::variants; i += 997) if (ModuleOrder::fromNumber (i).toNumber() != i) ++bad;
    test::check (bad == 0, "orders that don't survive the number: " + juce::String (bad));
    auto o = ModuleOrder();
    o.move (ModuleId::reverb, 0);
    test::check (o.placeOf (ModuleId::reverb) == 0 && o.placeOf (ModuleId::deNoise) == 1, "moving an effect");
});

static test::Suite places ("skeleton: places on the guitar", []
{
    test::check (guitar::placeName (GuitarShape::dreadnought, 1.1f, -0.129f) == "12th fret", "strings mic: " + guitar::placeName (GuitarShape::dreadnought, 1.1f, -0.129f));
    test::check (guitar::placeName (GuitarShape::dreadnought, 0.17f, 0.19f) == "Lower bout", "body mic: " + guitar::placeName (GuitarShape::dreadnought, 0.17f, 0.19f));
});

static test::Suite neutral ("processor: a new instance changes nothing", []
{
    StAgProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    const int latency = p.getLatencySamples();
    juce::Random rng (3);
    std::vector<float> in, out;
    juce::MidiBuffer midi;
    for (int k = 0; k < 100; ++k)
    {
        juce::AudioBuffer<float> b (2, 512);
        for (int i = 0; i < 512; ++i) { const float v = 0.2f * (rng.nextFloat() - 0.5f); in.push_back (v); b.setSample (0, i, v); b.setSample (1, i, v); }
        p.processBlock (b, midi);
        for (int i = 0; i < 512; ++i) out.push_back (b.getSample (0, i));
    }
    float worst = 0.0f;
    for (size_t i = 9600; i < out.size(); ++i) worst = juce::jmax (worst, std::abs (out[i] - in[i - (size_t) latency]));
    test::check (worst < 2.0e-4f, "difference to the input: " + juce::String (worst, 7) + " at a latency of " + juce::String (latency));
});
