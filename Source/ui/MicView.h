#pragma once
#include "Controls.h"
#include "ViewState.h"
#include "MicArt.h"
#include "MicStage.h"
#include "MicPanel.h"
#include "MicCards.h"
#include "Still.h"

namespace stag
{

/** The Virtual Mics: the guitar with the two microphones to drag around it, the panel of the chosen one, and the eight
    microphones as cards. Takes the place of the display and the effect cards. See docs/design/1E and 1F. */
class MicView : public juce::Component, private juce::KeyListener
{
public:
    MicView (StAgProcessor&, ViewState&);
    ~MicView() override;
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;

    MicStage& getStage() noexcept { return stage; }
    MicPanel& getPanel() noexcept { return panel; }
    MicCards& getCards() noexcept { return cards; }
    juce::Component& getBackButton() noexcept;
    juce::Component& getOffer() noexcept;
    using juce::Component::keyPressed;
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;

private:
    struct BackButton;
    struct Offer;
    struct Veil;
    StAgProcessor& proc;
    ViewState& view;
    MicStage stage;
    /** The glass and the panel on it: nothing in there moves with the music, so it is kept as an image. */
    struct Pane : juce::Component { Pane() { setInterceptsMouseClicks (false, true); } } pane;
    st::FrostPane glass;
    MicPanel panel;
    MicCards cards;
    std::unique_ptr<Veil> veil;                      // over everything while the virtual mics are off
    std::unique_ptr<BackButton> back;
    std::unique_ptr<Offer> offer;                    // "off", and the way to switch them on
    st::Animated off;
    juce::Component::SafePointer<juce::Component> keySource;
    bool fresh = true;
};

} // namespace stag
