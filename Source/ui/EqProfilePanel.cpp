#include "EqPanels.h"

namespace stag
{

namespace
{
    juce::Colour bright (juce::Colour c, float white) { return c.interpolatedWith (juce::Colours::white, white); }
    juce::Colour purple (float white = 0.18f) { return bright (style::liveColour(), white); }

    constexpr int numBars = 24;
    constexpr float barsLeft = 26.9f, barStep = 13.755f, barsFloor = 130.2f;
    const juce::Rectangle<float> bigWell { 9.9f, 37.6f, 350.7f, 103.4f };
    constexpr int barBand (int i) { return i + 1; }              // 63 Hz to 12.7 kHz of the analysis

    /** The small cross that cancels or clears. */
    struct Cross : juce::Component, juce::SettableTooltipClient
    {
        std::function<void()> onClick;
        explicit Cross (const juce::String& tip) { setTooltip (tip); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        void paint (juce::Graphics& g) override
        {
            const auto& t = st::Theme::get();
            st::icons::draw (g, st::icons::Icon::close, getLocalBounds().toFloat().withSizeKeepingCentre (11.4f, 11.4f), isMouseOver() ? juce::Colours::white : t.text.withAlpha (0.85f), 1.4f);
        }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }
        void mouseUp (const juce::MouseEvent& e) override { if (getLocalBounds().contains (e.getPosition()) && onClick) onClick(); }
    };

    /** A slider whose name stands where the design has it. */
    struct ProfileSlider : FillSlider
    {
        ProfileSlider (StAgProcessor& p, const juce::String& id, const juce::String& tip) : FillSlider (p, id, "", tip) {}
    };
}

//==============================================================================
/** Before the analysis: what it is about and the button that starts it. */
struct EqProfilePanel::Start : juce::Component
{
    struct Analyze : juce::Component, juce::SettableTooltipClient
    {
        std::function<void()> onClick;
        Analyze()
        {
            setTooltip ("Starts listening. Play as you normally would: chords and single notes, from soft to loud");
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }
        void paint (juce::Graphics& g) override
        {
            const auto& t = st::Theme::get();
            const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (144.4f, 31.4f);
            const bool hot = isMouseOver(), down = isMouseButtonDown();
            const auto warm = style::controlColour();
            g.setColour (warm.withAlpha (down ? 0.42f : hot ? 0.35f : 0.27f));
            g.fillRoundedRectangle (r, 15.7f);
            g.setColour (bright (warm, hot ? 0.4f : 0.05f).withAlpha (0.95f));
            g.drawRoundedRectangle (r.reduced (0.55f), 15.15f, 1.1f);
            const auto font = st::fonts::semibold (13.6f);
            const float w = st::fonts::stringWidth (font, "Analyze"), x = r.getCentreX() - 0.5f * (w + 17.9f) - 0.6f;
            juce::Path pulse;
            const float y = r.getCentreY();
            pulse.startNewSubPath (x, y);
            pulse.lineTo (x + 1.9f, y);
            pulse.lineTo (x + 3.9f, y - 4.0f);
            pulse.lineTo (x + 6.6f, y + 4.0f);
            pulse.lineTo (x + 8.6f, y);
            pulse.lineTo (x + 10.6f, y);
            g.setColour (t.text);
            g.strokePath (pulse, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setFont (font);
            g.drawText ("Analyze", juce::Rectangle<float> (x + 17.9f, r.getY(), w + 3.0f, r.getHeight()), juce::Justification::centredLeft, false);
        }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }
        void mouseDown (const juce::MouseEvent&) override { repaint(); }
        void mouseUp (const juce::MouseEvent& e) override { repaint(); if (getLocalBounds().contains (e.getPosition()) && onClick) onClick(); }
    };
    Analyze button;

    explicit Start (StAgProcessor& p)
    {
        setInterceptsMouseClicks (false, true);
        addAndMakeVisible (button);
        button.onClick = [&p] { p.startAnalysis(); };
    }
    void resized() override { button.setBounds (112, 155, 146, 34); }
    void paint (juce::Graphics& g) override
    {
        const auto& t = st::Theme::get();
        style::paintWell (g, bigWell, 9.6f);
        g.setFont (st::fonts::semibold (12.8f));
        g.setColour (t.text);
        g.drawText ("Play your guitar for about ten seconds.", juce::Rectangle<float> (340.0f, 18.0f).withCentre ({ bigWell.getCentreX(), 73.6f }), juce::Justification::centred, false);
        g.setFont (st::fonts::medium (11.6f));
        g.setColour (t.textDim);
        g.drawText ("ST AG learns its sound, then you pick a profile.", juce::Rectangle<float> (340.0f, 16.0f).withCentre ({ bigWell.getCentreX(), 90.4f }), juce::Justification::centred, false);
        g.setColour (t.textFaint.withAlpha (0.55f));
        for (int i = 0; i < numBars; ++i) g.fillRoundedRectangle (juce::Rectangle<float> (3.4f, 6.3f).withCentre ({ barsLeft + barStep * (float) i, 122.6f }), 1.7f);
    }
};

//==============================================================================
/** While it listens: the average per band in purple, what sounds right now behind it. */
struct EqProfilePanel::Listen : juce::Component
{
    StAgProcessor& proc;
    Cross cancel { "Stops listening and forgets what has been heard" };
    std::unique_ptr<st::SpectrumAnalyzer> live;
    std::array<float, numBars> average {}, sounding {};
    float progress = 0.0f, shownProgress = 0.0f, offset = 0.0f;
    double silent = 0.0, since = 0.0;
    int percent = 0;
    juce::String advice { "Keep playing" };

    explicit Listen (StAgProcessor& p) : proc (p)
    {
        setInterceptsMouseClicks (false, true);
        addAndMakeVisible (cancel);
        cancel.onClick = [&p] { p.cancelAnalysis(); };
    }
    void resized() override { cancel.setBounds (334, 160, 24, 24); }

    void begin()
    {
        st::SpectrumAnalyzerOptions o;
        o.nonConsuming = true;
        o.fftOrder = 12;
        o.numDisplayPoints = 120;
        o.minHz = 40.0f;
        o.maxHz = 18000.0f;
        o.slopeDbPerOct = 3.0f;                          // third octaves of a spectrum: 3 dB per octave
        live = std::make_unique<st::SpectrumAnalyzer> (proc.preAnalyzer, o);
        average.fill (0.0f);
        sounding.fill (0.0f);
        progress = shownProgress = 0.0f;
        offset = 0.0f;
        silent = since = 0.0;
        percent = 0;
        advice = "Keep playing";
        repaint();
    }

    /** 0..1 for a level below the loudest band. */
    static float heightOf (float db) noexcept { return juce::jlimit (0.0f, 1.0f, (db + 42.0f) / 47.0f); }

    void tick (double dt)
    {
        const auto& profile = proc.getEngine().eq.profile;
        const float now = profile.progress();
        since += dt;
        silent = now > progress + 1.0e-5f ? 0.0 : silent + dt;
        progress = now;
        shownProgress += (now - shownProgress) * (1.0f - std::exp (-12.0f * (float) dt));
        const juce::String say = silent < 3.0 ? "Keep playing" : now < 0.005f ? "Nothing heard yet" : "Play to go on";

        // the average, in dB below its loudest band
        const auto heard = profile.listening();
        const bool any = now > 0.002f;
        const float glide = 1.0f - std::exp (-11.0f * (float) dt);
        bool moves = false;
        auto toward = [&moves] (float& v, float to, float k) { const float d = (to - v) * k; v += d; moves = moves || std::abs (d) > 0.001f; };
        for (int i = 0; i < numBars; ++i) toward (average[(size_t) i], any ? heightOf (heard[(size_t) barBand (i)]) : 0.0f, glide);

        // what sounds now, on the same scale
        if (live != nullptr)
        {
            live->update (dt);
            const auto& levels = live->getLevelsDb();
            std::array<float, numBars> level;
            level.fill (-120.0f);
            for (int k = 0; k < live->getNumPoints(); ++k)
            {
                const int i = juce::roundToInt (3.0 * std::log2 ((double) live->getFrequencyForPoint (k) / 50.0)) - barBand (0);
                if (juce::isPositiveAndBelow (i, numBars)) level[(size_t) i] = juce::jmax (level[(size_t) i], levels[(size_t) k]);
            }
            float sum = 0.0f;
            int n = 0;
            for (int i = 2; i < numBars - 4; ++i) if (level[(size_t) i] > -90.0f && heard[(size_t) barBand (i)] > Profile::kFloorDb + 1.0f) { sum += heard[(size_t) barBand (i)] - level[(size_t) i]; ++n; }
            if (any && n > 8) offset += (sum / (float) n - offset) * (juce::exactlyEqual (offset, 0.0f) ? 1.0f : 1.0f - std::exp (-0.8f * (float) dt));
            for (int i = 0; i < numBars; ++i)
            {
                const float to = any && level[(size_t) i] > -100.0f ? heightOf (level[(size_t) i] + offset + 4.0f) : 0.0f;
                toward (sounding[(size_t) i], to, 1.0f - std::exp (-(to > sounding[(size_t) i] ? 30.0f : 9.0f) * (float) dt));
            }
        }
        const int p = juce::jlimit (0, 100, juce::roundToInt (100.0f * now));
        if (moves || p != percent || say != advice || std::abs (now - shownProgress) > 0.0005f)
        {
            percent = p;
            advice = say;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = st::Theme::get();
        style::paintWell (g, bigWell, 9.6f);
        constexpr float w = 5.0f, tallest = 84.0f;
        for (int i = 0; i < numBars; ++i)
        {
            const float x = barsLeft + barStep * (float) i - 0.5f * w;
            const float now = 6.3f + (tallest - 6.3f) * sounding[(size_t) i], mean = 6.3f + (tallest - 6.3f) * average[(size_t) i];
            g.setColour (t.bg4.withAlpha (0.95f));
            g.fillRoundedRectangle (x, barsFloor - juce::jmax (now, mean), w, juce::jmax (now, mean), 0.5f * w);
            g.setColour (purple (0.1f).withAlpha (juce::jlimit (0.0f, 1.0f, average[(size_t) i] * 8.0f)));
            g.fillRoundedRectangle (x, barsFloor - mean, w, mean, 0.5f * w);
        }

        const auto bar = juce::Rectangle<float> (9.6f, 156.2f, 351.2f, 31.5f);
        g.setColour (juce::Colour (0xff0a090c).withAlpha (0.6f));
        g.fillRoundedRectangle (bar, 8.8f);
        {
            const juce::Graphics::ScopedSaveState clipped (g);
            juce::Path shape;
            shape.addRoundedRectangle (bar, 8.8f);
            g.reduceClipRegion (shape);
            const auto fill = bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, shownProgress));
            g.setColour (style::liveColour().withAlpha (0.24f));
            g.fillRect (fill);
            g.setColour (purple (0.05f));
            g.fillRect (fill.withTop (bar.getBottom() - 2.0f));
        }
        g.setColour (juce::Colours::white.withAlpha (0.1f));
        g.drawRoundedRectangle (bar.reduced (0.35f), 8.45f, 0.7f);
        const auto font = st::fonts::semibold (13.3f);
        const float name = st::fonts::stringWidth (font, "Listening");
        g.setFont (font);
        g.setColour (t.text);
        g.drawText ("Listening", bar.withTrimmedLeft (11.9f).withWidth (name + 2.0f), juce::Justification::centredLeft, false);
        g.setColour (purple (0.3f));
        g.drawText (juce::String (percent) + " %", bar.withTrimmedLeft (11.9f + name + 3.2f).withWidth (50.0f), juce::Justification::centredLeft, false);
        g.setFont (st::fonts::semibold (11.4f));
        g.setColour (t.textDim);
        g.drawText (advice, bar.withRight (330.8f), juce::Justification::centredRight, false);
    }
};

//==============================================================================
/** The eight profiles with their curves, and how much of the match is applied. */
struct EqProfilePanel::Result : juce::Component
{
    struct Profiles : st::ParameterControl
    {
        explicit Profiles (StAgProcessor& p) : ParameterControl (p.param (ids::profileTarget), &p.undoManager)
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setTooltip (" ");
            for (int i = 0; i < 8; ++i) lit[(size_t) i].snap (i == index() ? 1.0f : 0.0f);
        }
        static constexpr float tileW = 83.4f, tileH = 46.2f, stepX = 89.3f, stepY = 52.2f;
        int index() const { return juce::jlimit (0, 7, juce::roundToInt (param.convertFrom0to1 (normValue))); }
        static juce::Rectangle<float> tile (int i) { return { 0.4f + stepX * (float) (i % 4), 0.9f + stepY * (float) (i / 4), tileW, tileH }; }
        int at (juce::Point<float> p) const { for (int i = 0; i < 8; ++i) if (tile (i).contains (p)) return i; return -1; }

        juce::String getTooltip() override
        {
            static const char* texts[] = { "Balanced: even from bottom to top", "Warm: full low mids, soft highs", "Bright Strum: open highs, lean lows", "Fingerstyle: clear single notes with body",
                                           "Folk: forward middle, gentle ends", "Pop Layer: leaves room for voice and band", "Solo: wide and full, for a guitar on its own", "Vintage: woody middle, rolled off ends" };
            return hover >= 0 ? texts[hover] : juce::String ("The sound the profile EQ brings your guitar to");
        }
        void mouseMove (const juce::MouseEvent& e) override { if (const int i = at (e.position); i != hover) { hover = i; repaint(); } }
        void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { showContextMenu ({}); return; }
            if (const int i = at (e.position); i >= 0 && i != index()) setNormalisedAsGesture (param.convertTo0to1 ((float) i));
        }
        void tick (double dt)
        {
            for (int i = 0; i < 8; ++i)
            {
                auto& l = lit[(size_t) i];
                l.setTarget (i == index() ? 1.0f : 0.0f);
                if (l.tick (dt, 18.0f)) repaint (tile (i).expanded (1.0f).toNearestIntEdges());
            }
        }
        void paint (juce::Graphics& g) override
        {
            if (curves.empty()) makeCurves();
            const auto& t = st::Theme::get();
            for (int i = 0; i < 8; ++i)
            {
                const auto r = tile (i);
                const float on = lit[(size_t) i].current;
                const bool hot = hover == i;
                paintEqField (g, r, hot, 8.4f);
                if (on > 0.01f)
                {
                    g.setColour (style::liveColour().withAlpha (0.35f * on));
                    g.fillRoundedRectangle (r, 8.4f);
                    g.setColour (style::liveColour().interpolatedWith (juce::Colours::white, 0.05f).withAlpha (0.9f * on));
                    g.drawRoundedRectangle (r.reduced (0.45f), 7.95f, 0.95f);
                }
                g.setFont (st::fonts::semibold (11.2f));
                g.setColour (t.text.withMultipliedAlpha (hot ? 1.0f : 0.88f + 0.12f * on));
                g.drawText (profileNames[i], r.withTrimmedLeft (6.9f).withHeight (20.4f), juce::Justification::centredLeft, false);
                const auto& c = curves[(size_t) i];
                const auto place = juce::AffineTransform::translation (r.getX() + 6.2f, r.getY() + 30.4f);
                const auto ink = style::controlColour().withMultipliedAlpha (hot ? 0.95f : 0.8f).interpolatedWith (purple (0.2f), on);
                g.setColour (ink.withMultipliedAlpha (0.17f + 0.12f * on));
                g.fillPath (c.fill, place);
                g.setColour (juce::Colours::white.withAlpha (0.1f));
                g.fillRect (juce::Rectangle<float> (r.getX() + 6.2f, r.getY() + 30.1f, 70.2f, 0.6f));
                g.setColour (ink);
                g.strokePath (c.line, juce::PathStrokeType (1.05f + 0.35f * on, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), place);
            }
        }

        struct Curve { juce::Path line, fill; };
        std::vector<Curve> curves;
        void makeCurves()
        {
            // 45 Hz to 16 kHz as one calm line: evened over two thirds of an octave, the low end cut off below the tile
            constexpr float w = 70.2f, perDb = 1.3f, lowest = 11.4f, highest = -10.4f, stride = 0.65f;
            for (int i = 0; i < 8; ++i)
            {
                auto target = [i] (float hz)
                {
                    float sum = 0.0f;
                    for (int k = -3; k <= 3; ++k) sum += (4.0f - (float) std::abs (k)) * Profile::targetDb (i, hz * std::exp2 ((float) k / 9.0f));
                    return sum / 16.0f;
                };
                float middle = 0.0f;                         // 0 dB = the middle of the profile
                for (int k = 0; k < 12; ++k) middle += target (250.0f * std::exp2 ((float) k / 3.0f)) / 12.0f;

                Curve c;
                float before = 1000.0f;
                for (float x = 0.0f; x <= w + 0.01f; x += stride)
                {
                    const float hz = 45.0f * std::pow (16000.0f / 45.0f, x / w);
                    float y = -perDb * (target (hz) - middle);
                    const bool started = ! c.line.isEmpty();
                    if (! started && y > lowest && hz < 400.0f) { before = y; continue; }
                    // the highs bend softly before they reach the edge of the tile
                    const float bent = y > 0.0f ? lowest * std::tanh (y / lowest) : -highest * std::tanh (y / -highest);
                    y += (bent - y) * (y > 0.0f ? smoothstep (std::log2 (hz / 150.0f) * 0.5f) : 1.0f);
                    if (! started)
                    {
                        const float begins = before < 999.0f ? x - stride * juce::jlimit (0.0f, 1.0f, (lowest - y) / juce::jmax (0.01f, before - y)) : x;
                        c.line.startNewSubPath (begins, before < 999.0f ? lowest : y);
                        c.fill.startNewSubPath (begins, 0.0f);
                        c.fill.lineTo (c.line.getCurrentPosition());
                    }
                    c.line.lineTo (x, y);
                    c.fill.lineTo (x, y);
                }
                c.fill.lineTo (w, 0.0f);
                c.fill.closeSubPath();
                curves.push_back (std::move (c));
            }
        }
        std::array<st::Animated, 8> lit;
        int hover = -1;
    };

    Profiles profiles;
    ProfileSlider blend, smooth;
    Cross clear { "Forgets the analysis. Play again to analyze anew" };

    explicit Result (StAgProcessor& p)
        : profiles (p), blend (p, ids::profileBlend, "Blend: how much of the match to the profile is applied"),
          smooth (p, ids::profileSmooth, "Smooth: evens the match out, from every detail to broad strokes")
    {
        setInterceptsMouseClicks (false, true);
        addAndMakeVisible (profiles);
        addAndMakeVisible (blend);
        addAndMakeVisible (smooth);
        addAndMakeVisible (clear);
        clear.onClick = [&p] { p.clearAnalysis(); };
    }
    void resized() override
    {
        profiles.setBounds (9, 37, 353, 100);
        blend.setBounds (129, 163 - FillSlider::labelHeight, 113, FillSlider::height);
        smooth.setBounds (248, 163 - FillSlider::labelHeight, 113, FillSlider::height);
        clear.setBounds (97, 164, 24, 24);
    }
    void paint (juce::Graphics& g) override
    {
        const auto& t = st::Theme::get();
        float x = 10.4f;
        for (auto* name : { "Your guitar", "Blend", "Smooth" })
        {
            g.setFont (st::fonts::semibold (11.0f));
            g.setColour (t.textDim);
            g.drawText (name, juce::Rectangle<float> (x, 145.2f, 110.0f, 14.0f), juce::Justification::centredLeft, false);
            x += 119.1f;
        }
        const auto field = juce::Rectangle<float> (9.5f, 163.0f, 112.8f, 25.0f);
        paintEqField (g, field, false);
        g.setFont (st::fonts::semibold (12.4f));
        g.setColour (t.text);
        g.drawText ("Analyzed", field.withTrimmedLeft (8.8f), juce::Justification::centredLeft, false);
    }
};

//==============================================================================
EqProfilePanel::EqProfilePanel (StAgProcessor& p, ViewState&) : proc (p), stage (now())
{
    setInterceptsMouseClicks (false, true);
    start = std::make_unique<Start> (p);
    listen = std::make_unique<Listen> (p);
    result = std::make_unique<Result> (p);
    for (int i = 0; i < 3; ++i)
    {
        addChildComponent (part (i));
        part (i).setBounds (0, 0, 371, 206);
        shown[(size_t) i].snap (i == (int) stage ? 1.0f : 0.0f);
        part (i).setVisible (i == (int) stage);
    }
    if (stage == Stage::listening) listen->begin();
}

EqProfilePanel::~EqProfilePanel() = default;

juce::Component& EqProfilePanel::part (int i) const
{
    return i == 0 ? (juce::Component&) *start : i == 1 ? (juce::Component&) *listen : (juce::Component&) *result;
}

EqProfilePanel::Stage EqProfilePanel::now() const
{
    const auto& p = proc.getEngine().eq.profile;
    return p.isAnalysing() ? Stage::listening : p.hasMeasured() ? Stage::result : Stage::before;
}

juce::String EqProfilePanel::getAdvice() const { return listen->advice; }

void EqProfilePanel::tick (double dt)
{
    if (const auto s = now(); s != stage)
    {
        stage = s;
        if (stage == Stage::listening) listen->begin();
    }
    for (int i = 0; i < 3; ++i)
    {
        auto& a = shown[(size_t) i];
        auto& c = part (i);
        const bool here = i == (int) stage;
        a.setTarget (here ? 1.0f : 0.0f);
        if (a.tick (dt, 15.0f) || c.isVisible() != (a.current > 0.01f))
        {
            c.setAlpha (a.current);
            c.setVisible (a.current > 0.01f);
            c.setInterceptsMouseClicks (false, here);
        }
        else if (a.current > 0.999f && c.getAlpha() < 1.0f) c.setAlpha (1.0f);
    }
    if (listen->isVisible() && stage == Stage::listening) listen->tick (dt);
    if (result->isVisible()) result->profiles.tick (dt);
}

} // namespace stag
