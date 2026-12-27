#include "MicCards.h"

namespace stag
{

juce::String MicCards::describe (MicModel m)
{
    switch (m)
    {
        case MicModel::small84:   return "Small diaphragm, natural: even and true, with a little air. Right for nearly everything";
        case MicModel::small451:  return "Small diaphragm, crisp: bright strings and a clear pick, light in the low end";
        case MicModel::small81:   return "Small diaphragm, even: the flattest of the eight, very detailed and neutral";
        case MicModel::large87:   return "Large diaphragm, full: warm low mids and a present top, a finished sound";
        case MicModel::large414:  return "Large diaphragm, open: wide and airy with a shine at the very top";
        case MicModel::tube67:    return "Tube, warm: round and rich, a soft top without any edge";
        case MicModel::ribbon121: return "Ribbon, smooth: big lows and a gentle top. Calms a bright guitar";
        case MicModel::dynamic57:
        case MicModel::count:     break;
    }
    return "Dynamic, punchy: strong mids and bite, little low end. Cuts through a dense mix";
}

//==============================================================================
struct MicCards::Card : public juce::Component, public juce::SettableTooltipClient
{
    static constexpr float width = 127.7f, cardHeight = 118.25f, pitch = 134.58f, firstX = 14.44f, top = 10.1f, radius = 12.4f;
    static constexpr int margin = 13;

    Card (StAgProcessor& p, ViewState& v, MicModel m) : proc (p), view (v), model (m)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip (describe (m));
        setBufferedToImage (true);
        for (int i = 0; i < points; ++i) response[(size_t) i] = VirtualMics::modelDb (model, hzAt (i));
    }

    static constexpr int points = 96;
    static float hzAt (int i) { return 22.0f * std::pow (900.0f, (float) i / (float) (points - 1)); }

    void place()
    {
        const juce::Rectangle<float> wanted (firstX + pitch * (float) (int) model, top, width, cardHeight);
        setBounds (wanted.getSmallestIntegerContainer().expanded (margin));
        box = wanted.translated ((float) -getX(), (float) -getY());
    }
    juce::Rectangle<float> box;

    bool hitTest (int x, int y) override { return box.contains ((float) x, (float) y); }

    void tick (double dt, bool snap)
    {
        bool changed = snap;
        for (int m = 0; m < numMics; ++m)
        {
            auto& u = used[(size_t) m];
            u.setTarget (choice (proc, ids::mic (m, "model")) == (int) model ? 1.0f : 0.0f);
            if (snap) u.snap (u.target);
            changed = u.tick (dt, 14.0f) || changed;
        }
        turn.setTarget (view.mic() == bodyMic ? 1.0f : 0.0f);
        if (snap) turn.snap (turn.target);
        if (turn.tick (dt, 14.0f) && (used[0].current > 0.0f || used[1].current > 0.0f)) changed = true;
        hover.setTarget (isMouseOver() ? (isMouseButtonDown() ? 0.4f : 1.0f) : 0.0f);
        changed = hover.tick (dt, 16.0f) || changed;
        if (changed) repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! box.contains (e.position)) return;
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addSectionHeader (micName (model));
            for (int m = 0; m < numMics; ++m)
                menu.addItem (m == bodyMic ? "Use for the body" : "Use for the strings", true, choice (proc, ids::mic (m, "model")) == (int) model,
                              [safe = juce::Component::SafePointer<Card> (this), m] { if (safe != nullptr) safe->use (m); });
            st::showMenu (menu, this, {}, true);
            return;
        }
        use (view.mic());
    }

    void use (int mic)
    {
        view.setMic (mic);
        if (choice (proc, ids::mic (mic, "model")) == (int) model) return;
        setParams (proc, juce::String (mic == bodyMic ? "Body" : "Strings") + " Mic  " + micName (model), { { ids::mic (mic, "model"), (float) model } });
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = st::Theme::get();
        const auto white = juce::Colours::white;
        const auto warm = style::controlColour(), purple = style::liveColour();
        const float byStrings = used[stringsMic].current, byBody = used[bodyMic].current, body = turn.current;
        const float mine = juce::jmax (byStrings * (1.0f - body), byBody * body), theirs = juce::jmax (byStrings * body, byBody * (1.0f - body)) * (1.0f - mine);
        const auto r = box.translated (0.0f, -2.0f * hover.current);

        style::paintCard (g, r, radius, warm, theirs);
        if (mine > 0.01f)
        {
            g.setGradientFill (juce::ColourGradient (purple.withAlpha (0.13f * mine), 0.0f, r.getY(), purple.withAlpha (0.08f * mine), 0.0f, r.getBottom(), false));
            g.fillRoundedRectangle (r.reduced (0.6f), radius - 0.6f);
            g.setColour (purple.withAlpha (0.68f * mine));
            g.drawRoundedRectangle (r.reduced (0.5f), radius - 0.5f, 1.15f);
        }
        if (hover.current > 0.01f)
        {
            g.setColour (white.withAlpha (0.035f * hover.current));
            g.fillRoundedRectangle (r.reduced (0.6f), radius - 0.6f);
        }

        g.setFont (st::fonts::semibold (12.5f));
        g.setColour (t.text);
        g.drawText (micName (model), juce::Rectangle<float> (r.getX() + 10.3f, r.getY() + 8.1f, 78.0f, 16.0f), juce::Justification::centredLeft, false);
        g.setFont (st::fonts::medium (11.2f));
        g.setColour (t.textFaint);
        g.drawText (micCharacter (model), juce::Rectangle<float> (r.getX() + 10.3f, r.getY() + 22.6f, 60.0f, 15.0f), juce::Justification::centredLeft, false);

        // where it is used: one tag beside the name, two below each other
        const float both = byStrings * byBody;
        auto tag = [&] (const char* text, float w, float y, float h, float alpha, float isMine)
        {
            if (alpha <= 0.01f) return;
            const auto colour = warm.interpolatedWith (purple, isMine);
            const auto pill = juce::Rectangle<float> (w, h).withPosition (r.getRight() - w - 7.6f, r.getY() + y);
            g.setColour (colour.withAlpha (0.2f * alpha));
            g.fillRoundedRectangle (pill, h * 0.5f);
            g.setFont (st::fonts::semibold (10.8f));
            g.setColour (warm.interpolatedWith (purple.interpolatedWith (white, 0.45f), isMine).withAlpha (alpha));
            g.drawText (text, pill, juce::Justification::centred, false);
        };
        tag ("Strings", 42.6f, juce::jmap (both, 8.9f, 6.9f), juce::jmap (both, 15.8f, 14.6f), byStrings, 1.0f - body);
        tag ("Body", 34.4f, juce::jmap (both, 8.9f, 24.0f), juce::jmap (both, 15.8f, 14.6f), byBody, body);

        const auto well = juce::Rectangle<float> (r.getX() + 7.56f, r.getY() + 42.6f, r.getWidth() - 15.1f, 68.1f);
        style::paintWell (g, well, 8.25f);
        paintMic (g, model, juce::Rectangle<float> (36.0f, 55.0f).withCentre ({ r.getX() + 27.5f, r.getY() + 77.0f }), warm.interpolatedWith (white, 0.1f + 0.25f * hover.current));
        paintMicCurve (g, { r.getX() + 49.5f, r.getY() + 48.2f, 64.5f, 57.0f }, purple, [this] (float hz)
        {
            const float at = juce::jlimit (0.0f, (float) points - 1.001f, std::log (hz / 22.0f) / std::log (900.0f) * (float) (points - 1));
            const auto i = (size_t) at;
            return response[i] + (response[i + 1] - response[i]) * (at - (float) i);
        }, 10.6f);
    }

    StAgProcessor& proc;
    ViewState& view;
    const MicModel model;
    std::array<float, (size_t) points> response {};
    std::array<st::Animated, numMics> used;
    st::Animated hover, turn;
};

//==============================================================================
MicCards::MicCards (StAgProcessor& p, ViewState& v) : proc (p), view (v)
{
    juce::ignoreUnused (proc, view);
    setInterceptsMouseClicks (false, true);          // the gaps between the cards belong to nobody
    for (int i = 0; i < (int) MicModel::count; ++i) addAndMakeVisible (*(cards[(size_t) i] = std::make_unique<Card> (p, v, (MicModel) i)));
}

MicCards::~MicCards() = default;
juce::Component& MicCards::card (MicModel m) noexcept { return *cards[(size_t) juce::jlimit (0, (int) MicModel::count - 1, (int) m)]; }
void MicCards::resized() { for (auto& c : cards) c->place(); }

void MicCards::tick (double dt)
{
    for (auto& c : cards) c->tick (dt, fresh);
    fresh = false;
}

} // namespace stag
