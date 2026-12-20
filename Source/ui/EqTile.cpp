#include "EqTile.h"

namespace stag
{

EqTile::EqTile (StAgProcessor& p, ViewState& v) : proc (p), view (v), tabs (p, v), manual (p, v), profile (p, v)
{
    tab.snap (view.profileTab() ? 0.0f : 1.0f);
    addChildComponent (profile);
    addChildComponent (manual);
    addAndMakeVisible (tabs);
    showTab();
}

EqTile::~EqTile() = default;

void EqTile::resized()
{
    profile.setBounds (0, 0, width, height);
    manual.setBounds (0, 0, width, height);
    tabs.setBounds (33, 6, 134, 22);
}

void EqTile::showTab()
{
    const float a = smoothstep (tab.current);
    manual.setVisible (a > 0.004f);
    manual.setAlpha (a);
    profile.setVisible (a < 0.996f);
    profile.setAlpha (1.0f - a);
    const bool toProfile = view.profileTab();
    manual.setInterceptsMouseClicks (false, ! toProfile);
    profile.setInterceptsMouseClicks (false, toProfile);
}

void EqTile::tick (double dt)
{
    tabs.tick (dt);
    tab.setTarget (view.profileTab() ? 0.0f : 1.0f);
    const float was = tab.current;
    tab.tick (dt, 16.0f);
    if (! juce::exactlyEqual (was, tab.current)) showTab();
    if (manual.isVisible()) manual.tick (dt);
    if (profile.isVisible()) profile.tick (dt);
}

bool EqTile::hitTest (int x, int y)
{
    if (x >= width - 50 && y < 36) return false;          // the card's switch
    if (y >= 34) return true;
    const juce::Point<int> p (x, y);
    auto over = [&p] (const juce::Component& c) { return c.isVisible() && c.getBounds().contains (p); };
    if (over (tabs)) return true;
    if (view.profileTab()) return false;
    for (auto* c : manual.getChildren()) if (over (*c)) return true;
    return false;
}

bool EqTile::keyPressed (const juce::KeyPress& key)
{
    if (key != juce::KeyPress::deleteKey && key != juce::KeyPress::backspaceKey) return false;
    const int band = view.profileTab() ? -1 : view.band();
    if (band < 0) return false;
    eqbands::remove (proc, band);
    return true;
}

void EqTile::paint (juce::Graphics& g)
{
    g.setFont (st::fonts::semibold (12.8f));
    g.setColour (st::Theme::get().text);
    g.drawText ("EQ", juce::Rectangle<float> (10.6f, 7.2f, 24.0f, 20.0f), juce::Justification::centredLeft, false);
}

} // namespace stag
