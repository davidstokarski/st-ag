#include "FactoryPresets.h"
#include "Params.h"

namespace stag
{

namespace
{
    using Values = std::vector<std::pair<juce::String, float>>;
    enum { bell, lowShelf, lowCut, highShelf, highCut };

    /** A part of a preset; parts are put together with +. */
    Values operator+ (Values a, const Values& b) { a.insert (a.end(), b.begin(), b.end()); return a; }
    template <typename E> float index (E e) { return (float) (int) e; }

    Values mic (int slot, MicModel model, float x, float y, float cm, float angle, float level, float pan)
    {
        return { { ids::mic (slot, "model"), index (model) }, { ids::mic (slot, "x"), x }, { ids::mic (slot, "y"), y }, { ids::mic (slot, "dist"), cm },
                 { ids::mic (slot, "angle"), angle }, { ids::mic (slot, "level"), level }, { ids::mic (slot, "pan"), pan } };
    }
    /** Both virtual mics; they only play while the guitar is plugged in. */
    Values mics (float blend, const Values& strings, const Values& body) { return Values { { ids::micsOn, 1.0f }, { ids::micsBlend, blend } } + strings + body; }

    struct Band { int shape; float hz, gain, q; float range = 0.0f, depth = 0.0f; int slope = 1; };
    Values eq (int target, std::initializer_list<Band> bands)
    {
        Values v { { ids::profileTarget, (float) target } };
        int slot = 0;
        for (auto& b : bands)
        {
            const std::pair<const char*, float> values[] = { { "used", 1.0f }, { "shape", (float) b.shape }, { "freq", b.hz }, { "gain", b.gain }, { "q", b.q },
                                                             { "dyn_range", b.range }, { "depth", b.depth }, { "slope", (float) b.slope } };
            for (auto& [suffix, x] : values) v.push_back ({ ids::band (slot, suffix), x });
            ++slot;
        }
        return v;
    }
    Values clean (float noise, float squeak)   { return { { ids::noiseAmount, noise }, { ids::squeakAmount, squeak } }; }
    Values body (float amount, float warmth, float boom, float size = 50.0f)
    {
        return { { ids::bodyAmount, amount }, { ids::bodyWarmth, warmth }, { ids::bodyBoom, boom }, { ids::bodySize, size } };
    }
    Values comp (CompType t, float amount, float attack = 50.0f, float release = 50.0f, float mix = 100.0f)
    {
        return { { ids::compType, index (t) }, { ids::compAmount, amount }, { ids::compAttack, attack }, { ids::compRelease, release }, { ids::compMix, mix } };
    }
    Values sat (SatType t, float drive)        { return { { ids::satType, index (t) }, { ids::satDrive, drive } }; }
    Values widen (WidenType t, float width, float ms = 14.0f) { return { { ids::widenType, index (t) }, { ids::widenWidth, width }, { ids::widenTime, ms } }; }
    Values chorus (float mix, float hz, float depth) { return { { ids::chorusOn, 1.0f }, { ids::chorusMix, mix }, { ids::chorusRate, hz }, { ids::chorusDepth, depth } }; }
    Values delay (DelayType t, float mix, const char* note, float feedback, bool pingPong, float duck)
    {
        return { { ids::delayOn, 1.0f }, { ids::delayType, index (t) }, { ids::delayMix, mix }, { ids::delayNote, (float) juce::jmax (0, getNoteValueNames().indexOf (note)) },
                 { ids::delayFeedback, feedback }, { ids::delayPingPong, pingPong ? 1.0f : 0.0f }, { ids::delayDuck, duck } };
    }
    Values reverb (ReverbType t, float mix, float decay, float preDelay, float size, float duck = 0.0f)
    {
        return { { ids::reverbOn, 1.0f }, { ids::reverbType, index (t) }, { ids::reverbMix, mix }, { ids::reverbDecay, decay }, { ids::reverbPreDelay, preDelay },
                 { ids::reverbSize, size }, { ids::reverbDuck, duck } };
    }
    enum { balanced, warm, brightStrum, fingerstyle, folk, popLayer, solo, vintage };     // profileNames
}

/*  Levels: written for a guitar that peaks between -12 and -6 dBFS. What the guitar is (shape, strings, plugged in or not) is
    locked by default, so a preset only brings the sound; the virtual mics of a preset play when the guitar is plugged in. The
    EQ profile of a preset applies once the guitar has been analyzed. */
void registerFactoryPresets (st::PresetManager& pm)
{
    auto add = [&pm] (const char* name, const char* category, const Values& v) { pm.addFactoryPreset (name, category, v); };
    const auto strings12th = mic (stringsMic, MicModel::small84, 1.1f, -0.129f, 24, 15, 0, 20);
    const auto bodyRibbon = mic (bodyMic, MicModel::ribbon121, 0.17f, 0.19f, 40, -10, -3, -25);

    // "Init" (nothing) comes from the shell, first in the menu

    // start here: everything a guitar usually needs, in small doses
    add ("Finished Acoustic", "Start Here", mics (70, strings12th, bodyRibbon) + clean (45, 35) + body (35, 10, 30) + comp (CompType::smooth, 32) + sat (SatType::tape, 10)
         + widen (WidenType::natural, 22) + reverb (ReverbType::room, 14, 0.9f, 8, 40) + eq (balanced, { { lowCut, 70, 0, 0.71f }, { bell, 280, -1.5f, 1.0f }, { highShelf, 9000, 1.5f, 0.71f } }));
    add ("Clean and Ready", "Start Here", clean (50, 40) + body (15, 0, 35) + comp (CompType::smooth, 18) + eq (balanced, { { lowCut, 65, 0, 0.71f } }));
    add ("Warm and Close", "Start Here", mics (65, mic (stringsMic, MicModel::tube67, 1.05f, -0.08f, 20, 5, 0, 10), mic (bodyMic, MicModel::ribbon121, 0.2f, 0.15f, 28, 0, -2, -15))
         + clean (40, 45) + body (40, 25, 30) + comp (CompType::smooth, 35, 55, 60) + sat (SatType::tube, 16) + reverb (ReverbType::room, 10, 0.6f, 4, 30)
         + eq (warm, { { lowCut, 60, 0, 0.71f }, { highShelf, 10000, -1.5f, 0.71f } }));

    // strumming
    add ("Coffeehouse Strum", "Strumming", mics (65, strings12th, bodyRibbon) + clean (35, 25) + body (30, 12, 35) + comp (CompType::smooth, 38) + sat (SatType::tape, 14)
         + widen (WidenType::natural, 18) + reverb (ReverbType::room, 18, 1.1f, 10, 45) + eq (folk, { { lowCut, 80, 0, 0.71f }, { bell, 220, -2, 1.1f }, { highShelf, 8000, 1.5f, 0.71f } }));
    add ("Wide Pop Strum", "Strumming", clean (35, 30) + comp (CompType::punch, 42, 60, 35) + sat (SatType::edge, 8) + widen (WidenType::doubled, 62, 19)
         + reverb (ReverbType::plate, 12, 1.2f, 20, 45) + eq (popLayer, { { lowCut, 130, 0, 0.71f, 0, 0, 3 }, { bell, 400, -2.5f, 0.9f }, { highShelf, 7500, 2.5f, 0.71f } }));
    add ("Campfire", "Strumming", body (45, 20, 25) + comp (CompType::smooth, 26) + sat (SatType::tape, 22) + reverb (ReverbType::room, 12, 0.5f, 2, 25)
         + eq (vintage, { { lowCut, 75, 0, 0.71f }, { highShelf, 9000, -2, 0.71f } }));
    add ("Driving Rhythm", "Strumming", clean (30, 20) + body (10, 0, 45) + comp (CompType::punch, 55, 65, 25) + sat (SatType::edge, 18)
         + eq (brightStrum, { { lowCut, 110, 0, 0.71f, 0, 0, 3 }, { bell, 300, -2, 1, -2 }, { bell, 3500, 2, 1.1f } }));
    add ("Layer for a Full Mix", "Strumming", clean (45, 35) + comp (CompType::multi, 45) + widen (WidenType::natural, 30)
         + eq (popLayer, { { lowCut, 190, 0, 0.71f, 0, 0, 3 }, { bell, 450, -3, 0.8f }, { highShelf, 8500, 3, 0.71f } }));

    // fingerstyle
    add ("Quiet Fingers", "Fingerstyle", mics (75, mic (stringsMic, MicModel::small81, 1.1f, -0.1f, 28, 10, 0, 25), mic (bodyMic, MicModel::large87, 0.22f, 0.2f, 45, -10, -2, -30))
         + clean (60, 55) + body (35, 8, 35) + comp (CompType::smooth, 30, 60, 65) + reverb (ReverbType::hall, 14, 2.0f, 25, 55)
         + eq (fingerstyle, { { lowCut, 55, 0, 0.71f }, { bell, 2800, 1.2f, 0.9f }, { highShelf, 11000, 1.5f, 0.71f } }));
    add ("Nylon Evening", "Fingerstyle", mics (70, mic (stringsMic, MicModel::tube67, 1.0f, -0.12f, 30, 10, 0, 15), mic (bodyMic, MicModel::ribbon121, 0.2f, 0.18f, 40, 0, -3, -20))
         + clean (50, 50) + body (45, 22, 30) + comp (CompType::smooth, 24) + reverb (ReverbType::hall, 18, 2.4f, 20, 60) + eq (warm, { { lowCut, 60, 0, 0.71f }, { bell, 3200, 1, 1 } }));
    add ("Every Note Even", "Fingerstyle", clean (50, 50) + body (20, 0, 50) + comp (CompType::multi, 48, 45, 60) + reverb (ReverbType::room, 10, 0.8f, 6, 35)
         + eq (fingerstyle, { { lowCut, 60, 0, 0.71f }, { bell, 180, 0, 1.2f, -4 } }));
    add ("Lullaby", "Fingerstyle", clean (55, 60) + body (35, 25, 25) + comp (CompType::smooth, 34, 55, 70) + sat (SatType::tape, 20) + chorus (14, 0.35f, 35)
         + reverb (ReverbType::hall, 26, 3.2f, 30, 70) + eq (warm, { { lowCut, 65, 0, 0.71f }, { highShelf, 7500, -3, 0.71f } }));

    // solo and melody
    add ("Solo on Stage", "Solo", mics (70, strings12th, mic (bodyMic, MicModel::large414, 0.25f, 0.18f, 50, -10, -2, -25)) + clean (45, 40) + body (40, 10, 45) + comp (CompType::smooth, 30)
         + widen (WidenType::natural, 30) + reverb (ReverbType::hall, 20, 2.2f, 28, 60) + eq (solo, { { lowCut, 55, 0, 0.71f }, { bell, 240, -1.5f, 1.2f }, { highShelf, 10000, 2, 0.71f } }));
    add ("Melody on Top", "Solo", clean (45, 45) + body (25, 12, 30) + comp (CompType::punch, 40, 45, 45) + sat (SatType::tube, 18) + delay (DelayType::analog, 14, "1/4", 22, false, 55)
         + reverb (ReverbType::plate, 16, 1.6f, 22, 50, 25) + eq (solo, { { lowCut, 90, 0, 0.71f }, { bell, 1800, 1.8f, 0.8f, 0, 25 } }));
    add ("Old Parlor", "Solo", body (45, -10, 20, 25) + comp (CompType::smooth, 30) + sat (SatType::tube, 30) + reverb (ReverbType::room, 12, 0.5f, 2, 20)
         + eq (vintage, { { lowCut, 100, 0, 0.71f }, { bell, 700, 2, 0.8f }, { highCut, 9000, 0, 0.71f } }));

    // pickup to microphone: pairs of mics worth trying first
    add ("Pickup to Studio", "Virtual Mics", mics (80, strings12th, mic (bodyMic, MicModel::large87, 0.22f, 0.17f, 35, -5, -2, -25)) + clean (40, 30) + body (20, 0, 30)
         + comp (CompType::smooth, 20) + reverb (ReverbType::room, 8, 0.6f, 4, 30));
    add ("Ribbon Warmth", "Virtual Mics", mics (80, mic (stringsMic, MicModel::ribbon121, 1.05f, -0.1f, 22, 0, 0, 15), mic (bodyMic, MicModel::ribbon121, 0.2f, 0.16f, 38, 0, -2, -20))
         + clean (35, 20) + comp (CompType::smooth, 20) + eq (warm, { { highShelf, 9000, 2, 0.71f } }));
    add ("Crisp Pair", "Virtual Mics", mics (75, mic (stringsMic, MicModel::small451, 1.12f, -0.13f, 22, 15, 0, 35), mic (bodyMic, MicModel::small451, 0.3f, 0.22f, 35, -15, -3, -35))
         + clean (40, 40) + comp (CompType::smooth, 22) + eq (brightStrum, { { lowCut, 80, 0, 0.71f } }));
    add ("From Across the Room", "Virtual Mics", mics (90, mic (stringsMic, MicModel::large414, 0.95f, -0.3f, 85, 0, 0, 30), mic (bodyMic, MicModel::large414, 0.3f, 0.35f, 95, 0, 0, -30))
         + clean (45, 25) + comp (CompType::smooth, 28) + reverb (ReverbType::room, 20, 1.0f, 4, 60));
    add ("One Good Mic", "Virtual Mics", mics (75, mic (stringsMic, MicModel::dynamic57, 1.0f, -0.08f, 14, 10, 0, 0), bodyRibbon) + Values { { ids::mic (bodyMic, "on"), 0.0f } }
         + clean (35, 25) + body (25, 10, 20) + comp (CompType::punch, 34) + eq (folk, { { lowShelf, 120, 1.5f, 0.71f } }));

    // repair: only what is needed, no colour
    add ("Less Squeak", "Repair", clean (0, 75));
    add ("Quiet Room", "Repair", clean (85, 0));
    add ("Hold the Boom", "Repair", body (0, 0, 80) + eq (balanced, { { lowCut, 60, 0, 0.71f }, { bell, 110, 0, 2, -5 }, { bell, 200, 0, 2, -4 } }));
    add ("Less Pickup, More Wood", "Repair", clean (30, 0) + body (65, 12, 30) + eq (balanced, { { bell, 1700, -2.5f, 1.2f, -3 }, { highShelf, 8000, -1.5f, 0.71f } }));

    // space and colour
    add ("Wooden Hall", "Space", clean (40, 30) + body (25, 8, 35) + comp (CompType::smooth, 24) + reverb (ReverbType::hall, 30, 2.8f, 32, 70) + eq (balanced, { { lowCut, 70, 0, 0.71f } }));
    add ("Slow Echoes", "Space", clean (40, 35) + comp (CompType::smooth, 30) + delay (DelayType::tape, 26, "1/4", 42, true, 35) + reverb (ReverbType::plate, 16, 2.4f, 20, 60)
         + eq (balanced, { { lowCut, 90, 0, 0.71f } }));
    add ("Soft Shimmer", "Space", clean (40, 30) + comp (CompType::smooth, 28) + widen (WidenType::natural, 35) + chorus (34, 0.5f, 48) + reverb (ReverbType::plate, 22, 2.6f, 18, 60)
         + eq (popLayer, { { lowCut, 110, 0, 0.71f }, { highShelf, 9000, 2, 0.71f } }));
    add ("Drift Away", "Space", clean (45, 40) + comp (CompType::smooth, 40, 35, 70) + chorus (24, 0.22f, 60) + delay (DelayType::analog, 30, "1/8D", 50, true, 20)
         + reverb (ReverbType::hall, 46, 6.5f, 10, 90) + eq (balanced, { { lowCut, 120, 0, 0.71f } }));
    add ("Small Radio", "Space", comp (CompType::punch, 60) + sat (SatType::edge, 45) + eq (vintage, { { lowCut, 320, 0, 0.71f, 0, 0, 3 }, { bell, 1300, 3, 0.8f }, { highCut, 4200, 0, 0.71f, 0, 0, 3 } }));
}

} // namespace stag
