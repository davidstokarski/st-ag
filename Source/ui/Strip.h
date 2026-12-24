#pragma once
#include "Common.h"

namespace stag
{

/** ST AG's card in the multiview (st::MultiView via StAgProcessor::createStripView): the guitar that is set, and with more
    room the ten effects in their order; in the open card a click switches them. */
class StripView : public st::CardView
{
public:
    explicit StripView (StAgProcessor&);

    /** The mark of an effect in the picture as it is now; they stand in the order of the chain, in two rows. */
    juce::Rectangle<float> getMark (ModuleId m) const { return markArea (proc.getModuleOrder().placeOf (m), pictureArea()); }

private:
    StAgProcessor& proc;
    struct Look
    {
        int order = -1, shape = -1;
        std::array<bool, kNumModules> on {};
        bool pluggedIn = true;
        bool operator== (const Look&) const = default;
    } look;
    Look readLook() const;
    float chainX (juce::Rectangle<float>) const;
    juce::Rectangle<float> markArea (int place, juce::Rectangle<float> picture) const;
    void paintGuitar (juce::Graphics&, juce::Rectangle<float> room, float degrees) const;
    void paintPicture (juce::Graphics&, juce::Rectangle<float>, Mode) override;
    bool advance (double) override;
    Heading getHeading() const override;
    std::vector<Handle> getHandles (juce::Rectangle<float>) const override;
    std::vector<KnobSpec> getKnobs() const override;
};

} // namespace stag
