#include "PluginEditor.h"

using namespace stag;

StAgEditor::StAgEditor (StAgProcessor& p)
    : EditorBase (p, designWidth, designHeight), proc (p), view (p), strip (p, view), display (p, view), cards (p, view), mics (p, view), footer (p), presetName (p, header)
{
    header.setProductName ("AG");
    header.setLogoColour (st::Theme::get().silkMark);
    header.setMultiViewCallback ([this] { openMultiView(); });
    header.extendSettingsMenu = [this] (juce::PopupMenu& m)
    {
        juce::PopupMenu locks;
        locks.addSectionHeader ("Presets leave these alone");
        for (int i = 0; i < (int) Lock::count; ++i)
        {
            const auto l = (Lock) i;
            const bool closed = proc.isLocked (l);
            locks.addItem (lockName (l), true, closed, [this, l, closed] { proc.setLocked (l, ! closed); });
        }
        m.addSubMenu ("Locks", locks);
    };

    auto& content = getContent();
    for (juce::Component* c : { (juce::Component*) &display, (juce::Component*) &cards, (juce::Component*) &mics }) content.addChildComponent (c);
    for (juce::Component* c : { (juce::Component*) &strip, (juce::Component*) &footer }) content.addAndMakeVisible (c);
    header.setBufferedToImage (true);
    header.toFront (false);
    content.addAndMakeVisible (presetName);
    presetName.onClick = [this] { togglePresets(); };

    effects.snap (view.showsEffects() ? 1.0f : 0.0f);
    showViews();
    view.addChangeListener (this);
    dim.snap (isOn (proc, ids::bypass) ? 1.0f : 0.0f);
    content.addMouseListener (this, true);         // a click elsewhere closes the presets
    repaints = OneRepaint::install (content);
    clock = std::make_unique<st::FrameClock> (content, [this] (double dt) { onFrame (dt); });
    relayout();
}

StAgEditor::~StAgEditor()
{
    getContent().removeMouseListener (this);
    view.removeChangeListener (this);
    clock.reset();
    multiView.reset();
    browser.reset();
}

void StAgEditor::changeListenerCallback (juce::ChangeBroadcaster*) {}

void StAgEditor::showViews()
{
    const float a = effects.current;
    for (juce::Component* c : { (juce::Component*) &display, (juce::Component*) &cards }) { c->setVisible (a > 0.001f); c->setAlpha (a); }
    mics.setVisible (a < 0.999f);
    mics.setAlpha (1.0f - a);
}

void StAgEditor::onFrame (double dt)
{
    const OneRepaint::Frame together (repaints);
    strip.tick (dt);
    effects.setTarget (view.showsEffects() ? 1.0f : 0.0f);
    if (effects.tick (dt, 14.0f)) showViews();
    if (display.isVisible()) { display.tick (dt); cards.tick (dt); }
    if (mics.isVisible()) mics.tick (dt);
    dim.setTarget (isOn (proc, ids::bypass) ? 1.0f : 0.0f);
    if (dim.tick (dt, 10.0f)) getContent().repaint (0, headerHeight, designWidth, bodyBottom - headerHeight);
    if (browser != nullptr && browserFade.tick (dt, 16.0f)) placePresets();
}

void StAgEditor::layout (juce::Rectangle<int>)
{
    strip.setBounds (0, headerHeight, designWidth, TopStrip::height);
    const juce::Rectangle<int> body (0, bodyTop, designWidth, bodyBottom - bodyTop);
    display.setBounds (body);
    display.setFreeHeight (327);
    mics.setBounds (body);
    cards.setBounds (body.withTop (bodyBottom - 10 - CardRow::height));
    footer.setBounds (0, bodyBottom, designWidth, Footer::height);
    presetName.setBounds (header.getPresetArea().translated (header.getX(), header.getY()));
    placePresets();
    if (multiView != nullptr) multiView->setBounds (getContent().getLocalBounds());
}

void StAgEditor::paintBackground (juce::Graphics& g, juce::Rectangle<int> area)
{
    // static: render once per physical scale, blit afterwards
    const float pixelScale = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto full = getContent().getLocalBounds();
    if (backdrop.isNull() || std::abs (pixelScale - backdropScale) > 0.01f)
    {
        backdropScale = pixelScale;
        backdrop = juce::Image (juce::Image::RGB, juce::roundToInt ((float) full.getWidth() * pixelScale), juce::roundToInt ((float) full.getHeight() * pixelScale), true);   // (its last row may be half covered)
        juce::Graphics bg (backdrop);
        bg.addTransform (juce::AffineTransform::scale (pixelScale));
        style::paintBackdrop (bg, full.toFloat());
        style::paintHeader (bg, full.toFloat().withHeight ((float) headerHeight));
    }
    g.drawImage (backdrop, area.toFloat(), juce::RectanglePlacement::stretchToFit);
}

void StAgEditor::paintOverlay (juce::Graphics& g, juce::Rectangle<int>)
{
    // bypassed: the window dims (the footer stays bright, so Bypass is easy to find again)
    if (dim.current <= 0.001f) return;
    g.setColour (juce::Colours::black.withAlpha (0.42f * dim.current));
    g.fillRect (0, headerHeight, designWidth, bodyBottom - headerHeight);
}

//==============================================================================
void StAgEditor::togglePresets()
{
    if (browser != nullptr) { browser.reset(); return; }
    browser = std::make_unique<PresetBrowser> (proc);
    browser->onClose = [this]
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<StAgEditor> (this)] { if (safe != nullptr) safe->browser.reset(); });
    };
    getContent().addAndMakeVisible (*browser);
    browser->toFront (true);
    browserFade.snap (0.0f);
    browserFade.setTarget (1.0f);
    placePresets();
}

void StAgEditor::placePresets()
{
    if (browser == nullptr) return;
    const auto size = st::Popover::totalSize (PresetBrowser::panelWidth, PresetBrowser::panelHeight);
    browser->setBounds (presetName.getBounds().getCentreX() - size.x / 2, headerHeight - st::Popover::margin + 2 - juce::roundToInt ((1.0f - browserFade.current) * 10.0f), size.x, size.y);
    browser->setAlpha (browserFade.current);
}

void StAgEditor::mouseDown (const juce::MouseEvent& e)
{
    auto inside = [&e] (juce::Component* c) { return c != nullptr && (e.eventComponent == c || c->isParentOf (e.eventComponent)); };
    // the arrows beside the name step through the presets while the list is open
    if (browser != nullptr && ! inside (browser.get()) && ! inside (&header) && ! inside (&presetName)) browser.reset();
}

void StAgEditor::openMultiView()
{
    if (multiView != nullptr) { multiView.reset(); return; }
    st::MultiView::Options o;
    o.leftmostKind = "ST AG";
    multiView = std::make_unique<st::MultiView> (proc, o);
    multiView->onClose = [this]
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<StAgEditor> (this)] { if (safe != nullptr) safe->multiView.reset(); });
    };
    getContent().addAndMakeVisible (*multiView);
    multiView->setBounds (getContent().getLocalBounds());
    multiView->toFront (true);
}
