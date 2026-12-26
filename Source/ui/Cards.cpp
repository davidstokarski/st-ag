#include "Cards.h"

namespace stag
{

namespace
{
    constexpr float kRadius = 13.8f;
    constexpr int kTileHeader = 36;                 // of the EQ tile: its empty part moves the card

    float mix (float a, float b, float t) { return a + (b - a) * t; }

    /** Puts every setting of an effect back to its default, except its switch. */
    void resetModule (StAgProcessor& p, ModuleId m)
    {
        static const char* const groups[] = { "denoise", "squeak", "body", "eq", "compress", "saturate", "widen", "chorus", "delay", "reverb" };
        p.undoManager.beginNewTransaction ("Reset " + juce::String (moduleName (m)));
        for (auto* group : p.getParameterTree().getSubgroups (true))
        {
            if (group->getID() != groups[(size_t) m] && ! (m == ModuleId::eq && group->getID().startsWith ("band"))) continue;
            for (auto* prm : group->getParameters (true))
            {
                if (juce::exactlyEqual (prm->getValue(), prm->getDefaultValue()) || prm == &p.param (moduleSwitch (m))) continue;
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (prm->getDefaultValue());
                prm->endChangeGesture();
            }
        }
    }
}

//==============================================================================
ModuleCard::ModuleCard (StAgProcessor& p, const CardFeed& feed, ModuleId m, std::unique_ptr<EqTile> tile)
    : face (*this), inside (*this), proc (p), module (m), power (p, moduleSwitch (m), {}, "Switches " + juce::String (moduleName (m)) + " on or off"), picture (p, feed, m),
      amount (p, moduleAmount (m), amountLabel (m), amountTooltip (m)), eq (std::move (tile))
{
    if (eq == nullptr) detail = std::make_unique<EffectDetail> (p, feed, m);
    // what stands still is drawn once
    face.setInterceptsMouseClicks (false, false);
    for (auto* c : std::initializer_list<juce::Component*> { &face, &power }) c->setBufferedToImage (true);
    for (auto* c : std::initializer_list<juce::Component*> { &closed, &clip }) c->setInterceptsMouseClicks (false, true);
    closed.addAndMakeVisible (picture);
    closed.addAndMakeVisible (amount);
    clip.addAndMakeVisible (inner());
    clip.addChildComponent (fading);
    fading.source = &inner();
    clip.setVisible (false);
    for (auto* c : std::initializer_list<juce::Component*> { &face, &closed, &closedFading, &clip, &power }) addAndMakeVisible (*c);
    closedFading.source = &closed;
    closedFading.setVisible (false);
    clip.setVisible (false);
    tell();
    addMouseListener (&inside, true);
}

ModuleCard::~ModuleCard() { removeMouseListener (&inside); }

void ModuleCard::tell()
{
    setTooltip (openness > 0.5f ? juce::String ("Drag to change the order of the effects. Right-click for more.")
                                : juce::String (moduleName (module)) + ": click for all settings, drag to change the order of the effects, right-click for more");
}

void ModuleCard::setOpenness (float o, bool still, bool grows, int rest)
{
    if (juce::exactlyEqual (o, openness) && still == ! moving && grows == growing && rest == restWidth) return;
    growing = grows;
    restWidth = rest;
    const bool turned = (o > 0.5f) != (openness > 0.5f);
    openness = o;
    if (moving != ! still) face.setBufferedToImage (still);      // while it changes size every frame, a kept picture would only cost
    moving = ! still;
    const float out = 1.0f - smoothstep (o / 0.45f), in = smoothstep ((o - 0.3f) / 0.65f);
    const bool leaving = out > 0.01f && out < 0.995f;
    if (! leaving) closedFading.picture = {};
    closedFading.opacity = out;
    closedFading.setVisible (leaving);
    closed.setVisible (out >= 0.995f);
    if (leaving) closedFading.repaint();
    clip.setVisible (in > 0.01f);
    const bool through = in > 0.01f && in < 0.995f;
    if (! through) fading.picture = {};          // the next fade starts from the inside as it is then
    fading.opacity = in;
    fading.setVisible (through);
    inner().setVisible (in >= 0.995f);
    if (through) fading.repaint();
    if (turned) tell();
    placeInside();
    face.repaint();
}

void ModuleCard::setLifted (bool b)
{
    lifted = b;
    face.repaint();
}

void ModuleCard::tick (double dt)
{
    const bool on = isOn (proc, moduleSwitch (module));
    if (on != lit)
    {
        lit = on;
        amount.setAlpha (on ? 1.0f : 0.5f);
        face.repaint();
    }
    if (closed.isVisible()) picture.tick (dt, lit);
    if (! clip.isVisible()) return;
    if (eq != nullptr) eq->tick (dt);
    else detail->tick (dt, lit);
}

void ModuleCard::resized()
{
    face.setBounds (getLocalBounds());
    placeInside();
}

void ModuleCard::placeInside()
{
    const auto r = getLocalBounds().reduced (pad);
    if (r.isEmpty()) return;
    // everything keeps its distance to the bottom edge, which never moves: opening a card uncovers what is above
    closed.setBounds (r.withTop (r.getBottom() - closedHeight));
    closedFading.setBounds (closed.getBounds());
    const int w = moving && restWidth > 0 ? restWidth : closed.getWidth();
    picture.setBounds (6, 33, w - 12, 75);
    amount.setBounds (6, 120, w - 12, 42);
    clip.setBounds (r);
    inner().setBounds (0, r.getHeight() - openHeight, openWidth(), openHeight);
    fading.setBounds (inner().getBounds());
    const float o = openness;
    power.setPillSize (mix (15.5f, (float) TogglePill::pillWidth, o), mix (8.7f, (float) TogglePill::pillHeight, o));
    power.setBounds (juce::Rectangle<float> (mix (20.0f, 31.0f, o), 18.0f).withCentre ({ (float) r.getRight() - mix (12.9f, 22.5f, o), (float) r.getY() + mix (16.5f, 18.0f, o) }).toNearestInt());
}

void ModuleCard::paintFace (juce::Graphics& g) const
{
    const auto& t = st::Theme::get();
    const auto r = glass();
    const float edge = juce::jmax (0.8f * openness, lifted ? 1.0f : hover ? 0.28f : 0.0f);
    if (lifted)
    {
        // in the hand it covers what it passes
        g.setColour (t.bg1);
        g.fillRoundedRectangle (r, kRadius);
    }
    // while the row moves, a card has a new size on every frame: its glass is put together from the corners of one large card
    if (moving) style::paintMovingCard (g, r, kRadius, style::controlColour(), edge);
    else style::paintCard (g, r, kRadius, style::controlColour(), edge);

    // the name grows into the open card; the EQ's tile writes its own
    const float o = openness, shown = eq != nullptr ? 1.0f - smoothstep (o / 0.6f) : 1.0f;
    if (shown > 0.01f)
    {
        g.setFont (st::fonts::semibold (mix (10.6f, 12.9f, o)));
        g.setColour (t.text.withAlpha (shown));
        g.drawText (moduleName (module), juce::Rectangle<float> (r.getX() + mix (6.0f, 10.4f, o), r.getY() + mix (16.5f, 17.3f, o) - 10.0f, 90.0f, 20.0f), juce::Justification::centredLeft, false);
    }
    if (hover || lifted)
    {
        // a grip: this card can be moved
        g.setColour (juce::Colours::white.withAlpha (lifted ? 0.5f : 0.22f));
        for (int i = -2; i <= 2; ++i) g.fillEllipse (r.getCentreX() + (float) i * 4.6f - 0.9f, r.getY() + 3.2f, 1.8f, 1.8f);
    }
}

bool ModuleCard::isBackground (const juce::MouseEvent& e) const
{
    if (e.eventComponent == this || e.eventComponent == &closed || e.eventComponent == &clip || e.eventComponent == detail.get()) return true;
    return eq != nullptr && e.eventComponent == eq.get() && e.getMouseDownY() < kTileHeader;
}

void ModuleCard::mouseDown (const juce::MouseEvent& e)
{
    pressed = false;
    if (! isBackground (e)) return;
    if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); return; }
    pressed = true;                              // opens when let go, unless it is being moved
}

void ModuleCard::mouseDrag (const juce::MouseEvent& e)
{
    if (! pressed || getParentComponent() == nullptr) return;
    const float x = e.getEventRelativeTo (getParentComponent()).position.x;
    if (! lifted)
    {
        if (std::abs (e.getDistanceFromDragStartX()) < 5) return;
        if (onLift) onLift (x - (float) e.getDistanceFromDragStartX());
    }
    if (onDrag) onDrag (x);
}

void ModuleCard::mouseUp (const juce::MouseEvent& e)
{
    if (! pressed) return;
    pressed = false;
    if (lifted) { if (onDrop) onDrop(); }
    else if (glass().contains (e.getEventRelativeTo (this).position) && onSelect) onSelect();
}

void ModuleCard::mouseEnter (const juce::MouseEvent&) { if (! hover) { hover = true; face.repaint(); } }
void ModuleCard::mouseExit (const juce::MouseEvent&)  { if (hover && ! isMouseOver (true)) { hover = false; face.repaint(); } }

//==============================================================================
CardRow::CardRow (StAgProcessor& p, ViewState& v) : proc (p), view (v), feed (p), order (p.getModuleOrder()), selected (v.openCard())
{
    for (int i = 0; i < num; ++i)
    {
        const auto m = (ModuleId) i;
        auto& c = cards[(size_t) i];
        c = std::make_unique<ModuleCard> (p, feed, m, m == ModuleId::eq ? std::make_unique<EqTile> (p, v) : nullptr);
        c->onSelect = [this, m] { view.setOpenCard (m); };
        c->onMenu = [this, m] { st::showMenu (menuFor (m), cards[(size_t) m].get(), {}, true); };
        c->onLift = [this, m] (float x) { lift (m, x); };
        c->onDrag = [this] (float x) { drag (x); };
        c->onDrop = [this] { drop(); };
        opened[(size_t) i].snap (m == selected ? 1.0f : 0.0f);
        addAndMakeVisible (*c);
    }
    StillImage::keep (*this);                   // all but the pictures
}

CardRow::~CardRow() = default;

bool CardRow::hitTest (int x, int y)
{
    for (auto& c : cards) if (c->getGlass().contains (x, y)) return true;
    return false;
}

/** The closed cards share what the open one leaves, also on the way from one open card to the next: the row is always full. */
float CardRow::closedWidth() const
{
    float left = (float) (getWidth() - 2 * margin - (num - 1) * gap), shares = 0.0f;
    for (int i = 0; i < num; ++i)
    {
        left -= (float) cards[(size_t) i]->openWidth() * opened[(size_t) i].current;
        shares += 1.0f - opened[(size_t) i].current;
    }
    return left / juce::jmax (1.0f, shares);
}

float CardRow::widthOf (ModuleId m, float closedOne) const
{
    return closedOne + ((float) cards[(size_t) m]->openWidth() - closedOne) * opened[(size_t) m].current;
}

std::array<float, CardRow::num> CardRow::places (const ModuleOrder& o) const
{
    std::array<float, num> x {};
    const float one = closedWidth();
    float pos = (float) margin;
    for (auto m : o.modules)
    {
        x[(size_t) m] = pos;
        pos += widthOf (m, one) + (float) gap;
    }
    return x;
}

void CardRow::layoutCards()
{
    if (getWidth() == 0) return;
    const auto x = places (order);
    const float one = closedWidth();
    bool still = true;
    int rest = getWidth() - 2 * margin - (num - 1) * gap;
    for (int i = 0; i < num; ++i)
    {
        still = still && juce::exactlyEqual (opened[(size_t) i].current, opened[(size_t) i].target) && juce::exactlyEqual (glide[(size_t) i].current, 0.0f);
        if (opened[(size_t) i].target > 0.5f) rest -= cards[(size_t) i]->openWidth();
    }
    rest = (int) std::floor ((float) rest / (float) (num - 1));
    for (int i = 0; i < num; ++i)
    {
        const auto m = (ModuleId) i;
        // the gaps are the same everywhere, the cards take what rounding leaves
        const float left = m == lifted ? liftX : x[(size_t) i] + glide[(size_t) i].current;
        const int x0 = juce::roundToInt (left), x1 = juce::roundToInt (left + widthOf (m, one) + (float) gap) - gap;
        const float o = opened[(size_t) i].current;
        const int h = juce::roundToInt (mix ((float) ModuleCard::closedHeight, (float) ModuleCard::openHeight, o));
        cards[(size_t) i]->setBounds (juce::Rectangle<int> (x0, bottom - h, x1 - x0, h).expanded (ModuleCard::pad));
        cards[(size_t) i]->setOpenness (o, still, ! juce::exactlyEqual (o, opened[(size_t) i].target), rest);
    }
}

/** Takes on an order. The cards slide to their new places. */
void CardRow::arrange (const ModuleOrder& o, bool animate)
{
    const auto before = places (order), after = places (o);
    order = o;
    for (int i = 0; i < num; ++i)
    {
        auto& g = glide[(size_t) i];
        if (animate) { g.current += before[(size_t) i] - after[(size_t) i]; g.setTarget (0.0f); }
        else g.snap (0.0f);
    }
}

void CardRow::lift (ModuleId m, float x)
{
    lifted = m;
    setCachedComponentImage (nullptr);          // the card in the hand covers other pictures
    auto& card = *cards[(size_t) m];
    liftX = (float) card.getGlass().getX();
    liftGrab = x - liftX;
    card.setLifted (true);
    card.toFront (false);
}

void CardRow::drag (float x)
{
    if (lifted == ModuleId::count) return;
    const float w = widthOf (lifted, closedWidth());
    liftX = juce::jlimit (4.0f, juce::jmax (4.0f, (float) getWidth() - w - 4.0f), x - liftGrab);
    // the place whose spot is nearest to where the card is held
    int best = order.placeOf (lifted);
    float nearest = 1.0e9f;
    for (int place = 0; place < num; ++place)
    {
        auto o = order;
        o.move (lifted, place);
        if (const float d = std::abs (places (o)[(size_t) lifted] - liftX); d < nearest) { nearest = d; best = place; }
    }
    if (best != order.placeOf (lifted))
    {
        auto o = order;
        o.move (lifted, best);
        arrange (o, true);
    }
    layoutCards();
}

void CardRow::drop()
{
    if (lifted == ModuleId::count) return;
    const auto m = std::exchange (lifted, ModuleId::count);
    StillImage::keep (*this);
    cards[(size_t) m]->setLifted (false);
    glide[(size_t) m].current = liftX - places (order)[(size_t) m];
    glide[(size_t) m].setTarget (0.0f);
    proc.setModuleOrder (order);
    layoutCards();
}

void CardRow::cancelDrag()
{
    if (lifted == ModuleId::count) return;
    cards[(size_t) lifted]->cancelDrag();
    arrange (proc.getModuleOrder(), true);
    drop();                                      // into the order it came from: nothing to undo
}

juce::PopupMenu CardRow::menuFor (ModuleId m)
{
    juce::PopupMenu menu;
    const auto now = proc.getModuleOrder();
    juce::Component::SafePointer<CardRow> safe (this);
    auto move = [safe, m] (int place) { return [safe, m, place] { if (safe != nullptr) { auto o = safe->proc.getModuleOrder(); o.move (m, place); safe->proc.setModuleOrder (o); } }; };
    menu.addItem ("Reset " + juce::String (moduleName (m)), [safe, m] { if (safe != nullptr) resetModule (safe->proc, m); });
    menu.addSeparator();
    menu.addItem ("Move to Start", now.placeOf (m) > 0, false, move (0));
    menu.addItem ("Move to End", now.placeOf (m) < num - 1, false, move (num - 1));
    menu.addItem ("Restore Factory Order", now.toNumber() != 0, false, [safe] { if (safe != nullptr) safe->proc.setModuleOrder ({}); });
    return menu;
}

void CardRow::tick (double dt)
{
    feed.tick (dt);
    bool moves = false;
    if (lifted != ModuleId::count)
    {
        if (juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::escapeKey)) cancelDrag();
    }
    else if (const auto now = proc.getModuleOrder(); now.toNumber() != order.toNumber())
    {
        arrange (now, placed);
        moves = true;
    }
    if (const auto wanted = view.openCard(); wanted != selected || ! placed)
    {
        selected = wanted;
        for (int i = 0; i < num; ++i)
        {
            opened[(size_t) i].setTarget ((ModuleId) i == selected ? 1.0f : 0.0f);
            if (! placed) opened[(size_t) i].snap (opened[(size_t) i].target);
        }
        cards[(size_t) selected]->toFront (false);
        moves = true;
    }
    placed = true;
    for (auto& o : opened)
        if (! juce::exactlyEqual (o.current, o.target)) { o.tick (dt, 12.0f); if (std::abs (o.current - o.target) < 0.0015f) o.snap (o.target); moves = true; }
    for (auto& g : glide)
        if (! juce::exactlyEqual (g.current, g.target)) { g.tick (dt, 14.0f); if (std::abs (g.current) < 0.3f) g.snap (0.0f); moves = true; }
    if (moves) layoutCards();
    for (auto& c : cards) c->tick (dt);
}

} // namespace stag
