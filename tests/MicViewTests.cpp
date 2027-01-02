#include "Harness.h"
#include <st_shell/testing/st_gestures.h>
#include <st_shell/testing/st_window.h>
#include <ui/MicArt.h>

using namespace stag;

namespace
{
    /** All eight drawings at three sizes, with a curve each. */
    struct MicSheet : juce::Component
    {
        MicSheet() { setSize (760, 330); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (st::Theme::get().bg0);
            for (int m = 0; m < (int) MicModel::count; ++m)
            {
                const float x = 20.0f + 92.0f * (float) m;
                const float heights[] = { 20.0f, 29.2f, 55.0f };
                float y = 20.0f;
                for (float h : heights)
                {
                    paintMic (g, (MicModel) m, { x, y, 40.0f, h }, style::controlColour().interpolatedWith (juce::Colours::white, 0.1f));
                    paintMic (g, (MicModel) m, { x + 44.0f, y, 40.0f, h }, st::Theme::get().silkMark);
                    y += h + 20.0f;
                }
                const juce::Rectangle<float> well (x, y, 84.0f, 62.0f);
                style::paintWell (g, well, 8.0f);
                paintMicCurve (g, well.reduced (6.0f), style::liveColour(), [m] (float hz)
                {
                    const float low = juce::Decibels::gainToDecibels (1.0f / (1.0f + std::pow ((28.0f + 8.0f * (float) m) / hz, 4.0f)));
                    const float o = std::log2 (hz / 6000.0f);
                    return low + (2.0f + 0.4f * (float) m) * std::exp (-o * o) - (hz > 9000.0f ? 2.0f * std::log2 (hz / 9000.0f) * (float) (m % 3) : 0.0f);
                }, 10.6f);
            }
        }
    };
    test::ViewShot sheet ("mic_sheet", {}, [] (StAgProcessor&) -> std::unique_ptr<juce::Component> { return std::make_unique<MicSheet>(); }, 3);
}

//==============================================================================
namespace
{
    void micState (StAgProcessor& p)
    {
        test::designState (p);
        p.uiState.setProperty ("view", 1, nullptr);
        p.uiState.setProperty ("mic", 0, nullptr);
    }
    test::Shot e1 ("mic_1E", micState);
    test::Shot f1 ("mic_1F", [] (StAgProcessor& p) { micState (p); p.uiState.setProperty ("mic", 1, nullptr); });
}
namespace
{
    void guitarShot (StAgProcessor& p, int shape, int strings) { micState (p); test::set (p, ids::shape, (float) shape); test::set (p, ids::strings, (float) strings); }
    test::Shot g1 ("mic_guitar_concert",   [] (StAgProcessor& p) { guitarShot (p, 1, 0); });
    test::Shot g2 ("mic_guitar_jumbo",     [] (StAgProcessor& p) { guitarShot (p, 2, 0); });
    test::Shot g3 ("mic_guitar_parlor",    [] (StAgProcessor& p) { guitarShot (p, 3, 0); });
    test::Shot g4 ("mic_guitar_classical_nylon", [] (StAgProcessor& p) { guitarShot (p, 4, 1); });
    test::Shot g5 ("mic_guitar_dreadnought_12",  [] (StAgProcessor& p) { guitarShot (p, 0, 2); });
    test::Shot g6 ("mic_guitar_dreadnought_nylon", [] (StAgProcessor& p) { guitarShot (p, 0, 1); });

    void put (StAgProcessor& p, int mic, float x, float y, float dist) { test::set (p, ids::mic (mic, "x"), x); test::set (p, ids::mic (mic, "y"), y); test::set (p, ids::mic (mic, "dist"), dist); }
    test::Shot x1 ("mic_far_corners", [] (StAgProcessor& p) { micState (p); put (p, 0, 1.75f, -0.62f, 100); put (p, 1, -0.15f, -0.62f, 5); });
    test::Shot x2 ("mic_same_spot",   [] (StAgProcessor& p) { micState (p); put (p, 0, 0.665f, 0.0f, 12); put (p, 1, 0.665f, 0.0f, 100); });
    test::Shot x3 ("mic_swapped_places", [] (StAgProcessor& p) { micState (p); p.uiState.setProperty ("mic", 1, nullptr); put (p, 0, 0.3f, -0.2f, 30); put (p, 1, 1.66f, 0.1f, 60); test::set (p, ids::mic (0, "model"), 6); });
    test::Shot o1 ("mic_one_off",     [] (StAgProcessor& p) { micState (p); test::set (p, ids::mic (1, "on"), 0); });
    test::Shot o2 ("mic_all_off",     [] (StAgProcessor& p) { micState (p); test::set (p, ids::micsOn, 0); });
}

//==============================================================================
namespace
{
    /** A window with the mic view open; frames are made by hand. */
    struct Window
    {
        StAgProcessor p;
        std::unique_ptr<juce::AudioProcessorEditor> editor;
        Window()
        {
            p.setPlayConfigDetails (2, 2, 48000.0, 512);
            p.prepareToPlay (48000.0, 512);
            micState (p);
            p.applyPendingChanges();
            editor.reset (p.createEditor());
            e().driveFramesManually();
            editor->setSize (StAgEditor::designWidth, StAgEditor::designHeight);
            frames (2);
            flush();
            p.undoManager.clearUndoHistory();
        }
        StAgEditor& e() { return dynamic_cast<StAgEditor&> (*editor); }
        MicView& view() { return e().getMics(); }
        MicStage& stage() { return view().getStage(); }
        void frames (int n = 60) { for (int i = 0; i < n; ++i) e().stepFrame (1.0 / 60.0); }
        /** Moves changed parameters into the state (and so into the undo history), which a timer does otherwise. */
        void flush() { p.apvts.copyState(); }
        bool undo() { flush(); const bool ok = p.undoManager.undo(); frames(); return ok; }
        float get (const juce::String& id) { return raw (p, id); }
        float mic (int m, const char* s) { return get (ids::mic (m, s)); }

        juce::MouseEvent mouse (juce::Component& c, juce::Point<float> at, juce::Point<float> down, int mods = 0)
        {
            const auto now = juce::Time::getCurrentTime();
            return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | mods), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, down, now, 1, at != down };
        }
        void drag (int m, juce::Point<float> by, int mods = 0, int steps = 8)
        {
            auto& s = stage();
            const auto from = s.handleOf (m);
            s.mouseDown (mouse (s, from, from, mods));
            for (int i = 1; i <= steps; ++i) { s.mouseDrag (mouse (s, from + by * ((float) i / (float) steps), from, mods)); frames (1); if (i == steps / 2) flush(); }
            s.mouseUp (mouse (s, from + by, from, mods));
            flush();
            frames();
        }
        void click (juce::Component& c, juce::Point<float> at, int mods = 0) { c.mouseDown (mouse (c, at, at, mods)); c.mouseUp (mouse (c, at, at, mods)); flush(); frames(); }
    };
    bool near (float a, float b, float by = 0.003f) { return std::abs (a - b) <= by; }
    using Keys = juce::ModifierKeys;
}

static test::Suite dragging ("mic view: dragging a mic", []
{
    Window w;
    const float x0 = w.mic (0, "x"), y0 = w.mic (0, "y"), d0 = w.mic (0, "dist"), bx = w.mic (1, "x");
    const auto h = w.stage().handleOf (0);
    test::check (near (h.x, GuitarPicture::left + GuitarPicture::unit * x0, 0.5f) && near (h.y, GuitarPicture::middle + GuitarPicture::unit * y0, 0.5f), "the handle stands where the parameters say");

    w.drag (0, { 46.2f, -23.1f });
    test::check (near (w.mic (0, "x"), x0 + 0.1f) && near (w.mic (0, "y"), y0 - 0.05f), "a drag moves x and y: " + juce::String (w.mic (0, "x")) + ", " + juce::String (w.mic (0, "y")));
    test::check (near (w.mic (0, "dist"), d0) && near (w.mic (1, "x"), bx), "nothing else moves");
    test::check (w.p.undoManager.getUndoDescriptions().size() == 1, "one step to undo: " + w.p.undoManager.getUndoDescriptions().joinIntoString (" | "));
    test::check (w.undo() && near (w.mic (0, "x"), x0) && near (w.mic (0, "y"), y0), "one undo brings it back");
    test::check (w.stage().handleOf (0).getDistanceFrom (h) < 1.0f, "and the handle with it");

    w.drag (0, { 46.2f, 0.0f }, Keys::shiftModifier);
    test::check (near (w.mic (0, "x"), x0 + 0.1f * st::feel::fine), "Shift is fine");
    w.undo();

    // the body mic goes to the neck and the strings mic to the bridge
    w.drag (1, { 500.0f, -160.0f });
    test::check (w.p.uiState["mic"].equals (1), "a drag chooses the mic");
    test::check (w.mic (1, "x") > 1.2f && w.mic (1, "y") < -0.1f, "the body mic on the neck");
    test::check (w.stage().placeText (1).contains ("fret"), "its place: " + w.stage().placeText (1));

    // far outside: it stays in the picture, and comes back with the mouse
    for (auto by : { juce::Point<float> (3000.0f, 0.0f), { -3000.0f, 0.0f }, { 0.0f, 3000.0f }, { 0.0f, -3000.0f }, { -3000.0f, -3000.0f }, { 3000.0f, 3000.0f } })
    {
        w.drag (0, by);
        const auto at = w.stage().handleOf (0);
        const float x = w.mic (0, "x"), y = w.mic (0, "y");
        test::check (x >= limits::micXMin && x <= limits::micXMax && y >= limits::micYMin && y <= limits::micYMax, "limits of the parameters");
        test::check (at.x > 28.0f && at.x < MicStage::freeWidth - 28.0f && at.y > 28.0f && at.y < (float) MicStage::height - 28.0f, "the handle stays in the picture: " + at.toString());
        test::check (at.getDistanceFrom (GuitarPicture::toView ({ x, y })) < 1.0f, "and the parameters stay with it");
    }
});

static test::Suite gone ("mic view: closed in the middle of a drag", []
{
    struct Open : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++now; }
        void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { --now; }
        int now = 0;
    };
    for (int mods : { 0, (int) Keys::altModifier })
    {
        Window w;
        Open open;
        w.p.addListener (&open);
        auto& s = w.stage();
        const auto h = s.handleOf (0);
        s.mouseDown (w.mouse (s, h, h, mods));
        for (float y : { 10.0f, 20.0f }) s.mouseDrag (w.mouse (s, h.translated (0.0f, -y), h, mods));
        const bool held = open.now > 0;
        w.editor.reset();
        test::check (held && open.now == 0, "the host hears the end of the gesture" + juce::String (mods != 0 ? " (distance)" : "") + ": " + juce::String (open.now) + " stay open");
        w.p.removeListener (&open);
    }
});

/** As it comes from the system, with the resting mouse reported once more after every event: the label beside a mic grows, shrinks and changes sides. */
static test::Suite resting ("mic view: the wheel under a resting mouse", []
{
    Window w;
    auto& s = w.stage();
    st::testing::Window window (w.editor->getWidth(), w.editor->getHeight());
    window.addAndMakeVisible (*w.editor);
    w.frames();
    auto turn = [&] (juce::Point<float> at, int notches, float up, int mods = 0) { st::testing::turnWheel (s, at, notches, [&] { st::pumpMessages (0.005); w.frames (1); }, mods, up); };
    auto& d0 = w.p.param (ids::mic (0, "dist"));
    auto& d1 = w.p.param (ids::mic (1, "dist"));
    for (int mods : { 0, (int) Keys::shiftModifier })
        for (int part = 0; part < 3; ++part)
        {
            d0.setValueNotifyingHost (0.9f);
            w.frames();
            const auto label = s.labelOf (0);
            const auto at = part == 0 ? s.handleOf (0) : part == 1 ? label.getBottomLeft().translated (3.0f, -4.0f) : label.getBottomRight().translated (-3.0f, -4.0f);
            const float other = d1.getValue(), by = 60.0f * st::feel::wheelStep * (mods != 0 ? st::feel::wheelFine : 1.0f);
            turn (at, 60, -0.25f, mods);
            test::check (near (d0.getValue(), 0.9f - by, 0.004f) && near (d1.getValue(), other, 0.0001f), "60 notches over " + juce::String (part == 0 ? "the mic" : "an end of its label") + (mods != 0 ? " with Shift" : "") + ": " + juce::String (0.9f - d0.getValue()) + " of " + juce::String (by));
        }
    const float was = d0.getValue(), other = d1.getValue();
    turn (s.handleOf (1), 1, -0.25f);
    test::check (near (d0.getValue(), was, 0.0001f) && d1.getValue() < other, "over the other mic, at once: that one");
    window.removeChildComponent (w.editor.get());
});

static test::Suite distances ("mic view: distance, reset, menu", []
{
    Window w;
    auto& s = w.stage();
    const float x0 = w.mic (0, "x"), d0 = w.mic (0, "dist");
    w.drag (0, { 0.0f, -34.0f }, Keys::altModifier);
    test::check (w.mic (0, "dist") > d0 + 4.0f && near (w.mic (0, "x"), x0), "Alt-drag up: further away, same place: " + juce::String (w.mic (0, "dist")));
    test::check (w.p.undoManager.getUndoDescriptions().size() == 1, "one step");
    test::check (w.undo() && near (w.mic (0, "dist"), d0, 0.1f), "undo");

    juce::MouseWheelDetails wheel;
    wheel.deltaX = 0.0f; wheel.deltaY = 0.25f; wheel.isReversed = false; wheel.isSmooth = true; wheel.isInertial = false;
    const auto h = s.handleOf (0);
    for (int i = 0; i < 4; ++i) { s.mouseWheelMove (w.mouse (s, h, h), wheel); w.flush(); }
    test::check (w.mic (0, "dist") > d0 + 5.0f, "the wheel moves it away: " + juce::String (w.mic (0, "dist")));
    test::check (w.undo() && near (w.mic (0, "dist"), d0, 0.1f), "one undo for one turn of the wheel");
    const float far = w.mic (0, "dist");
    s.mouseWheelMove (w.mouse (s, { 700.0f, 340.0f }, { 700.0f, 340.0f }), wheel);
    test::check (near (w.mic (0, "dist"), far), "the wheel does nothing beside the mics");

    w.drag (0, { 60.0f, 40.0f });
    w.drag (0, { 0.0f, 50.0f }, Keys::altModifier);
    w.click (s, s.handleOf (0), Keys::commandModifier);
    test::check (near (w.mic (0, "x"), x0) && near (w.mic (0, "dist"), d0, 0.1f), "Cmd-click puts it back");
    w.drag (0, { 60.0f, 40.0f });
    w.click (s, s.handleOf (0), Keys::altModifier);
    test::check (near (w.mic (0, "x"), x0), "and so does Alt-click");

    const auto line = s.distanceTextOf (0).getCentre();
    s.mouseDoubleClick (w.mouse (s, line, line));
    auto* field = st::testing::openField (s);
    test::check (field != nullptr, "double-click on the distance opens a field");
    if (field != nullptr)
    {
        test::check (w.stage().labelOf (0).expanded (6.0f).contains (field->getBounds().toFloat()), "the field lies in the label");
        field->setText ("55 cm", false);
        field->onReturnKey();
        test::check (near (w.mic (0, "dist"), 55.0f, 0.1f), "the typed distance: " + juce::String (w.mic (0, "dist")));
    }

    const auto menu = s.menuFor (1);
    juce::StringArray items;
    for (juce::PopupMenu::MenuItemIterator i (menu); i.next();) items.add (i.getItem().text);
    for (auto* wanted : { "On", "Microphone", "Reset place", "Swap the two microphones" }) test::check (items.contains (wanted), juce::String ("the menu has ") + wanted);
    const float a = w.mic (0, "model"), b = w.mic (1, "model");
    s.swapModels();
    test::check (near (w.mic (0, "model"), b) && near (w.mic (1, "model"), a), "the two swapped");
    test::check (w.undo() && near (w.mic (0, "model"), a) && near (w.mic (1, "model"), b), "in one step");
});

static test::Suite cards ("mic view: cards, tabs, back", []
{
    Window w;
    auto& v = w.view();
    auto click = [&w] (juce::Component& c) { w.click (c, c.getLocalBounds().toFloat().getCentre()); };
    click (v.getCards().card (MicModel::large414));
    test::check (choice (w.p, ids::mic (0, "model")) == (int) MicModel::large414 && choice (w.p, ids::mic (1, "model")) == (int) MicModel::ribbon121, "a card sets the chosen mic only");
    test::check (w.p.undoManager.getUndoDescriptions().size() == 1, "one step");
    click (v.getCards().card (MicModel::large414));
    test::check (w.p.undoManager.getUndoDescriptions().size() == 1, "the same card again changes nothing");

    // the mouse really gets to the cards: whatever the window finds at their middle is the card itself
    for (int i = 0; i < (int) MicModel::count; ++i)
    {
        auto& card = v.getCards().card ((MicModel) i);
        auto& content = w.e().getContent();              // the editor itself is not on a screen here, so it would find nothing
        test::check (content.getComponentAt (content.getLocalPoint (&card, card.getLocalBounds().toFloat().getCentre())) == &card, juce::String ("a click in the window reaches the card ") + micName ((MicModel) i));
    }
    const auto gap = (v.getCards().card (MicModel::small84).getBounds().getCentre() + v.getCards().card (MicModel::small451).getBounds().getCentre()) / 2;
    test::check (v.getCards().getComponentAt (gap) == nullptr, "the gaps between the cards belong to nobody");

    auto& tabs = v.getPanel().tabs();
    w.click (tabs, { (float) tabs.getWidth() * 0.8f, 10.0f });
    test::check (w.p.uiState["mic"].equals (1), "the tab Body");
    click (v.getCards().card (MicModel::small81));
    test::check (choice (w.p, ids::mic (1, "model")) == (int) MicModel::small81 && choice (w.p, ids::mic (0, "model")) == (int) MicModel::large414, "now a card sets the body mic");
    w.click (tabs, { (float) tabs.getWidth() * 0.2f, 10.0f });
    test::check (w.p.uiState["mic"].equals (0), "the tab Strings");
    w.click (w.stage(), w.stage().handleOf (1));
    test::check (w.p.uiState["mic"].equals (1), "a click on a mic chooses it");
    test::check (w.p.undoManager.getUndoDescriptions().size() == 2, "choosing is nothing to undo");

    // off: everything can still be set, and nothing switches them on by itself
    test::set (w.p, ids::micsOn, 0.0f);
    w.frames();
    test::check (v.getOffer().isVisible(), "the offer to switch them on");
    w.drag (1, { 60.0f, 0.0f });
    click (v.getCards().card (MicModel::tube67));
    test::check (! isOn (w.p, ids::micsOn), "moving and choosing doesn't switch them on");
    const auto line = v.getOffer().getBounds().toFloat();
    for (int m = 0; m < numMics; ++m)
        test::check (! w.stage().labelOf (m).intersects (line) && ! juce::Rectangle<float> (43.0f, 43.0f).withCentre (w.stage().handleOf (m)).intersects (line), "the offer is free");
    w.click (v.getOffer(), { (float) v.getOffer().getWidth() - 30.0f, 12.0f });
    test::check (isOn (w.p, ids::micsOn) && ! v.getOffer().isVisible(), "a click switches them on");

    click (v.getBackButton());
    test::check (w.e().getView().showsEffects(), "back to the effects");
    test::check (! v.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey), nullptr), "Escape belongs to others then");
    w.e().getView().showEffects (false);
    w.frames();
    test::check (v.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey), nullptr) && w.e().getView().showsEffects(), "Escape goes back too");
});

static test::Suite panel ("mic view: panel", []
{
    Window w;
    auto report = [] (bool ok, const juce::String& what) { test::check (ok, what); };
    for (int m = 0; m < numMics; ++m)
    {
        w.e().getView().setMic (m);
        w.frames();
        for (auto* s : { "dist", "angle", "level", "pan" })
        {
            auto& slider = w.view().getPanel().slider (m, s);
            test::check (slider.isShowing() || slider.isVisible(), "shown");
            st::testing::checkGesturesAt (slider, slider.getLocalBounds().toFloat().withTrimmedTop (16.0f).getCentre(), w.p.param (ids::mic (m, s)), report);
        }
    }
    auto& blend = w.view().getPanel().blendSlider();
    st::testing::checkGesturesAt (blend, blend.getLocalBounds().toFloat().getCentre(), w.p.param (ids::micsBlend), report);
    test::check (w.view().getPanel().offsetText().endsWith (" ms"), "the time Align phase takes out: " + w.view().getPanel().offsetText());

    // everything that takes the mouse says what it is
    std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
    {
        for (auto* child : c.getChildren()) if (child->isVisible()) visit (*child);
        bool self = false, children = false;
        c.getInterceptsMouseClicks (self, children);
        if (! self || c.getNumChildComponents() > 0 || &c == &w.stage()) return;
        auto* tip = dynamic_cast<juce::TooltipClient*> (&c);
        test::check (tip != nullptr && tip->getTooltip().isNotEmpty(), "no tooltip at " + w.view().getLocalArea (&c, c.getLocalBounds()).toString());
    };
    visit (w.view().getPanel());
    visit (w.view().getBackButton());
    visit (w.view().getOffer());
    for (int i = 0; i < (int) MicModel::count; ++i) visit (w.view().getCards().card ((MicModel) i));
});

static test::Suite labels ("mic view: nothing collides", []
{
    StAgProcessor p;
    micState (p);
    ViewState view (p);
    MicView mics (p, view);
    mics.setBounds (0, 0, StAgEditor::designWidth, StAgEditor::bodyBottom - StAgEditor::bodyTop);
    auto& s = mics.getStage();
    const juce::Rectangle<float> room (0.0f, 0.0f, MicStage::freeWidth - 2.0f, (float) MicStage::height);
    auto box = [&s] (int m) { return juce::Rectangle<float> (2.0f * MicStage::radius, 2.0f * MicStage::radius).withCentre (s.handleOf (m)); };
    int bad = 0, tried = 0;
    juce::String first;
    auto look = [&]
    {
        mics.tick (1.0 / 60.0);
        ++tried;
        juce::String what;
        const auto back = mics.getBackButton().getBounds().toFloat();
        for (int m = 0; m < numMics; ++m)
        {
            if (! room.contains (s.labelOf (m))) what << "label outside, ";
            if (! room.contains (box (m))) what << "handle outside, ";
            if (s.labelOf (m).intersects (back) || box (m).intersects (back)) what << "over the button, ";
            if (s.labelOf (m).intersects (box (m)) || s.labelOf (m).intersects (box (1 - m))) what << "label over a handle, ";
            if (mics.getOffer().isVisible() && (s.labelOf (m).intersects (mics.getOffer().getBounds().toFloat()) || box (m).intersects (mics.getOffer().getBounds().toFloat()))) what << "over the offer, ";
        }
        if (s.labelOf (0).intersects (s.labelOf (1))) what << "the two labels, ";
        if (s.handleOf (0).getDistanceFrom (s.handleOf (1)) < 2.0f * MicStage::radius) what << "the two handles, ";
        if (what.isEmpty()) return;
        if (bad++ == 0) first = what + "strings " + s.handleOf (0).toString() + " body " + s.handleOf (1).toString();
    };
    for (int on = 1; on >= 0; --on)
    {
        test::set (p, ids::micsOn, (float) on);
        for (float ax = limits::micXMin; ax <= limits::micXMax + 0.001f; ax += 0.19f)
            for (float ay = limits::micYMin; ay <= limits::micYMax + 0.001f; ay += 0.155f)
            {
                put (p, 0, ax, ay, 100.0f);
                for (float bx = limits::micXMin; bx <= limits::micXMax + 0.001f; bx += 0.3166f)
                    for (float by = -0.36f; by <= 0.361f; by += 0.18f) { put (p, 1, bx, by, 100.0f); look(); }
                for (float d : { 0.0f, 0.04f, -0.07f }) { put (p, 1, ax + d, ay, 24.0f); look(); view.setMic (1 - view.mic()); look(); }
            }
    }
    test::check (bad == 0, juce::String (bad) + " of " + juce::String (tried) + " places collide, first: " + first);
});

static test::Suite bodies ("mic view: the five guitars", []
{
    for (int s = 0; s < (int) GuitarShape::count; ++s)
    {
        const auto shape = (GuitarShape) s;
        float most = 0.0f, bend = 0.0f, waist = 1.0f;
        for (int i = 1; i < 400; ++i)
        {
            const float x = (float) i / 400.0f, w = guitar::halfWidth (shape, x);
            most = juce::jmax (most, w);
            if (x > 0.45f && x < 0.8f) waist = juce::jmin (waist, w);
            if (x > 0.1f && x < 0.9f) bend = juce::jmax (bend, std::abs (guitar::halfWidth (shape, x + 0.005f) - 2.0f * w + guitar::halfWidth (shape, x - 0.005f)));
        }
        const juce::String name = guitarShapeNames[s];
        test::check (most * GuitarPicture::unit < GuitarPicture::middle - 4.0f, name + " fits into the picture: " + juce::String (most));
        test::check (waist < most * 0.78f && waist < guitar::halfWidth (shape, 0.84f), name + " has a waist");
        test::check (bend < 3.5e-4f, name + " has no corners: " + juce::String (bend, 6));
        test::check (guitar::halfWidth (shape, 0.0f) == 0.0f && guitar::outline (shape).size() == 129, name + ": a closed outline");
    }
});

static test::Suite speed ("mic view: frame time", []
{
    Window w;
    test::runGuitar (w.p, 120);
    juce::Image image (juce::Image::ARGB, StAgEditor::designWidth * 2, StAgEditor::designHeight * 2, true);
    auto frame = [&] (juce::Component& c) { juce::Graphics g (image); g.addTransform (juce::AffineTransform::scale (2.0f)); c.paintEntireComponent (g, true); };
    auto measure = [&] (juce::Component& c, int n, const std::function<void (int)>& before)
    {
        double ms = 0.0;
        for (int i = 0; i < n; ++i)
        {
            test::runGuitar (w.p, 2);
            if (before) before (i);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            w.frames (1);
            frame (c);
            ms += juce::Time::getMillisecondCounterHiRes() - t0;
        }
        return ms / n;
    };
    measure (*w.editor, 5, {});
    const double playing = measure (*w.editor, 60, {});
    const double alone = measure (w.view(), 60, {});
    const double moving = measure (*w.editor, 60, [&w] (int i) { put (w.p, 0, 1.1f - 0.01f * (float) i, -0.12f, 24.0f); });
    std::cout << "  whole window at 2x: " << juce::String (playing, 2) << " ms with the strings moving (the mic view alone " << juce::String (alone, 2)
              << "), " << juce::String (moving, 2) << " ms while a mic is dragged" << std::endl;
    test::check (playing < 10.0 * st::paintTimeSlack(), "a frame with the strings moving: " + juce::String (playing, 2) + " ms");
    test::check (moving < 14.0 * st::paintTimeSlack(), "a frame while dragging: " + juce::String (moving, 2) + " ms");
});
