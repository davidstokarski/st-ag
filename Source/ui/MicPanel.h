#pragma once
#include "Controls.h"
#include "ViewState.h"
#include "MicArt.h"

namespace stag
{

/** Pickup <-> Mics: a thin thread with a slim handle, the names at its ends, the value in the middle. */
class BlendSlider : public DragControl
{
public:
    using DragControl::DragControl;
    void paint (juce::Graphics&) override;

private:
    static constexpr float inset = 7.0f;             // room for the handle at both ends
    juce::Rectangle<float> thread() const { return getLocalBounds().toFloat().reduced (inset, 0.0f).removeFromBottom (18.0f); }
    juce::Point<float> travel() const override { return { juce::jmax (60.0f, thread().getWidth()), 170.0f }; }
    juce::Rectangle<int> entryArea() const override { return getLocalBounds().withHeight (19).withSizeKeepingCentre (64, 19); }
    juce::Justification entryJustification() const override { return juce::Justification::centred; }
};

/** The settings of the chosen microphone (tabs Strings | Body), and below them what belongs to both: the blend with the pickup
    and Align phase. Lies on frosted glass drawn by the view. */
class MicPanel : public juce::Component
{
public:
    static constexpr int width = 224, height = 362;
    MicPanel (StAgProcessor&, ViewState&);
    ~MicPanel() override;
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void resized() override;

    // For the tests
    juce::Component& tabs() noexcept;
    DragControl& slider (int mic, const juce::String& suffix);
    DragControl& blendSlider() noexcept { return blend; }
    juce::String offsetText() const { return offset; }

private:
    struct Tabs;
    struct Page;
    StAgProcessor& proc;
    ViewState& view;
    std::unique_ptr<Tabs> tabBar;
    std::array<std::unique_ptr<Page>, numMics> pages;
    BlendSlider blend;
    TogglePill align;
    MicsParams known;
    juce::String offset;
    bool fresh = true;
};

} // namespace stag
