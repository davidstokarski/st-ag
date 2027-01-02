// The strip at the top, the row of effect cards and the module for the multiview: what clicks and drags do, that nothing is out
// of reach or cut off, what a frame costs, and pictures of every state.
#include "Harness.h"
#include <ui/Strip.h>
#include <st_shell/testing/st_cards.h>
#include <ui/Cards.h>
#include <ui/TopStrip.h>
#include <st_shell/testing/st_gestures.h>
#include <st_shell/testing/st_window.h>

#if ! JUCE_WINDOWS
#include <cstdlib>
#include <time.h>
#endif
#if JUCE_MAC
#include <pthread.h>
#endif

using namespace stag;
using test::check;
using test::set;

namespace
{
    struct Window
    {
        explicit Window (std::function<void (StAgProcessor&)> setup = test::designState)
        {
            p.setPlayConfigDetails (2, 2, 48000.0, 512);
            p.prepareToPlay (48000.0, 512);
            if (setup) setup (p);
            p.applyPendingChanges();
            ed.reset (dynamic_cast<StAgEditor*> (p.createEditor()));
            ed->setSize (StAgEditor::designWidth, StAgEditor::designHeight);
            ed->driveFramesManually();
            frames (2);
        }
        void frames (int n) { for (int i = 0; i < n; ++i) ed->stepFrame (1.0 / 60.0); }
        void settle() { frames (90); }
        void play (int n) { for (int i = 0; i < n; ++i) { test::runGuitar (p, 2); ed->stepFrame (1.0 / 60.0); } }
        juce::Image paint() { return ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f); }
        CardRow& cards() { return ed->getCards(); }
        ModuleCard& card (ModuleId m) { return cards().getCard (m); }
        juce::Rectangle<int> glass (ModuleId m) { return card (m).getGlass(); }

        StAgProcessor p;
        std::unique_ptr<StAgEditor> ed;
    };

    /** A press, a drag or a release on a card, given in the row's coordinates. */
    struct Hand
    {
        Hand (CardRow& r, ModuleId m) : row (r), card (r.getCard (m)), start (card.getGlass().toFloat().getTopLeft().translated (30.0f, 8.0f)), now (start) { card.mouseDown (event()); }
        void to (float dx) { now = start.translated (dx, 2.0f); card.mouseDrag (event()); }
        void letGo() { card.mouseUp (event()); }
        juce::MouseEvent event()
        {
            const auto t = juce::Time::getCurrentTime();
            const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), now, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                      &row, &row, t, start, t, 1, ! juce::approximatelyEqual (now.x, start.x));
            const auto on = e.getEventRelativeTo (&card);
            return { on.source, on.position, on.mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &card, &card, t, on.mouseDownPosition, t, 1, on.mouseWasDraggedSinceMouseDown() };
        }
        CardRow& row;
        ModuleCard& card;
        juce::Point<float> start, now;
    };

    template <typename T> void everyChild (juce::Component& c, const std::function<void (T&)>& f)
    {
        if (auto* t = dynamic_cast<T*> (&c)) f (*t);
        for (auto* child : c.getChildren()) everyChild<T> (*child, f);
    }

    juce::Array<juce::AudioProcessorParameter*> parametersOf (StAgProcessor& p, ModuleId m)
    {
        static const char* const groups[] = { "denoise", "squeak", "body", "eq", "compress", "saturate", "widen", "chorus", "delay", "reverb" };
        for (auto* g : p.getParameterTree().getSubgroups (true)) if (g->getID() == groups[(size_t) m]) return g->getParameters (true);
        return {};
    }

    /** The cards from left to right with the same gap everywhere, from margin to margin. */
    void checkRow (Window& w, const juce::String& when)
    {
        int x = 15;
        for (auto m : w.cards().getShownOrder().modules)
        {
            const auto g = w.glass (m);
            if (g.getX() != x) { check (false, when + ": " + moduleName (m) + " starts at " + juce::String (g.getX()) + " instead of " + juce::String (x)); return; }
            if (g.getWidth() < 55 || g.getBottom() != 213) { check (false, when + ": " + moduleName (m) + " is " + g.toString()); return; }
            x = g.getRight() + 6;
        }
        check (x - 6 == StAgEditor::designWidth - 15, when + ": the row ends at " + juce::String (x - 6));
    }

    void click (juce::Component& c, juce::Point<float> p) { st::testing::click (c, p); }

    /** Milliseconds of work of this thread: what other programs on the machine do doesn't count. */
    double busy() { return test::threadMs(); }
}

//==============================================================================
/** As the system sends it, through the window: whatever moves away from under the pointer, it is what the first notch turned. */
static test::Suite wheel ("cards: the wheel over every control of every open card, with the mouse at rest", []
{
    Window w;
    st::testing::Window screen (w.ed->getWidth(), w.ed->getHeight());
    screen.addAndMakeVisible (*w.ed);
    for (int m = 0; m < kNumModules; ++m)
    {
        ViewState (w.p).setOpenCard ((ModuleId) m);
        w.settle();
        for (int mods : { 0, (int) juce::ModifierKeys::shiftModifier })
        {
            const int n = st::testing::checkWheel (w.p, *w.ed, [&] { st::pumpMessages (0.001); w.frames (1); }, [&] (bool ok, const juce::String& what) { check (ok, juce::String (moduleName ((ModuleId) m)) + ", " + what); }, mods);
            check (n > 5, juce::String (moduleName ((ModuleId) m)) + ": " + juce::String (n) + " controls take it");
        }
    }
    screen.removeChildComponent (w.ed.get());
});

//==============================================================================
static test::Suite dragging ("cards: dragging changes the order once", []
{
    Window w;
    w.settle();
    w.p.apvts.copyState();
    w.p.undoManager.clearUndoHistory();
    struct Count : juce::AudioProcessorParameter::Listener
    {
        void parameterValueChanged (int, float) override { ++changes; }
        void parameterGestureChanged (int, bool) override {}
        int changes = 0;
    } count;
    w.p.param (ids::order).addListener (&count);

    const auto before = w.p.getModuleOrder();
    {
        Hand hand (w.cards(), ModuleId::deNoise);
        for (int i = 1; i <= 24; ++i) { hand.to ((float) i * 7.0f); w.frames (1); }
        check (w.cards().isDragging(), "the card is in the hand");
        check (w.p.getModuleOrder().toNumber() == before.toNumber() && count.changes == 0, "nothing is set while the card is in the hand");
        check (w.cards().getShownOrder().placeOf (ModuleId::deNoise) == 2, "the others make room: place " + juce::String (w.cards().getShownOrder().placeOf (ModuleId::deNoise)));
        hand.letGo();
    }
    auto wanted = before;
    wanted.move (ModuleId::deNoise, 2);
    check (w.p.getModuleOrder().toNumber() == wanted.toNumber(), "dropped: " + w.p.getModuleOrder().toText());
    check (count.changes == 1, "the order is set " + juce::String (count.changes) + " times");
    check (w.cards().isDragging() == false, "the hand is empty");
    w.settle();
    checkRow (w, "after a drop");
    w.p.apvts.copyState();
    check (w.p.undoManager.undo() && w.p.getModuleOrder().toNumber() == before.toNumber(), "one undo step brings the old order back");
    check (! w.p.undoManager.canUndo(), "and there is only that step");
    w.settle();
    check (w.cards().getShownOrder().toNumber() == before.toNumber(), "the cards follow the undo");
    checkRow (w, "after the undo");

    // back to the old place, and Escape
    count.changes = 0;
    for (int way = 0; way < 2; ++way)
    {
        Hand hand (w.cards(), ModuleId::saturate);
        for (int i = 1; i <= 20; ++i) { hand.to ((float) i * 9.0f); w.frames (1); }
        check (w.cards().getShownOrder().placeOf (ModuleId::saturate) > 5, "moved away");
        if (way == 0) for (int i = 20; i >= 0; --i) { hand.to ((float) i * 9.0f); w.frames (1); }
        else
        {
            w.cards().cancelDrag();
            check (! w.cards().isDragging(), "Escape lets go");
            hand.to (250.0f);
            check (! w.cards().isDragging(), "and the rest of the drag does nothing");
        }
        hand.letGo();
        w.settle();
        check (w.p.getModuleOrder().toNumber() == before.toNumber() && count.changes == 0, way == 0 ? "a drop at the old place changes nothing" : "Escape changes nothing");
        check (w.p.uiState.getProperty ("card") == juce::var ((int) ModuleId::eq), "a drag does not open the card");
        checkRow (w, "after a drag without a result");
    }

    // the open card moves like the others, by its empty top
    Hand hand (w.cards(), ModuleId::eq);
    for (int i = 1; i <= 30; ++i) { hand.to ((float) i * -9.0f); w.frames (1); }
    hand.letGo();
    check (w.p.getModuleOrder().placeOf (ModuleId::eq) == 0, "the open card to the start: " + w.p.getModuleOrder().toText());
    w.settle();
    checkRow (w, "open card first");
    w.p.param (ids::order).removeListener (&count);
});

static test::Suite opening ("cards: one is open, the row is always full", []
{
    Window w;
    w.settle();
    checkRow (w, "at the start");
    check (w.glass (ModuleId::eq).getWidth() == EqTile::width && w.glass (ModuleId::eq).getHeight() == EqTile::height, "the EQ's card: " + w.glass (ModuleId::eq).toString());
    for (int i = 0; i < kNumModules; ++i)
    {
        const auto m = (ModuleId) ((i * 3 + 1) % kNumModules);
        auto& card = w.card (m);
        click (card, { 30.0f, 20.0f });
        check (ViewState (w.p).openCard() == m, juce::String ("a click opens ") + moduleName (m));
        // in the middle of the change another one is opened now and then
        for (int f = 0; f < (i % 3 == 2 ? 5 : 80); ++f) { w.frames (1); checkRow (w, juce::String ("opening ") + moduleName (m) + ", frame " + juce::String (f)); }
        if (i % 3 == 2) continue;
        check (card.getGlass().getWidth() == card.openWidth() && card.getGlass().getHeight() == ModuleCard::openHeight, juce::String (moduleName (m)) + " is open: " + card.getGlass().toString());
        int open = 0;
        for (int j = 0; j < kNumModules; ++j) if (w.glass ((ModuleId) j).getHeight() > ModuleCard::closedHeight) ++open;
        check (open == 1, juce::String (open) + " cards are open");
        click (card, { 30.0f, 12.0f });
        w.frames (30);
        check (ViewState (w.p).openCard() == m, "a click on the open card leaves it open");
    }
    // a control and the switch of a closed card work without opening it
    ViewState (w.p).setOpenCard (ModuleId::eq);
    w.settle();
    auto& card = w.card (ModuleId::chorus);
    const bool before = isOn (w.p, ids::chorusOn);
    everyChild<TogglePill> (card, [] (TogglePill& t) { st::testing::click (t, t.getLocalBounds().toFloat().getCentre()); });
    check (isOn (w.p, ids::chorusOn) != before && ViewState (w.p).openCard() == ModuleId::eq, "the switch of a closed card only switches");
});

static test::Suite reachable ("cards: every setting is in the open card", []
{
    Window w;
    int count = 0;
    for (int i = 0; i < kNumModules; ++i)
    {
        const auto m = (ModuleId) i;
        auto* detail = w.card (m).getDetail();
        if (m == ModuleId::eq) { check (detail == nullptr && w.card (m).getEqTile() != nullptr, "the EQ has its tile"); continue; }
        ViewState (w.p).setOpenCard (m);
        const juce::String name (moduleName (m));
        for (int sync = 0; sync < (m == ModuleId::delay ? 2 : 1); ++sync)
        {
            if (m == ModuleId::delay) set (w.p, ids::delaySync, (float) sync);
            w.settle();
            auto& controls = detail->getControls();
            for (auto* prm : parametersOf (w.p, m))
            {
                const auto id = dynamic_cast<juce::AudioProcessorParameterWithID*> (prm)->getParameterID();
                if (id == moduleSwitch (m)) continue;
                int found = 0;
                for (auto& c : controls) if (&c->getParameter() == prm && c->isVisible()) ++found;
                const bool other = id == (sync == 0 ? ids::delayNote : ids::delayTime) && m == ModuleId::delay;
                check (found == (other ? 0 : 1), name + ": " + id + " is there " + juce::String (found) + " times");
                ++count;
            }
            // nothing is cut off, nothing touches
            const auto inside = detail->getLocalBounds().reduced (10, 7);
            std::vector<juce::Component*> all;
            for (auto* c : detail->getChildren()) if (c->isVisible()) all.push_back (c);
            for (size_t a = 0; a < all.size(); ++a)
            {
                check (inside.contains (all[a]->getBounds()), name + ": something reaches over the edge at " + all[a]->getBounds().toString());
                for (size_t b = a + 1; b < all.size(); ++b) check (! all[a]->getBounds().expanded (3).intersects (all[b]->getBounds().expanded (3)), name + ": two things touch at " + all[a]->getBounds().toString());
            }
        }
        // every value fits its field, at any position; also on the closed card, which is narrower
        auto fits = [&] (FillSlider& s, int width)
        {
            auto& prm = s.getParameter();
            const auto big = st::fonts::semibold (12.5f);
            float widest = 0.0f;
            for (float v = 0.0f; v <= 1.0f; v += 0.01f) widest = juce::jmax (widest, st::fonts::stringWidth (big, withMinus (prm.getText (v, 32))));
            check (widest + 8.9f + 3.0f <= (float) width, name + ": " + prm.getName (40) + " needs " + juce::String (widest, 1) + " px in " + juce::String (width));
        };
        everyChild<FillSlider> (*detail, [&] (FillSlider& s) { fits (s, s.getWidth()); });
        ViewState (w.p).setOpenCard (ModuleId::eq);
        w.settle();
        everyChild<FillSlider> (w.card (m), [&] (FillSlider& s) { if (s.getParentComponent() != detail) fits (s, s.getWidth()); });
    }
    check (count > 45, juce::String (count) + " settings");
});

static test::Suite tooltips ("cards: gestures and tooltips", []
{
    Window w;
    int values = 0;
    for (int i = 0; i < kNumModules; ++i)
    {
        const auto m = (ModuleId) i;
        if (m == ModuleId::eq) continue;
        ViewState (w.p).setOpenCard (m);
        w.settle();
        everyChild<juce::SettableTooltipClient> (w.card (m), [&] (juce::SettableTooltipClient& c) { check (c.getTooltip().isNotEmpty(), juce::String (moduleName (m)) + ": something has no tooltip"); });
        everyChild<DragControl> (*w.card (m).getDetail(), [&] (DragControl& c)
        {
            if (! c.isVisible()) return;
            ++values;
            const auto at = c.getLocalBounds().toFloat().withTrimmedTop (20.0f).getCentre();
            auto& prm = c.getParameter();
            st::testing::checkGesturesAt (c, at, prm, [] (bool ok, const juce::String& what) { check (ok, what); });
            const float before = prm.getValue();
            for (bool emptied : { true, false })
            {
                prm.setValueNotifyingHost (prm.convertTo0to1 (prm.convertFrom0to1 (0.3337f)));
                const float exact = prm.getValue();
                st::testing::doubleClick (c, at);
                if (auto* field = st::testing::openField (c)) { if (emptied) field->setText ({}, false); if (field->onReturnKey) field->onReturnKey(); }
                check (std::abs (prm.getValue() - exact) < 1.0e-6f, prm.getName (64) + (emptied ? ": an emptied" : ": an untouched") + " field changes nothing, from " + prm.getText (exact, 32) + " to " + prm.getCurrentValueAsText());
            }
            prm.setValueNotifyingHost (before);
        });
    }
    check (values > 30, juce::String (values) + " values");
    everyChild<juce::SettableTooltipClient> (w.ed->getStrip(), [&] (juce::SettableTooltipClient& c) { check (c.getTooltip().isNotEmpty(), "something in the strip has no tooltip"); });
    int knobs = 0;
    everyChild<st::Knob> (w.ed->getStrip(), [&] (st::Knob& k)
    {
        ++knobs;
        st::testing::checkGesturesAt (k, k.getDialBounds().getCentre(), k.getParameter(), [] (bool ok, const juce::String& what) { check (ok, what); });
    });
    check (knobs == 3, juce::String (knobs) + " knobs in the strip");
});

static test::Suite menus ("cards: the menu", []
{
    Window w;
    w.settle();
    auto choose = [&w] (ModuleId m, const juce::String& text)
    {
        const auto menu = w.cards().menuFor (m);
        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            if (it.getItem().text == text)
            {
                const bool enabled = it.getItem().isEnabled;
                if (enabled && it.getItem().action) it.getItem().action();
                return enabled;
            }
        check (false, "no entry " + text);
        return false;
    };
    check (choose (ModuleId::squeak, "Move to End") && w.p.getModuleOrder().placeOf (ModuleId::squeak) == 9, "to the end");
    check (! choose (ModuleId::squeak, "Move to End"), "there it can't go further");
    check (choose (ModuleId::reverb, "Move to Start") && w.p.getModuleOrder().placeOf (ModuleId::reverb) == 0, "to the start");
    w.settle();
    checkRow (w, "after the menu");
    check (choose (ModuleId::body, "Restore Factory Order") && w.p.getModuleOrder().toNumber() == 0, "factory order");
    check (! choose (ModuleId::body, "Restore Factory Order"), "once is enough");
    set (w.p, ids::delayFeedback, 70.0f);
    check (choose (ModuleId::delay, "Reset Delay") && std::abs (raw (w.p, ids::delayFeedback) - 25.0f) < 0.01f && isOn (w.p, ids::delayOn), "reset leaves the switch alone");
    check (choose (ModuleId::eq, "Reset EQ") && ! isOn (w.p, ids::band (3, "used")), "resetting the EQ clears its bands");
});

static test::Suite stripClicks ("cards: the strip", []
{
    Window w;
    w.settle();
    auto& strip = w.ed->getStrip();
    ViewState view (w.p);
    auto centre = [] (juce::Component& c) { return c.getLocalBounds().toFloat().getCentre(); };
    check (w.ed->getContent().getLocalArea (&strip.source, strip.source.getLocalBounds()).getWidth() < 50, "the source switch stays small");

    click (strip.mics, { 60.0f, 24.0f });
    check (! view.showsEffects(), "a click on the card opens the mic view");
    w.settle();
    click (strip.mics, { 60.0f, 24.0f });
    check (view.showsEffects(), "another one closes it");
    click (strip.mics, { 170.0f, 60.0f });
    check (! view.showsEffects() && view.mic() == bodyMic, "a click on a microphone takes it in hand");
    everyChild<TogglePill> (strip.mics, [&] (TogglePill& t) { st::testing::click (t, centre (t)); });
    check (! isOn (w.p, ids::micsOn) && ! view.showsEffects(), "the switch only switches");

    click (strip.source, { 35.0f, 30.0f });
    check (! w.p.isPluggedIn(), "a click anywhere on the source switch changes over");
    w.settle();
    check (view.showsEffects(), "mic'd up the effects are shown");
    const auto before = (int) w.p.uiState.getProperty ("view");
    click (strip.mics, { 60.0f, 24.0f });
    check ((int) w.p.uiState.getProperty ("view") == before, "the resting card does nothing");
    check (strip.mics.getTooltip().contains ("mic'd up"), "and says why: " + strip.mics.getTooltip());
    check (strip.mics.getAlpha() < 0.6f, "it is dimmed");
    click (strip.source, { 10.0f, 10.0f });
    check (w.p.isPluggedIn(), "and back");
    w.settle();

    // tuner: reads, holds for a moment, leaves
    auto& tuner = strip.tuner;
    for (int i = 0; i < 40; ++i) tuner.show ({ 40, 4.0f }, 1.0 / 60.0);
    const auto menu = tuner.menu();
    int entries = 0;
    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();) if (it.getItem().text == "442 Hz") { it.getItem().action(); ++entries; }
    check (entries == 1 && std::abs (raw (w.p, ids::refPitch) - 442.0f) < 0.05f, "the reference pitch from the menu");
    st::testing::click (tuner, { 40.0f, 40.0f }, juce::ModifierKeys::commandModifier);
    check (std::abs (raw (w.p, ids::refPitch) - 440.0f) < 0.05f, "Cmd-click resets it");
    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();) if (it.getItem().text.startsWith ("Type")) it.getItem().action();
    auto* field = st::testing::openField (tuner);
    check (field != nullptr, "typing opens a field");
    if (field != nullptr) { field->setText ("437.5", false); if (field->onReturnKey) field->onReturnKey(); }
    check (std::abs (raw (w.p, ids::refPitch) - 437.5f) < 0.06f, "the typed pitch: " + juce::String (raw (w.p, ids::refPitch), 2));

    // the guitar's pills
    everyChild<GuitarPill> (strip, [&] (GuitarPill& pill)
    {
        const auto* choices = dynamic_cast<juce::AudioParameterChoice*> (&pill.getParameter());
        for (auto& name : choices->choices)
        {
            const float room = (float) pill.getWidth() - GuitarPill::textStart - GuitarPill::textEnd, need = st::fonts::stringWidth (st::fonts::semibold (12.4f), name);
            check (need * 0.84f <= room, name + " does not fit its pill: " + juce::String (need, 1) + " px in " + juce::String (room, 1));
            if (need > room) std::cout << "  " << name << " is written smaller (" << juce::String (juce::roundToInt (100.0f * room / need)) << " %)\n";
        }
    });
});

static test::Suite module ("cards: the module for the multiview", []
{
    Window w;
    st::testing::checkCard (w.p, [] (bool ok, const juce::String& what) { check (ok, what); });
    for (int width : { 480, 560, 680 })
    {
        StripView strip (w.p);
        strip.setSize (width, 148);
        strip.tick (0.02);
        for (int i = 0; i < kNumModules; ++i)
        {
            const auto m = (ModuleId) i;
            const auto r = strip.getMark (m);
            check (strip.pictureArea().contains (r), juce::String (moduleName (m)) + " lies outside at a width of " + juce::String (width));
            const bool before = isOn (w.p, moduleSwitch (m));
            click (strip, r.getCentre());
            check (isOn (w.p, moduleSwitch (m)) != before, juce::String (moduleName (m)) + " switches");
            click (strip, r.getCentre());
        }
        check (&strip.getKnob (0)->getParameter() == &w.p.param (ids::micsBlend), "plugged in: Mics");
    }
    auto order = w.p.getModuleOrder();
    order.move (ModuleId::reverb, 0);
    StripView strip (w.p);
    strip.setSize (680, 148);
    const auto first = strip.getMark (ModuleId::deNoise);
    w.p.setModuleOrder (order);
    check (strip.getMark (ModuleId::reverb) == first, "the marks follow the order");
    set (w.p, ids::source, 1.0f);
    StripView other (w.p);
    other.setSize (680, 148);
    check (&other.getKnob (0)->getParameter() == &w.p.param (ids::bodyAmount), "mic'd up: Body");
});

static test::Suite resting ("cards: pictures rest without a change", []
{
    Window w;
    w.play (30);
    juce::AudioBuffer<float> silence (2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 2000; ++i) { silence.clear(); w.p.processBlock (silence, midi); if (i % 4 == 0) w.frames (1); }
    w.paint();
    std::vector<Miniature*> all;
    everyChild<Miniature> (w.cards(), [&] (Miniature& m) { all.push_back (&m); });
    check (all.size() == 19, juce::String (all.size()) + " pictures");
    std::vector<int> before;
    for (auto* m : all) before.push_back (m->getNumPaints());
    for (int i = 0; i < 60; ++i) { silence.clear(); w.p.processBlock (silence, midi); w.frames (1); w.paint(); }
    int painted = 0;
    for (size_t i = 0; i < all.size(); ++i) painted += all[i]->getNumPaints() - before[i];
    check (painted <= 60 * 2, "in silence the pictures were drawn " + juce::String (painted) + " times in 60 frames");   // Chorus drifts on while it is on
});

/** What one frame of the whole window costs at 2x while the guitar plays: everything is painted, as if the host asked for all of
    it every time. "opening": a card opens every 16 frames, so the row is always on its way. */
static test::Suite frameTime ("cards: frame time", []
{
   #if JUCE_MAC
    pthread_set_qos_class_self_np (QOS_CLASS_USER_INTERACTIVE, 0);     // as a window's thread: on the fast cores
   #endif
    for (int scene = 0; scene < 3; ++scene)
    {
        static const char* const names[] = { "EQ open", "Reverb open", "opening" };
        Window w ([] (StAgProcessor& p) { test::designState (p); set (p, ids::chorusOn, 1.0f); set (p, ids::compAmount, 60.0f); });
        if (scene == 1) ViewState (w.p).setOpenCard (ModuleId::reverb);
        w.play (120);
        w.paint();
        auto at = [] (const std::vector<double>& v, double part) { return v[(size_t) (part * (double) (v.size() - 1))]; };
        std::vector<double> whole, tick, clock;
        int tries = 0;
        // other programs can slow a whole run down (also this thread's own work, when they share the cores and their memory):
        // a run that is too slow is repeated, up to three times
        do
        {
            whole.clear(); tick.clear(); clock.clear();
            ++tries;
            for (int i = 0; i < 160; ++i)
            {
                if (scene == 2 && i % 16 == 0) ViewState (w.p).setOpenCard ((ModuleId) ((i / 16) % kNumModules));
                test::runGuitar (w.p, 2);
                const auto c0 = juce::Time::getMillisecondCounterHiRes();
                const auto t0 = busy();
                w.ed->stepFrame (1.0 / 60.0);
                const auto t1 = busy();
                w.paint();
                whole.push_back (busy() - t0);
                tick.push_back (t1 - t0);
                clock.push_back (juce::Time::getMillisecondCounterHiRes() - c0);
            }
            for (auto* v : { &whole, &tick, &clock }) std::sort (v->begin(), v->end());
        }
        while (at (whole, 0.5) >= 10.0 && tries < 3);

        // the display behind the cards on its own, for comparison
        std::vector<double> display;
        auto& back = w.ed->getDisplay();
        for (int i = 0; i < 40; ++i)
        {
            test::runGuitar (w.p, 2);
            w.ed->stepFrame (1.0 / 60.0);
            const auto t0 = busy();
            back.createComponentSnapshot (back.getLocalBounds(), true, 2.0f);
            display.push_back (busy() - t0);
        }
        std::sort (display.begin(), display.end());
        juce::String load;
       #if ! JUCE_WINDOWS
        double now[1] = {};
        if (getloadavg (now, 1) == 1) load = ", machine load " + juce::String (now[0], 1);
       #endif
        std::cout << "  " << juce::String (names[scene]).paddedRight (' ', 12) << " whole window at 2x: median " << juce::String (at (whole, 0.5), 2) << " ms, 95 % " << juce::String (at (whole, 0.95), 2)
                  << " ms; the update " << juce::String (at (tick, 0.5), 2) << " ms, the display alone " << juce::String (at (display, 0.5), 2)
                  << " ms (work of this thread; by the clock " << juce::String (at (clock, 0.5), 2) << " ms" << load << (tries > 1 ? ", try " + juce::String (tries) : juce::String()) << ")\n";
        check (at (whole, 0.5) < 10.0 * st::paintTimeSlack(), juce::String (names[scene]) + ": a frame takes " + juce::String (at (whole, 0.5), 2) + " ms");
    }
});

//==============================================================================
static test::Shot shotDesign ("cards_1A", test::designState);
static test::Shot shotMics ("cards_1E", [] (StAgProcessor& p) { test::designState (p); p.uiState.setProperty ("view", 1, nullptr); });
static test::Shot shotMicdUp ("cards_1G", [] (StAgProcessor& p) { test::designState (p); set (p, ids::source, 1.0f); });

namespace
{
    test::Shot openShot (const char* name, ModuleId m)
    {
        return test::Shot (name, [m] (StAgProcessor& p)
        {
            test::designState (p);
            set (p, moduleSwitch (m), 1.0f);
            p.uiState.setProperty ("card", (int) m, nullptr);
        });
    }
}
static test::Shot shotNoise    = openShot ("cards_open_denoise", ModuleId::deNoise);
static test::Shot shotSqueak   = openShot ("cards_open_squeak", ModuleId::squeak);
static test::Shot shotBody     = openShot ("cards_open_body", ModuleId::body);
static test::Shot shotCompress = openShot ("cards_open_compress", ModuleId::compress);
static test::Shot shotSaturate = openShot ("cards_open_saturate", ModuleId::saturate);
static test::Shot shotWiden    = openShot ("cards_open_widen", ModuleId::widen);
static test::Shot shotChorus   = openShot ("cards_open_chorus", ModuleId::chorus);
static test::Shot shotDelay    = openShot ("cards_open_delay", ModuleId::delay);
static test::Shot shotReverb   = openShot ("cards_open_reverb", ModuleId::reverb);
static test::Shot shotDelayFree ("cards_open_delay_free", [] (StAgProcessor& p)
{
    test::designState (p);
    p.uiState.setProperty ("card", (int) ModuleId::delay, nullptr);
    for (auto& [id, v] : std::initializer_list<std::pair<juce::String, float>> { { ids::delaySync, 0 }, { ids::delayPingPong, 1 }, { ids::delayTime, 480 }, { ids::delayFeedback, 60 }, { ids::delayMix, 40 }, { ids::delayOn, 0 } }) set (p, id, v);
});
static test::Shot shotDrag ("cards_drag", test::designState, [] (StAgEditor& ed)
{
    Hand hand (ed.getCards(), ModuleId::compress);
    for (int i = 1; i <= 20; ++i) hand.to ((float) i * 8.5f);
});
static test::Shot shotMorph ("cards_morph", test::designState, [] (StAgEditor& ed) { ed.getView().setOpenCard (ModuleId::saturate); }, 1.0f, 16);
static test::Shot shotHalfway ("cards_halfway", test::designState, [] (StAgEditor& ed) { ed.getView().setOpenCard (ModuleId::saturate); }, 1.0f, 11);
static test::Shot shotLarge ("cards_large", [] (StAgProcessor& p) { test::designState (p); p.uiState.setProperty ("card", (int) ModuleId::chorus, nullptr); }, {}, 1.4f);
static test::ViewShot shotModule ("cards_module", test::designState, [] (StAgProcessor& p)
{
    auto v = std::make_unique<StripView> (p);
    v->setSize (680, 148);
    return v;
}, 260);
static test::ViewShot shotModuleMicd ("cards_module_micd", [] (StAgProcessor& p) { test::designState (p); set (p, ids::source, 1.0f); set (p, ids::compOn, 0.0f); }, [] (StAgProcessor& p)
{
    auto v = std::make_unique<StripView> (p);
    v->setSize (300, 116);
    return v;
}, 200);
/** The strip with a note in the tuner, as in the design (the test guitar plays chords, which a tuner doesn't read). */
static test::ViewShot shotTuner ("cards_tuner", test::designState, [] (StAgProcessor& p)
{
    struct Holder : juce::Component
    {
        explicit Holder (StAgProcessor& q) : view (q), strip (q, view) { addAndMakeVisible (strip); setSize (StAgEditor::designWidth, TopStrip::height); strip.setBounds (getLocalBounds()); }
        ViewState view;
        TopStrip strip;
    };
    auto h = std::make_unique<Holder> (p);
    for (int i = 0; i < 30; ++i) h->strip.tick (1.0 / 60.0);
    for (int i = 0; i < 60; ++i) h->strip.tuner.show ({ 40, 4.0f }, 1.0 / 60.0);
    return h;
}, 10);
