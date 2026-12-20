#include "Harness.h"
#include <ui/MicArt.h>

using namespace stag;

namespace
{
    /** All eight drawings at three sizes, with a curve each. */
    struct MicSheet : juce::Component
    {
        MicSheet() { setSize (760, 330); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (st::Theme::get().bg0);
            for (int m = 0; m < (int) MicModel::count; ++m)
            {
                const float x = 20.0f + 92.0f * (float) m;
                const float heights[] = { 20.0f, 29.2f, 55.0f };
                float y = 20.0f;
                for (float h : heights)
                {
                    paintMic (g, (MicModel) m, { x, y, 40.0f, h }, style::controlColour().interpolatedWith (juce::Colours::white, 0.1f));
                    paintMic (g, (MicModel) m, { x + 44.0f, y, 40.0f, h }, st::Theme::get().silkMark);
                    y += h + 20.0f;
                }
                const juce::Rectangle<float> well (x, y, 84.0f, 62.0f);
                style::paintWell (g, well, 8.0f);
                paintMicCurve (g, well.reduced (6.0f), style::liveColour(), [m] (float hz)
                {
                    const float low = juce::Decibels::gainToDecibels (1.0f / (1.0f + std::pow ((28.0f + 8.0f * (float) m) / hz, 4.0f)));
                    const float o = std::log2 (hz / 6000.0f);
                    return low + (2.0f + 0.4f * (float) m) * std::exp (-o * o) - (hz > 9000.0f ? 2.0f * std::log2 (hz / 9000.0f) * (float) (m % 3) : 0.0f);
                }, 10.6f);
            }
        }
    };
    test::ViewShot sheet ("mic_sheet", {}, [] (StAgProcessor&) -> std::unique_ptr<juce::Component> { return std::make_unique<MicSheet>(); }, 3);
}

//==============================================================================
namespace
{
    void micState (StAgProcessor& p)
    {
        test::designState (p);
        p.uiState.setProperty ("view", 1, nullptr);
        p.uiState.setProperty ("mic", 0, nullptr);
    }
    test::Shot e1 ("mic_1E", micState);
    test::Shot f1 ("mic_1F", [] (StAgProcessor& p) { micState (p); p.uiState.setProperty ("mic", 1, nullptr); });
}
