#pragma once
#include "MicArt.h"
#include "ViewState.h"

namespace stag
{

/** The eight microphones to choose from. A click puts one into the chosen place (strings or body); tags show where a
    microphone is used. */
class MicCards : public juce::Component
{
public:
    static constexpr int height = 146;
    MicCards (StAgProcessor&, ViewState&);
    ~MicCards() override;
    void tick (double dt);
    void resized() override;
    juce::Component& card (MicModel) noexcept;
    /** What a microphone sounds like, in a few plain words. */
    static juce::String describe (MicModel);

private:
    struct Card;
    StAgProcessor& proc;
    ViewState& view;
    std::array<std::unique_ptr<Card>, (size_t) MicModel::count> cards;
    bool fresh = true;
};

} // namespace stag
