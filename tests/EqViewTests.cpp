#include "Harness.h"
#include <ui/EqTile.h>
#include <st_shell/testing/st_gestures.h>
#include <st_shell/testing/st_window.h>

using namespace stag;
using test::check;

namespace
{
StAgProcessor& procOf (StAgEditor& e) { return dynamic_cast<StAgProcessor&> (*e.getAudioProcessor()); }

/** The design without its analysis. */
void notAnalyzed (StAgProcessor& p)
{
    test::designState (p);
    p.clearAnalysis();
    p.uiState.setProperty ("eqTab", 0, nullptr);
}

void otherCard (StAgProcessor& p, ModuleId m)
{
    test::designState (p);
    p.uiState.setProperty ("card", (int) m, nullptr);
}

void eightBands (StAgProcessor& p)
{
    test::designState (p);
    struct B { Shape shape; float hz, gain, q; Placement place; };
    const B more[] = { { Shape::notch, 620.0f, 0.0f, 4.0f, Placement::stereo }, { Shape::bell, 5400.0f, -4.5f, 2.5f, Placement::side }, { Shape::highCut, 15000.0f, 0.0f, 0.71f, Placement::stereo } };
    for (int i = 0; i < 3; ++i)
    {
        test::setBand (p, 5 + i, "shape", (float) more[i].shape);  test::setBand (p, 5 + i, "freq", more[i].hz);
        test::setBand (p, 5 + i, "gain", more[i].gain);            test::setBand (p, 5 + i, "q", more[i].q);
        test::setBand (p, 5 + i, "place", (float) more[i].place);
    }
    p.uiState.setProperty ("eqBand", 6, nullptr);
}

//==============================================================================
test::Shot manual    ("eq_1A_manual", [] (StAgProcessor& p) { test::designState (p); test::setBand (p, 3, "dyn_spectral", 1.0f); });
test::Shot analyze   ("eq_1B_analyze", notAnalyzed);
test::Shot listening ("eq_1C_listening", notAnalyzed, [] (StAgEditor& e) { procOf (e).startAnalysis(); test::runGuitar (procOf (e), 480); }, 1.0f, 110);
test::Shot profile   ("eq_1D_profile", [] (StAgProcessor& p) { test::designState (p); p.uiState.setProperty ("eqTab", 0, nullptr); });
test::Shot noBand    ("eq_2A_no_band", [] (StAgProcessor& p) { test::designState (p); p.uiState.setProperty ("eqBand", -1, nullptr); });
test::Shot cut       ("eq_2B_cut", [] (StAgProcessor& p) { test::designState (p); p.uiState.setProperty ("eqBand", 0, nullptr); });
test::Shot eight     ("eq_2C_eight", eightBands);
test::Shot layersOff ("eq_2D_profile_off", [] (StAgProcessor& p) { test::designState (p); test::set (p, ids::profileOn, 0.0f); test::setBand (p, 4, "on", 0.0f); });
test::Shot silence   ("eq_2E_first_open", [] (StAgProcessor& p) { p.uiState.setProperty ("card", (int) ModuleId::eq, nullptr); });
test::Shot hover     ("eq_4A_hover", test::designState, [] (StAgEditor& e)
{
    auto& d = e.getDisplay();
    const auto at = d.handle (1);
    d.mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &d, &d, juce::Time(), at, juce::Time(), 0, false));
});
test::Shot typing    ("eq_4B_typing", test::designState, [] (StAgEditor& e) { e.getDisplay().typeValue (3); });
test::Shot full      ("eq_4C_all_used", eightBands, [] (StAgEditor& e)
{
    auto& d = e.getDisplay();
    const juce::Point<float> at (d.xForHz (300.0f), d.yForDb (-9.0f));
    for (int clicks : { 1, 2 })
    {
        const juce::MouseEvent m (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &d, &d, juce::Time(), at, juce::Time(), clicks, false);
        d.mouseDown (m);
        d.mouseUp (m);
        if (clicks == 2) d.mouseDoubleClick (m);
    }
}, 1.0f, 30);
/** A band that has just become dynamic, with its threshold in the hand. */
void freshDynamics (StAgProcessor& p)
{
    test::designState (p);
    test::setBand (p, 3, "dyn_range", eqbands::newRangeDb);
    test::setBand (p, 3, "dyn_auto", 0.0f);
}
EqThreshold* thresholdIn (juce::Component& c)
{
    if (auto* t = dynamic_cast<EqThreshold*> (&c)) return t;
    for (auto* k : c.getChildren()) if (auto* t = thresholdIn (*k)) return t;
    return nullptr;
}
void holdThreshold (StAgEditor& e)
{
    if (auto* t = thresholdIn (e))
    {
        const auto down = st::testing::mouseEvent (*t, t->getLocalBounds().toFloat().getCentre());
        t->mouseDown (down);
        t->mouseDrag (down.withNewPosition (down.position.translated (0.0f, 8.0f)));
    }
}
test::Shot range      ("eq_5A_range_small", freshDynamics, holdThreshold);
test::Shot typeThresh ("eq_5C_typing_threshold", freshDynamics, [] (StAgEditor& e) { if (auto* t = thresholdIn (e)) st::testing::doubleClick (*t, t->getLocalBounds().toFloat().getCentre()); });
test::Shot rangeSmall ("eq_5B_range_small_75", freshDynamics, holdThreshold, 0.75f);
test::Shot cardNoise    ("eq_3A_denoise",  [] (StAgProcessor& p) { otherCard (p, ModuleId::deNoise); });
test::Shot cardSqueak   ("eq_3B_squeak",   [] (StAgProcessor& p) { otherCard (p, ModuleId::squeak); });
test::Shot cardBody     ("eq_3C_body",     [] (StAgProcessor& p) { otherCard (p, ModuleId::body); });
test::Shot cardCompress ("eq_3D_compress", [] (StAgProcessor& p) { otherCard (p, ModuleId::compress); }, {}, 1.0f, 240);
test::Shot cardSaturate ("eq_3E_saturate", [] (StAgProcessor& p) { otherCard (p, ModuleId::saturate); });
test::Shot cardWiden    ("eq_3F_widen",    [] (StAgProcessor& p) { otherCard (p, ModuleId::widen); });
test::Shot cardChorus   ("eq_3G_chorus",   [] (StAgProcessor& p) { otherCard (p, ModuleId::chorus); test::set (p, ids::chorusOn, 1.0f); });
test::Shot cardDelay    ("eq_3H_delay",    [] (StAgProcessor& p) { otherCard (p, ModuleId::delay); });
test::Shot cardReverb   ("eq_3I_reverb",   [] (StAgProcessor& p) { otherCard (p, ModuleId::reverb); });
}

//==============================================================================
namespace
{
/** The window, its frames driven by hand. */
struct Window
{
    explicit Window (const std::function<void (StAgProcessor&)>& setup = {}, float scale = 1.0f)
    {
        p.setPlayConfigDetails (2, 2, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        if (setup) setup (p);
        p.applyPendingChanges();
        ed.reset (dynamic_cast<StAgEditor*> (p.createEditor()));
        ed->setSize (juce::roundToInt (1100.0f * scale), juce::roundToInt (700.0f * scale));
        ed->driveFramesManually();
        frames (3);
        p.apvts.copyState();
        p.undoManager.clearUndoHistory();
    }
    ~Window() { ed.reset(); }
    void frames (int n) { for (int i = 0; i < n; ++i) ed->stepFrame (1.0 / 60.0); }
    void settle() { frames (90); }
    void play (int n) { for (int i = 0; i < n; ++i) { test::runGuitar (p, 2); ed->stepFrame (1.0 / 60.0); } }
    void undo() { p.apvts.copyState(); p.undoManager.undo(); frames (2); }
    void redo() { p.apvts.copyState(); p.undoManager.redo(); frames (2); }

    EqDisplay& display() { return ed->getDisplay(); }
    ViewState& view() { return ed->getView(); }
    EqTile& tile()
    {
        EqTile* found = nullptr;
        std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* t = dynamic_cast<EqTile*> (&c)) found = t; for (auto* k : c.getChildren()) if (found == nullptr) look (*k); };
        look (*ed);
        jassert (found != nullptr);
        return *found;
    }
    BandParams band (int b) { return p.readBand (b); }
    bool used (int b) { return isOn (p, ids::band (b, "used")); }

    StAgProcessor p;
    std::unique_ptr<StAgEditor> ed;
};

juce::MouseEvent event (juce::Component& c, juce::Point<float> at, juce::Point<float> down, int mods = 0, int clicks = 1, bool dragged = false)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | mods), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
             &c, &c, now, down, now, clicks, dragged };
}

void click (juce::Component& c, juce::Point<float> at, int mods = 0)
{
    c.mouseDown (event (c, at, at, mods));
    c.mouseUp (event (c, at, at, mods));
}

void doubleClick (juce::Component& c, juce::Point<float> at)
{
    click (c, at);
    const auto e = event (c, at, at, 0, 2);
    c.mouseDown (e);
    c.mouseUp (e);
    c.mouseDoubleClick (e);
}

void drag (juce::Component& c, juce::Point<float> from, juce::Point<float> to, int mods = 0)
{
    c.mouseDown (event (c, from, from, mods));
    for (int k = 1; k <= 10; ++k) c.mouseDrag (event (c, from + (to - from) * ((float) k / 10.0f), from, mods, 1, true));
    c.mouseUp (event (c, to, from, mods, 1, true));
}

bool near (float a, float b, float tolerance) { return std::abs (a - b) <= tolerance; }

template <typename T> T* findChild (juce::Component& root, const std::function<bool (T&)>& wanted)
{
    if (auto* t = dynamic_cast<T*> (&root); t != nullptr && wanted (*t)) return t;
    for (auto* c : root.getChildren()) if (auto* t = findChild<T> (*c, wanted)) return t;
    return nullptr;
}

/** A control of a tile by the start of its tooltip. */
juce::Component* withTooltip (juce::Component& root, const juce::String& start)
{
    if (auto* t = dynamic_cast<juce::TooltipClient*> (&root); t != nullptr && root.isVisible() && t->getTooltip().startsWith (start)) return &root;
    for (auto* c : root.getChildren()) if (auto* found = withTooltip (*c, start)) return found;
    return nullptr;
}

void emptyEq (StAgProcessor& p) { p.uiState.setProperty ("card", (int) ModuleId::eq, nullptr); p.uiState.setProperty ("eqTab", 1, nullptr); }
}

//==============================================================================
static test::Suite adding ("eq view: add, drag, select, delete, split with undo", []
{
    Window w (emptyEq);
    auto& d = w.display();
    const auto empty = juce::Point<float> (d.xForHz (1000.0f), d.yForDb (6.0f));

    doubleClick (d, empty);
    w.settle();
    check (w.used (0) && w.band (0).shape == Shape::bell, "a double-click adds a bell");
    check (near (w.band (0).freq, 1000.0f, 8.0f) && near (w.band (0).gain, 6.0f, 0.3f), "where it was clicked: " + juce::String (w.band (0).freq) + " Hz " + juce::String (w.band (0).gain) + " dB");
    check (w.view().band() == 0 && w.view().openCard() == ModuleId::eq && ! w.view().profileTab(), "the new band is selected, with the EQ card on Manual");
    check (near (d.handle (0).y, d.yForDb (6.0f), 1.0f), "its handle sits on the line");
    w.undo();
    check (! w.used (0), "adding is one undo step");
    w.redo();
    check (w.used (0) && near (w.band (0).gain, 6.0f, 0.3f), "and comes back");

    // dragging
    const auto was = w.band (0);
    const auto h = d.handle (0);
    drag (d, h, h + juce::Point<float> (55.0f, d.yForDb (3.0f) - d.yForDb (0.0f)));
    w.frames (2);
    const float wantedHz = was.freq * std::pow (1000.0f, 55.0f / (float) d.getWidth());
    check (near (w.band (0).freq, wantedHz, wantedHz * 0.01f) && near (w.band (0).gain, was.gain + 3.0f, 0.1f), "a drag moves frequency and gain: " + juce::String (w.band (0).freq) + " Hz " + juce::String (w.band (0).gain) + " dB");
    w.undo();
    check (near (w.band (0).freq, was.freq, 0.5f) && near (w.band (0).gain, was.gain, 0.01f), "one drag is one undo step");
    drag (d, d.handle (0), d.handle (0) + juce::Point<float> (0.0f, d.yForDb (2.0f) - d.yForDb (0.0f)), juce::ModifierKeys::shiftModifier);
    check (near (w.band (0).gain, was.gain + 0.4f, 0.03f), "Shift drags finely: " + juce::String (w.band (0).gain - was.gain));
    w.undo();
    drag (d, d.handle (0), d.handle (0) + juce::Point<float> (60.0f, -14.0f), juce::ModifierKeys::altModifier);
    check (! near (w.band (0).freq, was.freq, 1.0f) && near (w.band (0).gain, was.gain, 0.01f), "Alt holds to the axis it starts on");
    w.undo();

    // clicks
    click (d, d.handle (0), juce::ModifierKeys::altModifier);
    w.frames (2);
    check (! w.band (0).on, "Alt-click switches a band off");
    w.undo();
    check (w.band (0).on, "and is one undo step");
    click (d, d.handle (0), juce::ModifierKeys::commandModifier);
    check (near (w.band (0).gain, 0.0f, 0.001f), "Cmd-click resets the gain");
    w.undo();
    const float q = w.band (0).q;
    for (int i = 0; i < 6; ++i) d.mouseWheelMove (event (d, d.handle (0), d.handle (0)), juce::MouseWheelDetails { 0.0f, 0.2f, false, false, false });
    w.frames (40);
    check (w.band (0).q > q * 1.1f, "the wheel sets Q");
    w.undo();
    check (near (w.band (0).q, q, 0.001f), "one turn of the wheel is one undo step");

    // a drag out of the empty space
    const auto low = juce::Point<float> (d.xForHz (150.0f), d.yForDb (-4.0f));
    drag (d, low, low + juce::Point<float> (0.0f, 20.0f));
    w.frames (2);
    check (w.used (1) && w.view().band() == 1 && w.band (1).gain < -4.5f, "pulling out of the empty space adds a band and moves it: " + juce::String (w.band (1).gain));
    w.undo();
    check (! w.used (1), "adding by dragging is one undo step");

    // selecting: also while another card is open
    w.view().setOpenCard (ModuleId::reverb);
    w.view().setBand (-1);
    w.frames (30);
    click (d, d.handle (0));
    w.frames (2);
    check (w.view().band() == 0 && w.view().openCard() == ModuleId::eq && ! w.view().profileTab(), "a click on a handle selects it and opens the EQ");
    w.frames (30);
    check (w.tile().getManual().getBand() != nullptr && w.tile().getManual().getBand()->index == 0, "the tile shows the band selected in the display");
    w.view().setBand (-1);
    w.frames (2);
    check (w.tile().getManual().getBand() == nullptr, "and lets go with it");
    w.view().setBand (0);
    w.frames (2);

    // shapes by place
    for (auto [hz, shape, name] : { std::tuple { 26.0f, Shape::lowCut, "low cut" }, std::tuple { 60.0f, Shape::lowShelf, "low shelf" }, std::tuple { 14000.0f, Shape::highShelf, "high shelf" } })
    {
        const int had = eqbands::count (w.p);
        doubleClick (d, { d.xForHz (hz), d.yForDb (2.0f) });
        w.frames (2);
        const int b = w.view().band();
        check (eqbands::count (w.p) == had + 1 && b >= 0 && w.band (b).shape == shape, juce::String ("near ") + juce::String (hz) + " Hz: a " + name);
    }

    // delete
    w.view().setBand (0);
    w.frames (2);
    d.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
    w.frames (2);
    check (! w.used (0), "Delete removes the selected band");
    w.undo();
    check (w.used (0) && w.view().band() == 0, "and comes back, selected");

    // split
    const int bandsBefore = eqbands::count (w.p);
    check (eqbands::split (w.p, w.view(), 0, true), "a band splits into mid and side");
    w.frames (2);
    int mids = 0, sides = 0;
    for (int b : eqbands::inOrder (w.p)) { mids += w.band (b).place == Placement::mid ? 1 : 0; sides += w.band (b).place == Placement::side ? 1 : 0; }
    check (eqbands::count (w.p) == bandsBefore + 1 && mids == 1 && sides == 1, "into two bands, one each");
    w.undo();
    check (eqbands::count (w.p) == bandsBefore && w.band (0).place == Placement::stereo, "splitting is one undo step");

    // all eight
    while (eqbands::nextFree (w.p) >= 0) eqbands::add (w.p, w.view(), { Shape::bell, 300.0f + 400.0f * (float) eqbands::count (w.p), 2.0f, 1.0f, 1 });
    w.frames (2);
    doubleClick (d, { d.xForHz (500.0f), d.yForDb (-9.0f) });
    w.frames (2);
    check (eqbands::count (w.p) == 8 && d.getHint().contains ("eight"), "a ninth band isn't added, and it says why");
});

//==============================================================================
/** The field beside a dot shows a rounded value: it counts only when something else was typed. */
static test::Suite untouched ("eq view: a field left as it is, or emptied, changes nothing", []
{
    Window w (emptyEq);
    auto& d = w.display();
    for (auto [suffix, value] : { std::pair ("shape", (float) Shape::bell), { "freq", 1234.5f }, { "gain", 3.217f }, { "q", 1.2345f }, { "dyn_range", -2.346f } }) test::setBand (w.p, 0, suffix, value);
    w.settle();
    w.p.apvts.copyState();
    w.p.undoManager.clearUndoHistory();
    const auto was = w.band (0);
    for (int field = 0; field < 4; ++field)
        for (int how = 0; how < 4; ++how)                // Return, emptied and Return, a click elsewhere, Tab
        {
            d.typeValue (0, field);
            auto* entry = d.getEntry();
            check (entry != nullptr, "a field opens");
            if (entry == nullptr) return;
            if (how == 1) entry->setText ({}, false);
            if (how == 2) click (d, { d.xForHz (60.0f), d.yForDb (9.0f) });
            else if (how == 3) entry->keyPressed (juce::KeyPress (juce::KeyPress::tabKey));
            else entry->onReturnKey();
            w.settle();
            if (auto* next = d.getEntry()) next->onEscapeKey();
            check (w.band (0) == was, "field " + juce::String (field) + ", way " + juce::String (how) + ": nothing changes");
        }
    w.p.apvts.copyState();
    check (w.p.undoManager.getUndoDescriptions().isEmpty(), "and there is nothing to undo");
    doubleClick (d, d.handle (0));
    if (auto* entry = d.getEntry()) { entry->setText ("1230", false); entry->onReturnKey(); }
    check (near (w.band (0).freq, 1230.0f, 0.2f), "a typed value counts: " + juce::String (w.band (0).freq));
    d.typeValue (0, 2);
    if (auto* entry = d.getEntry()) entry->setText ("2", false);
    const auto at = d.handle (0);
    d.mouseWheelMove (event (d, at, at), { 0.0f, 0.25f, false, false, false });
    check (d.getEntry() == nullptr && w.band (0).q > 2.0f && w.band (0).q < 2.2f, "what was typed comes before the wheel: " + juce::String (w.band (0).q));
});

/** Lists go along with the fingers, and what changes the latency leaves the wheel alone. */
static test::Suite lists ("eq view: the wheel over lists", []
{
    for (const bool natural : { false, true })
    {
        const juce::MouseWheelDetails down { 0.0f, -0.3f, natural, true, false };
        Window w (emptyEq);
        PresetBrowser b (w.p);
        const auto size = st::Popover::totalSize (PresetBrowser::panelWidth, PresetBrowser::panelHeight);
        b.setSize (size.x, size.y);
        b.setVisible (true);
        auto* list = b.getComponentAt (size.x - 120, size.y / 2);
        check (list != nullptr, "the browser has a list");
        if (list == nullptr) return;
        list->mouseWheelMove (event (*list, { 60.0f, 10.0f }, { 60.0f, 10.0f }), down);
        click (*list, { 60.0f, 10.0f });
        check (w.p.presets.getCurrentIndex() == b.getShown()[3], "the presets go down with the wheel: " + juce::String (w.p.presets.getCurrentIndex()));
    }

    Window w (emptyEq);
    test::setBand (w.p, 0, "shape", (float) Shape::bell);
    test::setBand (w.p, 0, "dyn_range", -6.0f);
    w.view().setBand (0);
    w.settle();
    auto& shape = w.tile().getManual().getBand()->shape;
    const auto at = shape.getLocalBounds().toFloat().getCentre();
    const auto notch = [&] (float y) { shape.mouseWheelMove (event (shape, at, at), juce::MouseWheelDetails { 0.0f, y, false, false, false }); };
    notch (-0.25f);
    check (w.band (0).shape != Shape::bell, "the wheel goes through the shapes");
    test::setBand (w.p, 0, "shape", (float) Shape::bell);
    test::setBand (w.p, 0, "dyn_spectral", 1.0f);
    w.p.applyPendingChanges();
    const int latency = w.p.getLatencySamples();
    for (int i = 0; i < 12; ++i) notch (i < 6 ? -0.25f : 0.25f);
    w.p.applyPendingChanges();
    check (w.band (0).shape == Shape::bell && w.p.getLatencySamples() == latency && latency > 0, "but not where a shape would end spectral dynamics and change the latency: " + juce::String (latency));
});

//==============================================================================
/** The family's speeds (st::feel), the range a dynamic band begins with, and the click that inverts a gain. */
static test::Suite feel ("eq view: speeds, dynamics, inverting", []
{
    constexpr int shift = juce::ModifierKeys::shiftModifier, command = juce::ModifierKeys::commandModifier, alt = juce::ModifierKeys::altModifier;
    Window w (emptyEq);
    auto& d = w.display();
    eqbands::add (w.p, w.view(), { Shape::bell, 1000.0f, 4.0f, 1.0f, 1 });
    w.settle();
    auto wheel = [] (juce::Component& c, juce::Point<float> at, float x, float y, int mods = 0, bool inertial = false)
    {
        c.mouseWheelMove (event (c, at, at, mods), juce::MouseWheelDetails { x, y, false, inertial, inertial });
    };
    auto middle = [] (juce::Component& c) { return c.getLocalBounds().toFloat().getCentre(); };
    auto fresh = [&] { w.p.apvts.copyState(); w.p.undoManager.clearUndoHistory(); };
    auto steps = [&] { w.p.apvts.copyState(); return w.p.undoManager.getUndoDescriptions().size(); };

    // Shift + Cmd inverts
    fresh();
    click (d, d.handle (0), shift | command);
    check (near (w.band (0).gain, -4.0f, 0.001f) && steps() == 1, "Shift-Cmd-click inverts the gain in one step: " + juce::String (w.band (0).gain));
    w.undo();
    check (near (w.band (0).gain, 4.0f, 0.001f), "and one undo brings it back");
    d.mouseMove (event (d, d.handle (0), d.handle (0)));
    check (d.getTooltip().contains ("inverts"), "the tooltip tells: " + d.getTooltip());

    // the wheel over a dot
    fresh();
    for (int i = 0; i < 10; ++i) wheel (d, d.handle (0), 0.0f, 0.25f, command);
    wheel (d, d.handle (0), 0.0f, 0.3f, command, true);
    check (near (w.band (0).gain, 6.0f, 0.01f) && steps() == 1, "Cmd and ten notches: 2 dB, nothing after the fingers have left, one step: " + juce::String (w.band (0).gain));
    w.undo();
    wheel (d, d.handle (0), 0.25f, 0.0f, command | shift);
    check (near (w.band (0).gain, 4.05f, 0.005f), "with Shift 0.05 dB, also when a Mac turns the wheel sideways");
    w.undo();

    // dynamics begin small
    auto& manual = w.tile().getManual();
    manual.getBand()->dynamics.onClick();
    w.settle();
    check (near (w.band (0).dynRange, -1.0f, 0.001f) && w.band (0).isDynamic(), "a band that becomes dynamic begins with 1 dB: " + juce::String (w.band (0).dynRange));
    const auto marker = d.rangeMarker();
    check (marker.getDistanceFrom (d.handle (0)) > 16.0f && d.bandAt (marker) < 0, "its marker lies clear of the handle: " + juce::String (marker.getDistanceFrom (d.handle (0))) + " px");
    fresh();
    drag (d, marker, marker + juce::Point<float> (0.0f, d.yForDb (-2.0f) - d.yForDb (0.0f)));
    check (near (w.band (0).dynRange, -3.0f, 0.02f) && near (w.band (0).gain, 4.0f, 0.001f) && steps() == 1, "and can be pulled: " + juce::String (w.band (0).dynRange));
    w.undo();
    drag (d, marker, marker + juce::Point<float> (0.0f, d.yForDb (-2.0f) - d.yForDb (0.0f)), shift);
    check (near (w.band (0).dynRange, -1.4f, 0.02f), "Shift is a fifth: " + juce::String (w.band (0).dynRange));
    wheel (d, d.handle (0), 0.0f, 0.25f, alt);
    check (near (w.band (0).dynRange, -1.2f, 0.02f), "Alt and a notch: 0.2 dB of range");
    // whatever moves the range by hand makes the band dynamic, in the same step
    auto& ring = manual.getBand()->gain;
    const juce::Point<float> onRing (middle (ring).x, middle (ring).y - 29.0f);
    for (auto [how, move] : { std::pair<const char*, std::function<void()>> { "a notch over the ring", [&] { wheel (ring, onRing, 0.0f, 0.25f); } }, { "a drag of the ring", [&] { drag (ring, onRing, onRing.translated (0.0f, -40.0f)); } },
                              { "Alt and a notch over the dot", [&] { wheel (d, d.handle (0), 0.0f, 0.25f, alt); } } })
    {
        test::setBand (w.p, 0, "dyn_on", 0.0f);
        w.settle();
        fresh();
        const float was = w.band (0).dynRange;
        move();
        check (w.band (0).isDynamic() && ! near (w.band (0).dynRange, was, 0.1f) && steps() == 1, juce::String (how) + " switches dynamics on, one step: " + juce::String (w.band (0).dynRange));
        w.undo();
        check (! w.band (0).dynOn && near (w.band (0).dynRange, was, 0.001f), "and one undo switches them off again");
    }
    test::setBand (w.p, 0, "dyn_on", 1.0f);
    w.settle();
    manual.getBand()->clear.onClick();
    manual.getBand()->spectral.onClick();
    check (near (w.band (0).dynRange, -1.0f, 0.001f) && w.band (0).isSpectral(), "a spectral one, too");

    // the ring of the gain dial belongs to the shell's knob
    auto& dial = manual.getBand()->gain;
    fresh();
    wheel (dial, { middle (dial).x, middle (dial).y - 29.0f }, 0.0f, 0.25f);
    check (near (w.band (0).dynRange, -0.8f, 0.01f) && near (w.band (0).gain, 4.0f, 0.001f), "a notch over the ring: 0.2 dB of range: " + juce::String (w.band (0).dynRange));
    wheel (dial, middle (dial), 0.0f, 0.25f);
    check (near (w.band (0).gain, 4.2f, 0.01f), "over the face: 0.2 dB of gain");

    // the threshold: slow, from where it found its place by itself
    auto& threshold = manual.getBand()->threshold;
    test::setBand (w.p, 0, "dyn_auto", 0.0f);
    test::setBand (w.p, 0, "dyn_thresh", -30.0f);
    w.settle();
    fresh();
    drag (threshold, middle (threshold), middle (threshold) + juce::Point<float> (0.0f, 50.0f));
    check (near (w.band (0).threshold, -36.25f, 0.02f) && steps() == 1, "the threshold: 640 px for its 80 dB: " + juce::String (w.band (0).threshold));
    w.undo();
    test::setBand (w.p, 0, "dyn_auto", 1.0f);
    w.play (60);
    const float found = w.p.getEngine().eq.thresholdDb (0);
    fresh();
    for (int i = 0; i < 2; ++i) wheel (threshold, middle (threshold), 0.0f, 0.25f);
    w.frames (1);
    check (! w.band (0).dynAuto && near (w.band (0).threshold, juce::jlimit (-80.0f, 0.0f, found) + 0.4f, 0.6f) && steps() == 1,
           "the wheel takes it by hand from " + juce::String (found) + " dB: " + juce::String (w.band (0).threshold));
    check (threshold.valueInHand() == withMinus (juce::String (w.band (0).threshold, 1)), "and its value is told: " + threshold.valueInHand());
    w.undo();
    check (w.band (0).dynAuto, "one undo and it finds its place by itself again");
    w.settle();
    check (threshold.valueInHand().isEmpty(), "the value leaves again");
    fresh();
    for (auto [typed, by] : { std::pair ("-20 dB", true), { "", false }, { "loud", false } })
    {
        test::setBand (w.p, 0, "dyn_auto", 1.0f);
        w.settle();
        fresh();
        doubleClick (threshold, middle (threshold));
        auto* field = st::testing::openField (manual);
        check (field != nullptr && w.band (0).dynAuto, "a double-click opens a field and changes nothing yet");
        if (field == nullptr) continue;
        field->setText (typed, false);
        field->onReturnKey();
        w.frames (2);
        check (by ? ! w.band (0).dynAuto && near (w.band (0).threshold, -20.0f, 0.01f) && steps() == 1 : w.band (0).dynAuto && steps() == 0, "typed \"" + juce::String (typed) + "\": " + juce::String (w.band (0).threshold) + ", " + juce::String (steps()) + " steps");
    }
    test::setBand (w.p, 0, "dyn_auto", 0.0f);
    for (int mods : { command, alt })
    {
        test::setBand (w.p, 0, "dyn_auto", 0.0f);
        w.settle();
        fresh();
        click (threshold, middle (threshold), mods);
        check (w.band (0).dynAuto && steps() == 1, "Cmd- or Alt-click: it finds its own level");
    }
    check (threshold.getTooltip().contains ("double-click types it"), "the tooltip tells: " + threshold.getTooltip());

    // numbers and scale
    auto& hz = manual.getBand()->frequency;
    test::setBand (w.p, 0, "freq", 1000.0f);
    w.frames (2);
    drag (hz, middle (hz), middle (hz) + juce::Point<float> (0.0f, -60.0f));
    check (near (w.band (0).freq, 1414.2f, 6.0f), "the frequency as a number: an octave is 120 px: " + juce::String (w.band (0).freq));
    auto& scale = manual.getBand()->scale;
    test::setBand (w.p, 0, "freq", 1000.0f);
    w.frames (2);
    const juce::Point<float> on (scale.xForHz (1000.0f), 24.0f);
    drag (scale, on, { scale.xForHz (2000.0f), 24.0f });
    check (near (w.band (0).freq, 2000.0f, 12.0f), "on the scale the band stays under the pointer: " + juce::String (w.band (0).freq));
    test::setBand (w.p, 0, "freq", 1000.0f);
    w.frames (2);
    drag (scale, on, { scale.xForHz (2000.0f), 24.0f }, shift);
    check (near (w.band (0).freq, 1148.7f, 6.0f), "with Shift a fifth of the way: " + juce::String (w.band (0).freq));
    const float q = w.band (0).q;
    const juce::Point<float> grip (scale.gripX (1), 8.8f);
    fresh();
    scale.mouseMove (event (scale, grip, grip));
    for (int i = 0; i < 20; ++i) wheel (scale, grip, 0.0f, 0.25f);
    check (w.band (0).q > q * 1.3f && near (w.band (0).freq, 1148.7f, 6.0f) && steps() == 1, "the wheel over a grip stays with Q when the grip moves away: " + juce::String (w.band (0).q));

    // a cut: a notch is a slope, there is no gain to invert
    test::setBand (w.p, 0, "shape", (float) Shape::lowCut);
    test::setBand (w.p, 0, "slope", 1.0f);
    w.settle();
    for (int i = 0; i < 2; ++i) wheel (d, d.handle (0), 0.0f, 0.25f);
    check (w.band (0).slope == 3, "over a cut a notch is the next slope: " + juce::String (w.band (0).slope));
    fresh();
    click (d, d.handle (0), shift | command);
    check (steps() == 0, "nothing to invert at a cut");
});

/** The wheel as it comes from the system. After every event JUCE reports the resting mouse once more, and what the wheel turns
    must survive that. */
static test::Suite resting ("eq view: the wheel under a resting mouse", []
{
    Window w (emptyEq);
    auto& d = w.display();
    eqbands::add (w.p, w.view(), { Shape::bell, 1000.0f, 2.0f, 1.0f, 1 });
    eqbands::add (w.p, w.view(), { Shape::bell, 4000.0f, 0.0f, 1.0f, 1 });
    st::testing::Window window (w.ed->getWidth(), w.ed->getHeight());
    window.addAndMakeVisible (*w.ed);
    w.settle();
    auto turn = [&] (juce::Component& c, juce::Point<float> at, int notches, int mods = 0) { st::testing::turnWheel (c, at, notches, [&] { st::pumpMessages (0.005); w.frames (1); }, mods); };

    // the dot of a band that is not the selected one moves away from under the mouse
    turn (d, d.handle (0), 60, juce::ModifierKeys::commandModifier);
    check (near (w.band (0).gain, 14.0f, 0.02f) && near (w.band (1).gain, 0.0f, 0.001f), "60 notches with Cmd over a dot: 12 dB, all its own: " + juce::String (w.band (0).gain) + ", " + juce::String (w.band (1).gain));
    turn (d, d.handle (1), 1, juce::ModifierKeys::commandModifier);
    check (near (w.band (0).gain, 14.0f, 0.02f) && near (w.band (1).gain, 0.2f, 0.001f), "over the other dot, at once: that one: " + juce::String (w.band (1).gain));

    // the same whatever it turns
    w.view().setBand (1);
    constexpr int shift = juce::ModifierKeys::shiftModifier, command = juce::ModifierKeys::commandModifier, alt = juce::ModifierKeys::altModifier;
    for (auto [shape, mods, suffix, to] : { std::tuple<Shape, int, const char*, float> { Shape::bell, 0, "q", std::pow (300.0f, 0.3f) }, { Shape::bell, command | shift, "gain", 3.0f }, { Shape::bell, alt, "dyn_range", 12.0f },
                                            { Shape::lowCut, shift, "q", std::pow (300.0f, 0.075f) }, { Shape::lowCut, 0, "slope", (float) (slopeNames.size() - 1) } })
    {
        for (auto [s, v] : { std::pair ("shape", (float) shape), { "gain", 0.0f }, { "q", 1.0f }, { "slope", 1.0f }, { "dyn_range", 0.0f } }) test::setBand (w.p, 0, s, v);
        w.settle();
        const auto other = w.band (1);
        turn (d, d.handle (0), 60, mods);
        const float now = raw (w.p, ids::band (0, suffix));
        check (near (now, to, 0.02f) && near (other.gain, w.band (1).gain, 0.0f) && near (other.q, w.band (1).q, 0.0f) && near (other.dynRange, w.band (1).dynRange, 0.0f),
               "60 notches, " + juce::String (suffix) + ": " + juce::String (now) + " of " + juce::String (to) + ", and none for the chosen band");
    }
    test::setBand (w.p, 0, "shape", (float) Shape::bell);

    // and so does a grip of Q on the scale
    test::setBand (w.p, 1, "freq", 1000.0f);
    w.view().setBand (1);
    w.settle();
    auto& scale = w.tile().getManual().getBand()->scale;
    const float q = w.band (1).q;
    turn (scale, { scale.gripX (1), 8.8f }, 40);
    check (near (w.band (1).freq, 1000.0f, 1.0f) && near (w.band (1).q, q * std::pow (300.0f, 0.2f), 0.05f), "40 notches over a grip: Q alone: " + juce::String (w.band (1).q) + ", " + juce::String (w.band (1).freq) + " Hz");
    turn (scale, { scale.xForHz (1000.0f) + 8.0f, 24.0f }, 4);
    check (w.band (1).freq > 1100.0f, "further away it turns what is there: " + juce::String (w.band (1).freq) + " Hz");
    window.removeChildComponent (w.ed.get());
});

/** The window closes, or the band goes, while the mouse button is down: the host hears the end of every gesture. */
static test::Suite gone ("eq view: closed in the middle of a drag", []
{
    struct Open : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++now; ++begun; }
        void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { --now; }
        int now = 0, begun = 0;
    };
    auto middle = [] (juce::Component& c) { return c.getLocalBounds().toFloat().getCentre(); };
    using Place = std::pair<juce::Component*, juce::Point<float>>;
    const std::pair<const char*, std::function<Place (Window&)>> places[] = {
        { "a dot",          [] (Window& w) { return Place { &w.display(), w.display().handle (0) }; } },
        { "the range",      [] (Window& w) { return Place { &w.display(), w.display().rangeMarker() }; } },
        { "the frequency",  [&] (Window& w) { auto& c = w.tile().getManual().getBand()->frequency; return Place { &c, middle (c) }; } },
        { "the scale",      [] (Window& w) { auto& c = w.tile().getManual().getBand()->scale; return Place { &c, { c.xForHz (1000.0f), 24.0f } }; } },
        { "a grip",         [] (Window& w) { auto& c = w.tile().getManual().getBand()->scale; return Place { &c, { c.gripX (1), 8.8f } }; } },
        { "the gain",       [&] (Window& w) { auto& c = w.tile().getManual().getBand()->gain; return Place { &c, middle (c) }; } },
        { "the threshold",  [&] (Window& w) { auto& c = w.tile().getManual().getBand()->threshold; return Place { &c, middle (c) }; } } };
    for (const auto& [name, place] : places)
        for (bool whole : { true, false })
        {
            Window w (emptyEq);
            eqbands::add (w.p, w.view(), { Shape::bell, 1000.0f, 4.0f, 1.0f, 1 });
            test::setBand (w.p, 0, "dyn_range", -6.0f);
            w.settle();
            Open open;
            w.p.addListener (&open);
            const auto [c, at] = place (w);
            c->mouseDown (event (*c, at, at));
            for (int i = 1; i <= 10; ++i) c->mouseDrag (event (*c, at.translated ((float) i, (float) i), at, 0, 1, true));
            const bool held = open.now > 0;
            if (whole) w.ed.reset();
            else { eqbands::remove (w.p, 0); w.view().setBand (-1); w.frames (5); if (c == &w.display()) c->mouseUp (event (*c, at, at)); }
            check (held && open.now == 0, juce::String (name) + (whole ? ", the window closes: " : ", the band goes: ") + juce::String (open.now) + " of " + juce::String (open.begun) + " gestures stay open");
            w.p.removeListener (&open);
        }
});

/** The marker of the dynamic range can be reached wherever the dot is. */
static test::Suite reach ("eq view: the range of a band at the edge", []
{
    Window w (emptyEq);
    auto& d = w.display();
    w.ed->setVisible (true);
    eqbands::add (w.p, w.view(), { Shape::bell, 700.0f, 0.0f, 1.0f, 1 });
    for (float gain : { -24.0f, -14.0f, 0.0f, 14.0f, 24.0f })
        for (float range : { -6.0f, -1.0f, 1.0f, 6.0f })
        {
            test::setBand (w.p, 0, "gain", gain);
            test::setBand (w.p, 0, "dyn_range", range);
            w.settle();
            const auto at = d.rangeMarker();
            const auto* under = w.ed->getComponentAt (w.ed->getLocalPoint (&d, at).roundToInt());
            check (d.bandAt (at) < 0 && under == &d, "gain " + juce::String (gain) + ", range " + juce::String (range) + ": the marker at " + at.toString() + ", the dot at " + d.handle (0).toString()
                       + (under == &d ? "" : ", under another part"));
        }
});

//==============================================================================
static test::Suite hits ("eq view: hit areas", []
{
    Window w (test::designState);
    w.settle();
    auto& tile = w.tile();
    auto& tabs = tile.getTabs();
    for (auto part : { EqTabs::Part::profileLight, EqTabs::Part::manualLight })
    {
        const auto r = EqTabs::areaOf (part);
        check (r.getWidth() >= 14.0f && r.getHeight() >= 14.0f, "a light is easy to hit: " + r.toString());
        check (EqTabs::partAt (r.getCentre()) == part, "and is found");
    }
    check (tile.hitTest (tabs.getX() + 70, tabs.getY() + 10), "the tabs take the mouse");
    check (! tile.hitTest (20, 31) && ! tile.hitTest (240, 31), "the empty head lets the mouse through (to move the card)");
    for (int x = EqTile::width - 50; x < EqTile::width; x += 7)
        for (int y = 0; y < 36; y += 5)
            if (tile.hitTest (x, y)) { check (false, "the card's switch is free at " + juce::String (x) + ", " + juce::String (y)); break; }
    check (tile.hitTest (100, 100) && tile.hitTest (300, 190), "the body of the tile takes the mouse");

    // nothing overlaps
    auto* band = tile.getManual().getBand();
    check (band != nullptr, "the design shows a band");
    if (band != nullptr)
    {
        juce::Array<juce::Component*> parts;
        for (auto* c : tile.getManual().getChildren()) if (c->isVisible() && c != &band->slope) parts.add (c);
        parts.add (&tabs);
        for (int i = 0; i < parts.size(); ++i)
        {
            const auto r = parts[i]->getBounds();
            check (juce::Rectangle<int> (0, 0, EqTile::width, EqTile::height).contains (r), "inside the tile: " + r.toString());
            if (r.intersects (juce::Rectangle<int> (EqTile::width - 50, 0, 50, 36))) check (false, "clear of the switch: " + r.toString());
            for (int k = i + 1; k < parts.size(); ++k)
                if (r.intersects (parts[k]->getBounds()) && ! (parts[i] == &band->gain || parts[k] == &band->gain)) check (false, "overlap: " + r.toString() + " and " + parts[k]->getBounds().toString());
        }
    }

    // every control explains itself and has the family's gestures
    auto tips = [&] (juce::Component& root, const char* where)
    {
        std::function<void (juce::Component&)> look = [&] (juce::Component& c)
        {
            if (! c.isVisible()) return;
            bool self = false, children = false;
            c.getInterceptsMouseClicks (self, children);
            const bool interactive = self && dynamic_cast<juce::TextEditor*> (&c) == nullptr && &c != &root
                                     && dynamic_cast<EqManualPanel*> (&c) == nullptr && dynamic_cast<EqProfilePanel*> (&c) == nullptr && c.getNumChildComponents() == 0;
            if (interactive)
            {
                auto* t = dynamic_cast<juce::TooltipClient*> (&c);
                if (auto* tabsOf = dynamic_cast<EqTabs*> (&c)) tabsOf->mouseMove (event (c, { 10.0f, 10.0f }, { 10.0f, 10.0f }));
                if (auto* scale = dynamic_cast<EqScale*> (&c)) scale->mouseMove (event (c, { 30.0f, 20.0f }, { 30.0f, 20.0f }));
                check (t != nullptr && t->getTooltip().trim().isNotEmpty(), juce::String (where) + ": a tooltip for " + c.getBounds().toString());
            }
            for (auto* k : c.getChildren()) look (*k);
        };
        look (root);
    };
    tips (tile, "Manual");
    int gestures = st::testing::checkGestures (tile.getManual(), [] (bool ok, const juce::String& what) { check (ok, "gestures: " + what); });
    check (gestures >= 5, "the dials were checked: " + juce::String (gestures));
    w.view().setProfileTab (true);
    w.frames (60);
    tips (tile, "Profile");
    w.view().setProfileTab (false);
    w.frames (60);

    // the handles stay in reach, also deep ones and over the cards
    auto& d = w.display();
    test::setBand (w.p, 2, "gain", -18.0f);
    test::setBand (w.p, 6, "shape", (float) Shape::notch);  test::setBand (w.p, 6, "freq", 700.0f);  test::setBand (w.p, 6, "q", 8.0f);
    w.settle();
    for (int b : eqbands::inOrder (w.p))
    {
        const auto h = d.handle (b);
        check (h.y < 300.0f && d.hitTest ((int) h.x, (int) h.y) && d.bandAt (h) == b, "band " + juce::String (b + 1) + " can be grabbed at " + h.toString());
    }
    check (! d.hitTest (500, 330), "below the free height the display lets the cards have the mouse");
    check (d.bandAt (d.handle (6)) == 6 && near (d.handle (6).y, d.yForDb (d.heardDb (700.0f) + 0.0f), 400.0f), "a notch's handle is reachable");
});

//==============================================================================
static test::Suite lights ("eq view: lights", []
{
    Window w (test::designState);
    w.settle();
    auto& tabs = w.tile().getTabs();
    const auto profileLight = EqTabs::areaOf (EqTabs::Part::profileLight).getCentre(), manualLight = EqTabs::areaOf (EqTabs::Part::manualLight).getCentre();
    click (tabs, profileLight);
    w.frames (2);
    check (! isOn (w.p, ids::profileOn) && ! w.view().profileTab(), "the profile's light switches it off, the tab stays");
    check (near (w.display().profileDb (1000.0f), 0.0f, 0.001f) || w.display().profileDb (100.0f) != 0.0f, "the display eases it out");
    w.undo();
    check (isOn (w.p, ids::profileOn), "one undo step");
    click (tabs, manualLight);
    w.frames (2);
    check (! isOn (w.p, ids::manualOn), "the manual light switches the bands off");
    w.settle();
    check (near (w.display().heardDb (2700.0f), Profile::appliedDb (w.p.getEngine().eq.profile.measured(), true, w.p.readSettings().eq.profile, 2700.0f), 0.05f),
           "then only the profile is heard");
    w.undo();
    click (tabs, EqTabs::areaOf (EqTabs::Part::profile).getCentre());
    w.frames (2);
    check (w.view().profileTab() && isOn (w.p, ids::profileOn) && isOn (w.p, ids::manualOn), "the name shows the tab and switches nothing");
    click (tabs, EqTabs::areaOf (EqTabs::Part::manual).getCentre());
    w.frames (2);
    check (! w.view().profileTab(), "Manual too");

    tabs.mouseMove (event (tabs, profileLight, profileLight));
    check (tabs.getTooltip().contains ("off"), "the light says what a click does: " + tabs.getTooltip());

    // nothing analyzed: the light is a ring and leads to the analysis
    w.p.clearAnalysis();
    w.frames (2);
    tabs.mouseMove (event (tabs, profileLight, profileLight));
    check (tabs.getTooltip().contains ("analyze"), "without an analysis the light says so: " + tabs.getTooltip());
    click (tabs, profileLight);
    w.frames (2);
    check (w.view().profileTab() && isOn (w.p, ids::profileOn), "and leads to the analysis");
});

//==============================================================================
static test::Suite analysis ("eq view: analysis from start to result", []
{
    Window w ([] (StAgProcessor& p) { test::designState (p); p.clearAnalysis(); p.uiState.setProperty ("eqTab", 0, nullptr); });
    w.settle();
    auto& panel = w.tile().getProfile();
    check (panel.getStage() == EqProfilePanel::Stage::before, "not analyzed: the start");
    check (w.display().profileDb (100.0f) == 0.0f, "and no purple layer");

    auto* button = withTooltip (panel, "Starts listening");
    check (button != nullptr, "there is an Analyze button");
    if (button == nullptr) return;
    click (*button, button->getLocalBounds().toFloat().getCentre());
    w.play (2);
    check (w.p.getEngine().eq.profile.isAnalysing() && panel.getStage() == EqProfilePanel::Stage::listening, "Analyze starts listening");

    // cancelled
    auto* cancel = withTooltip (panel, "Stops listening");
    check (cancel != nullptr, "while it listens there is a way out");
    if (cancel == nullptr) return;
    w.play (60);
    click (*cancel, cancel->getLocalBounds().toFloat().getCentre());
    w.frames (30);
    check (! w.p.getEngine().eq.profile.isAnalysing() && panel.getStage() == EqProfilePanel::Stage::before, "x cancels");

    // silence, then playing to the end
    click (*button, button->getLocalBounds().toFloat().getCentre());
    w.frames (2);
    w.play (30);
    check (panel.getAdvice() == "Keep playing", "while playing: keep playing");
    juce::AudioBuffer<float> quiet (2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 300; ++i) { quiet.clear(); w.p.processBlock (quiet, midi); w.frames (1); }
    check (panel.getAdvice() != "Keep playing", "after a few seconds without sound it says so: " + panel.getAdvice());
    int n = 0;
    while (w.p.getEngine().eq.profile.isAnalysing() && ++n < 4000) w.play (1);
    w.p.applyPendingChanges();
    w.frames (60);
    std::cout << "  analyzed after " << juce::String (n * 1024 / 48000.0, 1) << " s of playing" << std::endl;
    check (w.p.getEngine().eq.profile.hasMeasured() && panel.getStage() == EqProfilePanel::Stage::result, "the result after " + juce::String (n / 60.0, 1) + " s of playing");
    check (w.display().profileDb (200.0f) != 0.0f || w.display().profileDb (3000.0f) != 0.0f, "and the purple layer is there");

    // cleared
    auto* clear = withTooltip (panel, "Forgets the analysis");
    check (clear != nullptr, "the result can be cleared");
    if (clear == nullptr) return;
    click (*clear, clear->getLocalBounds().toFloat().getCentre());
    w.frames (60);
    check (! w.p.getEngine().eq.profile.hasMeasured() && panel.getStage() == EqProfilePanel::Stage::before, "x clears it");
});

//==============================================================================
static test::Suite sum ("eq view: the line is the sum of the bands and the profile", []
{
    Window w ([] (StAgProcessor& p) { test::designState (p); test::setBand (p, 3, "dyn_range", 0.0f); test::setBand (p, 5, "shape", (float) Shape::notch); test::setBand (p, 5, "freq", 900.0f); });
    w.settle();
    const auto s = w.p.readSettings();
    const double rate = w.p.getSampleRateOrDefault();
    float worst = 0.0f, at = 0.0f;
    for (float f = 25.0f; f < 19000.0f; f *= 1.07f)
    {
        float wanted = Profile::appliedDb (w.p.getEngine().eq.profile.measured(), true, s.eq.profile, f);
        for (const auto& b : s.eq.bands) if (b.isActive()) wanted += Eq::bandDb (b, s.eq.scale, 0.0f, rate, f);
        if (std::abs (wanted) > 14.0f) continue;                // off the scale
        if (const float e = std::abs (w.display().heardDb (f) - wanted); e > worst) { worst = e; at = f; }
    }
    check (worst < 0.05f, "drawn as heard, worst " + juce::String (worst, 3) + " dB at " + juce::String (at, 0) + " Hz");

    // and with the scale of the bands
    test::set (w.p, ids::manualScale, 50.0f);
    w.settle();
    const auto half = w.p.readSettings();
    float wanted = Profile::appliedDb (w.p.getEngine().eq.profile.measured(), true, half.eq.profile, 2700.0f);
    for (const auto& b : half.eq.bands) if (b.isActive()) wanted += Eq::bandDb (b, half.eq.scale, 0.0f, rate, 2700.0f);
    check (near (w.display().heardDb (2700.0f), wanted, 0.05f), "Scale 50: " + juce::String (w.display().heardDb (2700.0f)) + " instead of " + juce::String (wanted));
});

//==============================================================================
static test::Suite frameTime ("eq view: frame time", []
{
    auto measure = [] (const char* what, const std::function<void (StAgProcessor&)>& setup)
    {
        Window w (setup, 2.0f);
        w.play (120);
        // this thread's own time, the window's picture made once (as the editor's is): other programs on the machine don't count,
        // and a busy run (the machine slowing this thread too) gets up to three tries
        std::vector<double> ms;
        juce::Image frame (juce::Image::ARGB, w.ed->getWidth(), w.ed->getHeight(), true);
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            ms.clear();
            for (int i = 0; i < 120; ++i)
            {
                test::runGuitar (w.p, 2);
                juce::Graphics g (frame);
                const auto t0 = test::threadMs();
                w.ed->stepFrame (1.0 / 60.0);
                w.ed->paintEntireComponent (g, false);
                ms.push_back (test::threadMs() - t0);
            }
            auto sorted = ms;
            std::sort (sorted.begin(), sorted.end());
            if (sorted[sorted.size() / 2] < 7.0)
                break;
        }
        // where the time goes
        auto part = [&w] (juce::Component& c)
        {
            juce::Image image (juce::Image::ARGB, c.getWidth() * 2, c.getHeight() * 2, true);
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::scale (2.0f));
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 20; ++i) { test::runGuitar (w.p, 2); w.ed->stepFrame (1.0 / 60.0); c.paintEntireComponent (g, false); }
            return (juce::Time::getMillisecondCounterHiRes() - t0) / 20.0;
        };
        // what a frame really repaints: the free part of the display, with whatever lies in it
        const auto region = w.display().getBoundsInParent().withHeight (juce::roundToInt (w.display().yForDb (-15.0f)) + 12);
        auto inRegion = [&w, region]
        {
            juce::Image image (juce::Image::ARGB, w.ed->getWidth(), w.ed->getHeight(), true);
            juce::Graphics g (image);
            g.reduceClipRegion (region * 2);
            g.addTransform (juce::AffineTransform::scale (2.0f));
            std::vector<double> t;
            for (int i = 0; i < 30; ++i)
            {
                test::runGuitar (w.p, 2);
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                w.ed->stepFrame (1.0 / 60.0);
                w.ed->paintEntireComponent (g, false);
                t.push_back (juce::Time::getMillisecondCounterHiRes() - t0);
            }
            std::sort (t.begin(), t.end());
            return t[t.size() / 2];
        };
        std::cout << "  display " << juce::String (part (w.display()), 2) << " ms, tile " << juce::String (part (w.tile()), 2) << " ms, a frame as it is repainted "
                  << juce::String (inRegion(), 2) << " ms" << std::endl;
        // other programs may be busy too: the median is what the drawing costs
        std::sort (ms.begin(), ms.end());
        const double median = ms[ms.size() / 2];
        std::cout << "  " << what << ": " << juce::String (median, 2) << " ms median, " << juce::String (ms.front(), 2) << " fastest, " << juce::String (ms[ms.size() * 95 / 100], 2) << " at 95 %" << std::endl;
        check (median < 7.0 * st::paintTimeSlack(), juce::String (what) + ": a frame of the whole window at 2x takes " + juce::String (median, 2) + " ms");
    };
    measure ("EQ, Manual", test::designState);
    measure ("EQ, Profile", [] (StAgProcessor& p) { test::designState (p); p.uiState.setProperty ("eqTab", 0, nullptr); });
    measure ("Compress open", [] (StAgProcessor& p) { otherCard (p, ModuleId::compress); });
});
