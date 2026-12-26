#pragma once
#include "PluginProcessor.h"
#include "ui/TopStrip.h"
#include "ui/EqDisplay.h"
#include "ui/Cards.h"
#include "ui/MicView.h"
#include "ui/Presets.h"

class StAgEditor : public st::EditorBase, private juce::ChangeListener
{
public:
    explicit StAgEditor (StAgProcessor&);
    ~StAgEditor() override;

    static constexpr int designWidth = 1100, designHeight = 700;
    static constexpr int bodyTop = headerHeight + stag::TopStrip::height, bodyBottom = designHeight - stag::Footer::height;

    stag::ViewState& getView() noexcept { return view; }
    stag::TopStrip& getStrip() noexcept { return strip; }
    stag::EqDisplay& getDisplay() noexcept { return display; }
    stag::CardRow& getCards() noexcept { return cards; }
    stag::MicView& getMics() noexcept { return mics; }
    stag::PresetBrowser* getPresetBrowser() noexcept { return browser.get(); }
    void openPresets() { if (browser == nullptr) togglePresets(); }
    void openMultiView();
    using st::EditorBase::getContent;
    /** Recording / tests: stops the display clock; frames are then advanced with stepFrame (deterministic). */
    void driveFramesManually() { clock.reset(); }
    void stepFrame (double dt) { onFrame (dt); }

    void mouseDown (const juce::MouseEvent&) override;

private:
    StAgProcessor& proc;
    stag::ViewState view;
    stag::TopStrip strip;
    stag::EqDisplay display;
    stag::CardRow cards;
    stag::MicView mics;
    stag::Footer footer;
    stag::PresetName presetName;
    std::unique_ptr<stag::PresetBrowser> browser;
    std::unique_ptr<st::MultiView> multiView;
    st::Animated browserFade, dim, effects;          // effects: 1 = the effects are shown, 0 = the virtual mics
    std::unique_ptr<st::FrameClock> clock;
    stag::OneRepaint* repaints = nullptr;            // belongs to the content
    juce::Image backdrop;
    float backdropScale = 0.0f;

    void layout (juce::Rectangle<int> body) override;
    void paintBackground (juce::Graphics&, juce::Rectangle<int> area) override;
    void paintOverlay (juce::Graphics&, juce::Rectangle<int> area) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void onFrame (double dt);
    void showViews();
    void togglePresets();
    void placePresets();
};
