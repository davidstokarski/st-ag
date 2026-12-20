#pragma once
#include "Miniature.h"

namespace stag
{

/** A switch in a row of sliders: name above, the slide at the height of their fields, and behind it what it means right now. */
class ToggleField : public st::ParameterControl
{
public:
    ToggleField (StAgProcessor&, const juce::String& id, const juce::String& label, const juce::String& off, const juce::String& on, const juce::String& tooltip);
    void setColour (juce::Colour c) { colour = c; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::String label, words[2];
    juce::Colour colour = style::controlColour();
};

/** The name of the one control on an effect's closed card ("Amount", "Drive"), and what it does. */
const char* amountLabel (ModuleId);
const char* amountTooltip (ModuleId);

/** The inside of an open card, for every effect but the EQ: the types beside the name, the picture with the main control below
    it on the left, everything else in rows on the right. The card around it draws name and switch. */
class EffectDetail : public juce::Component
{
public:
    static constexpr int height = 206;
    EffectDetail (StAgProcessor&, const CardFeed&, ModuleId);
    static int widthOf (ModuleId);
    /** Call once per frame while the card is open. */
    void tick (double dt, bool lit);
    /** Every control in here, also one that is hidden right now (Time while Sync is on). */
    const std::vector<std::unique_ptr<st::ParameterControl>>& getControls() const noexcept { return controls; }

private:
    StAgProcessor& proc;
    Miniature picture;
    std::vector<std::unique_ptr<st::ParameterControl>> controls;
    juce::Component *time = nullptr, *note = nullptr;       // Delay: one of them, depending on Sync
    bool lit = true;

    template <typename T> T& keep (std::unique_ptr<T>, juce::Rectangle<int>);
    void slider (const juce::String& id, const char* label, const char* tooltip, juce::Rectangle<int>);
    void toggle (const juce::String& id, const char* label, const char* off, const char* on, const char* tooltip, bool live, juce::Rectangle<int>);
    void types (const juce::String& id, juce::StringArray names, const char* tooltip, int x, int cellWidth);
};

} // namespace stag
