#pragma once
#include "Controls.h"
#include "ViewState.h"
#include "MicArt.h"

namespace stag
{

/** The Virtual Mics: the guitar with the two microphones to drag around it, the panel of the chosen one, and the eight
    microphones as cards. Takes the place of the display and the effect cards. See docs/design/1E and 1F. */
class MicView : public juce::Component
{
public:
    MicView (StAgProcessor&, ViewState&);
    ~MicView() override;
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    StAgProcessor& proc;
    ViewState& view;
};

} // namespace stag
