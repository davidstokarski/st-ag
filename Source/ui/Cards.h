#pragma once
#include "Details.h"
#include "EqTile.h"

namespace stag
{

/** One effect of the chain. Closed: its name, a small switch, the live picture and one value. Open: everything. */
class ModuleCard : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int pad = 9;                           // room for the shadow around the glass
    static constexpr int closedHeight = 174, openHeight = 206;

    ModuleCard (StAgProcessor&, const CardFeed&, ModuleId, std::unique_ptr<EqTile>);
    ~ModuleCard() override;

    std::function<void()> onSelect, onMenu;
    /** Dragging the card by anything that is not a control. x: the pointer in the row's coordinates. */
    std::function<void (float x)> onLift, onDrag;
    std::function<void()> onDrop;

    ModuleId getModule() const noexcept { return module; }
    int openWidth() const noexcept { return EffectDetail::widthOf (module); }
    /** 0 = closed, 1 = open. `still`: the row has arrived where it is going. `restWidth`: the width a closed card will have then.
        `growing`: this card opens or closes. */
    void setOpenness (float, bool still, bool growing, int restWidth);
    void setLifted (bool);
    /** Lets go of a card in the middle of a drag; the rest of the drag does nothing. */
    void cancelDrag() { pressed = false; }
    void tick (double dt);
    /** Where the glass lies in the row. */
    juce::Rectangle<int> getGlass() const { return getBounds().reduced (pad); }
    EffectDetail* getDetail() const noexcept { return detail.get(); }
    EqTile* getEqTile() const noexcept { return eq.get(); }

    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    bool hitTest (int x, int y) override { return glass().contains ((float) x, (float) y); }

private:
    /** The glass of the card with its name, kept as an image. */
    struct Face : juce::Component
    {
        explicit Face (const ModuleCard& c) : card (c) {}
        void paint (juce::Graphics& g) override { card.paintFace (g); }
        const ModuleCard& card;
    };
    Face face;                                              // set in the constructor: MSVC takes *this for const in "{ *this }" here

    /** Passes on what happens on the components inside the card (the card's own events arrive anyway). */
    struct Inside : juce::MouseListener
    {
        explicit Inside (ModuleCard& c) : card (c) {}
        void mouseDown (const juce::MouseEvent& e) override { if (e.eventComponent != &card) card.mouseDown (e); }
        void mouseDrag (const juce::MouseEvent& e) override { if (e.eventComponent != &card) card.mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override { if (e.eventComponent != &card) card.mouseUp (e); }
        void mouseEnter (const juce::MouseEvent& e) override { if (e.eventComponent != &card) card.mouseEnter (e); }
        void mouseExit (const juce::MouseEvent& e) override { if (e.eventComponent != &card) card.mouseExit (e); }
        ModuleCard& card;
    };
    Inside inside;

    /** What fades in or out (the open card's inside, the closed card's): one picture of it, drawn with less and less opacity.
        Fading the controls themselves would put all of them through a layer of their own on every frame. */
    struct Fading : juce::Component
    {
        Fading() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            // taken when it is first needed, at the scale it is drawn at
            const float scale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
            if (source != nullptr && (picture.isNull() || ! juce::approximatelyEqual (scale, pictureScale)))
            {
                picture = source->createComponentSnapshot (source->getLocalBounds(), true, scale);
                pictureScale = scale;
            }
            g.setOpacity (opacity);
            g.drawImageTransformed (picture, juce::AffineTransform::scale (1.0f / pictureScale));
        }
        juce::Component* source = nullptr;
        juce::Image picture;
        float opacity = 0.0f, pictureScale = 1.0f;
    } fading, closedFading;

    StAgProcessor& proc;
    const ModuleId module;
    TogglePill power;
    juce::Component closed, clip;                           // what the closed card shows; the inside of the open one, cut off at the edge
    Miniature picture;
    FillSlider amount;
    std::unique_ptr<EffectDetail> detail;
    std::unique_ptr<EqTile> eq;
    float openness = 0.0f;
    int restWidth = 0;                                      // the closed content is laid out for this width, not for every one on the way
    bool moving = false, growing = false, hover = false, lit = true, lifted = false, pressed = false;

    void paintFace (juce::Graphics&) const;
    juce::Rectangle<float> glass() const { return getLocalBounds().toFloat().reduced ((float) pad); }
    juce::Component& inner() const { return eq != nullptr ? (juce::Component&) *eq : (juce::Component&) *detail; }
    void placeInside();
    bool isBackground (const juce::MouseEvent&) const;
    void tell();
};

//==============================================================================
/** The ten effects as a row of cards in the order of the chain. One is open and shows everything, the others their picture and
    one value. Cards are dragged to another place to change the order. See docs/design/1A. */
class CardRow : public juce::Component
{
public:
    /** Height of the row including room for shadows; the tallest open card fits in. */
    static constexpr int height = 222;
    CardRow (StAgProcessor&, ViewState&);
    ~CardRow() override;
    void tick (double dt);
    void resized() override { layoutCards(); }
    /** Only the cards catch the mouse, the display behind them gets the rest. */
    bool hitTest (int x, int y) override;

    ModuleCard& getCard (ModuleId m) { return *cards[(size_t) m]; }
    /** The order on screen; while a card is being dragged, the one it would be dropped into. */
    const ModuleOrder& getShownOrder() const noexcept { return order; }
    bool isDragging() const noexcept { return lifted != ModuleId::count; }
    /** Puts a dragged card back where it was (Escape). */
    void cancelDrag();
    /** What a right-click on a card offers. */
    juce::PopupMenu menuFor (ModuleId);

private:
    static constexpr int num = kNumModules, margin = 15, gap = 6, bottom = 213;

    StAgProcessor& proc;
    ViewState& view;
    CardFeed feed;
    std::array<std::unique_ptr<ModuleCard>, num> cards;     // by effect, not by place
    std::array<st::Animated, num> opened, glide;            // how open a card is; how far it still is from its place
    ModuleOrder order;
    ModuleId selected = ModuleId::eq;
    ModuleId lifted = ModuleId::count;                      // count = none
    float liftX = 0.0f, liftGrab = 0.0f;
    bool placed = false;

    float closedWidth() const;
    float widthOf (ModuleId m, float closedOne) const;
    /** Where each card belongs in an order (by effect). */
    std::array<float, num> places (const ModuleOrder&) const;
    void arrange (const ModuleOrder&, bool animate);
    void layoutCards();
    void lift (ModuleId, float x);
    void drag (float x);
    void drop();
};

} // namespace stag
