#include "MicView.h"

namespace stag
{

/** Back to the effects. */
struct MicView::BackButton : public juce::Component, public juce::SettableTooltipClient
{
    explicit BackButton (ViewState& v) : view (v)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Back to the effects (Esc)");
        setRepaintsOnMouseActivity (true);
    }
    void paint (juce::Graphics& g) override
    {
        const auto& t = st::Theme::get();
        const auto r = getLocalBounds().toFloat().reduced (0.5f, 0.4f);
        const bool over = isMouseOver();
        g.setColour (t.bg2.interpolatedWith (t.bg3, over ? 1.0f : 0.6f).withAlpha (0.94f));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (over ? 0.24f : 0.15f));
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 0.7f);
        juce::Path arrow;
        const float x = r.getX() + 11.2f, y = r.getCentreY();
        arrow.startNewSubPath (x + 4.1f, y - 4.1f);
        arrow.lineTo (x, y);
        arrow.lineTo (x + 4.1f, y + 4.1f);
        g.setColour (over ? t.text : t.silkInk);
        g.strokePath (arrow, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setFont (st::fonts::semibold (12.5f));
        g.setColour (t.text);
        g.drawText ("Effects", r.withTrimmedLeft (23.0f), juce::Justification::centredLeft, false);
    }
    void mouseUp (const juce::MouseEvent& e) override { if (getLocalBounds().contains (e.getPosition())) view.showEffects (true); }
    ViewState& view;
};

/** The quiet line while the virtual mics are off. */
struct MicView::Offer : public juce::Component, public juce::SettableTooltipClient
{
    static constexpr int width = 292, height = 26;
    explicit Offer (StAgProcessor& p) : proc (p)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Switches the virtual mics on");
        setRepaintsOnMouseActivity (true);
    }
    void paint (juce::Graphics& g) override
    {
        const auto& t = st::Theme::get();
        const bool over = isMouseOver();
        auto r = getLocalBounds().toFloat();
        const auto button = r.removeFromRight (78.0f).reduced (0.6f, 1.6f);
        g.setFont (st::fonts::semibold (11.8f));
        g.setColour (t.textDim);
        g.drawText ("Off: you hear the pickup alone", r.withTrimmedRight (12.0f), juce::Justification::centredRight, false);
        const auto purple = style::liveColour();
        g.setColour (purple.withAlpha (over ? 0.3f : 0.2f));
        g.fillRoundedRectangle (button, button.getHeight() * 0.5f);
        g.setColour (purple.withAlpha (over ? 0.8f : 0.55f));
        g.drawRoundedRectangle (button, button.getHeight() * 0.5f, 0.8f);
        g.setColour (t.text);
        g.drawText ("Switch on", button, juce::Justification::centred, false);
    }
    void mouseUp (const juce::MouseEvent& e) override { if (getLocalBounds().contains (e.getPosition())) setParams (proc, "Virtual Mics  On", { { ids::micsOn, 1.0f } }); }
    StAgProcessor& proc;
};

/** Lets everything fade towards the background. */
struct MicView::Veil : public juce::Component
{
    Veil() { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        if (amount <= 0.0f) return;
        g.setColour (st::Theme::get().bg0.withAlpha (0.58f * amount));
        g.fillRect (getLocalBounds());
    }
    float amount = 0.0f;
};

//==============================================================================
MicView::MicView (StAgProcessor& p, ViewState& v)
    : proc (p), view (v), stage (p, v), glass (stage), panel (p, v), cards (p, v),
      veil (std::make_unique<Veil>()), back (std::make_unique<BackButton> (v)), offer (std::make_unique<Offer> (p))
{
    glass.setRadius (16.5f);
    glass.setBehindPainter ([this] (juce::Graphics& g) { stage.getPicture().paintBehindGlass (g); });
    stage.onGuitarChanged = [this] { glass.repaint(); };
    StillImage::keep (pane);
    StillImage::keep (*back);
    pane.addAndMakeVisible (glass);
    pane.addAndMakeVisible (panel);
    for (juce::Component* c : { (juce::Component*) &stage, (juce::Component*) &pane, (juce::Component*) &cards, (juce::Component*) veil.get(), (juce::Component*) back.get() })
        addAndMakeVisible (c);
    addChildComponent (*offer);
}

MicView::~MicView() { if (keySource != nullptr) keySource->removeKeyListener (this); }

juce::Component& MicView::getBackButton() noexcept { return *back; }
juce::Component& MicView::getOffer() noexcept { return *offer; }

void MicView::resized()
{
    stage.setBounds (0, 0, MicStage::width, MicStage::height);
    const juce::Rectangle<int> onGlass ((int) MicStage::freeWidth, 11, MicPanel::width, MicPanel::height);
    pane.setBounds (onGlass.expanded (st::FrostPane::margin));
    glass.setGlassBounds (onGlass - pane.getPosition());
    panel.setBounds (glass.getGlassBounds());
    cards.setBounds (0, MicStage::height, getWidth(), MicCards::height);
    veil->setBounds (getLocalBounds());
    back->setBounds (16, 13, 78, 27);
    offer->setBounds (532, MicStage::height - 40, Offer::width, Offer::height);
    stage.setObstacle (0, back->getBounds().toFloat());
}

void MicView::tick (double dt)
{
    const bool on = isOn (proc, ids::micsOn);
    off.setTarget (on ? 0.0f : 1.0f);
    if (fresh) off.snap (off.target);
    if (off.tick (dt, 10.0f) || fresh)
    {
        veil->amount = off.current;
        veil->repaint();
        offer->setVisible (off.current > 0.01f);
        offer->setAlpha (off.current);
        offer->setInterceptsMouseClicks (! on, false);
    }
    stage.setObstacle (1, on ? juce::Rectangle<float>() : offer->getBounds().toFloat());
    stage.tick (dt);
    panel.tick (dt);
    cards.tick (dt);
    fresh = false;
}

void MicView::paint (juce::Graphics& g)
{
    // a hairline where the picture ends and the cards begin
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.fillRect (0.0f, (float) MicStage::height, (float) getWidth(), 0.7f);
}

void MicView::parentHierarchyChanged()
{
    // Escape goes back, wherever the keyboard is in the window
    auto* top = getTopLevelComponent();
    if (top == this) top = nullptr;
    if (keySource.getComponent() == top) return;
    if (keySource != nullptr) keySource->removeKeyListener (this);
    keySource = top;
    if (top != nullptr) top->addKeyListener (this);
}

bool MicView::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    if (key != juce::KeyPress::escapeKey || ! isVisible() || view.showsEffects()) return false;
    view.showEffects (true);
    return true;
}

} // namespace stag
