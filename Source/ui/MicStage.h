#pragma once
#include "MicArt.h"
#include "MicGuitar.h"
#include "ViewState.h"
#include "Still.h"

namespace stag
{

/** The guitar with the two microphones to drag around it. Each is a round handle with its drawing, its name, its place and
    distance, and sound rings that follow its level.

    Drag = place (Shift = fine), Alt-drag up and down or the wheel = distance, double-click types the distance, Cmd-click puts
    the mic back, right-click opens its menu, a click chooses it. */
class MicStage : public juce::Component, public juce::TooltipClient
{
public:
    static constexpr int width = GuitarPicture::width, height = GuitarPicture::height;
    /** Where the panel's glass begins: mics and labels stay left of it. */
    static constexpr float freeWidth = 859.0f;
    static constexpr float radius = 21.3f;

    MicStage (StAgProcessor&, ViewState&);
    ~MicStage() override;

    void tick (double dt);
    /** Places the mics and labels keep clear of (the button, the offer to switch on). An empty one doesn't count. */
    void setObstacle (int index, juce::Rectangle<float>);
    /** The guitar or its strings changed: the glass over it needs a new look. */
    std::function<void()> onGuitarChanged;
    GuitarPicture& getPicture() noexcept { return picture; }

    // What the gestures do, also from the menu
    void resetPlace (int mic);
    void swapModels();
    void chooseModel (int mic, MicModel);
    void typeDistance (int mic);
    juce::PopupMenu menuFor (int mic);
    /** "12th fret, 24 cm" */
    juce::String placeText (int mic) const;

    // Where things are, once they have come to rest (this component's coordinates)
    juce::Point<float> handleOf (int mic) const { return mics[(size_t) mic].place; }
    juce::Rectangle<float> labelOf (int mic) const { return mics[(size_t) mic].labelAt (mics[(size_t) mic].place, mics[(size_t) mic].label); }
    juce::Rectangle<float> distanceTextOf (int mic) const { return labelOf (mic).removeFromBottom (18.0f).reduced (6.0f, 0.0f); }

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override;

private:
    struct Mic
    {
        // as set
        float x = 0.0f, y = 0.0f, distance = 0.0f, angle = 0.0f;
        bool on = true;
        MicModel model = MicModel::small84;
        juce::String where;
        // where it goes, and where it is on the way there
        juce::Point<float> place, at, label, labelNow;      // label: its middle, from the handle
        juce::Point<float> labelSize;
        int side = 0;
        float direction = 0.0f, span = 0.8f;                // of the sound rings: radians clockwise from the top, half their width
        float directionNow = 0.0f, spanNow = 0.8f;
        st::Animated chosen, lit, labelFade, hover;
        Ballistics level;
        float ring = 0.0f;                                  // 0..1, eased level
        juce::Rectangle<int> painted;
        mutable StillPicture shadow, body;                  // what stands still behind and before the rings

        juce::Rectangle<float> labelAt (juce::Point<float> handle, juce::Point<float> offset) const { return juce::Rectangle<float> (labelSize.x, labelSize.y).withCentre (handle + offset); }
        juce::Rectangle<int> bounds() const;
    };

    StAgProcessor& proc;
    ViewState& view;
    GuitarPicture picture;
    GuitarPicture::Lights lights;
    StringMotion motion;
    std::array<Mic, numMics> mics;
    std::array<juce::Rectangle<float>, 2> obstacles;
    GuitarShape shape = GuitarShape::count;
    GuitarStrings strings = GuitarStrings::steel;
    int chosen = -1;
    bool fresh = true;
    juce::Colour echo;

    // gestures
    int held = -1, over = -1;
    bool heldDistance = false, moving = false;
    juce::Point<float> start;                               // the handle when the drag began
    st::PointerTrail trail;
    st::ValueDrag distance;
    st::WheelTurn wheelTurn;
    int wheelMic = -1;                                      // what the wheel turns, also when its label moves away
    st::ValueEntry entry;

    bool readSettings();
    void arrange();
    void placeLabels();
    juce::Point<float> keepInside (juce::Point<float>) const;
    GuitarPicture::Light lightOf (const Mic&) const;
    void paintMicHandle (juce::Graphics&, const Mic&, int index) const;
    void paintMicBody (juce::Graphics&, const Mic&, int index) const;
    void paintRings (juce::Graphics&, const Mic&, juce::Colour, float alpha) const;
    void paintLabel (juce::Graphics&, const Mic&, int index, float alpha) const;
    int micAt (juce::Point<float>) const;
    juce::RangedAudioParameter& param (int mic, const char* suffix) const { return proc.param (ids::mic (mic, suffix)); }
    void beginMove (std::initializer_list<const char*> suffixes);
    void endMove();
    void nameStep (const juce::String&);
    std::vector<juce::RangedAudioParameter*> gesture;
};

} // namespace stag
