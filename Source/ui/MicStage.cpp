#include "MicStage.h"

namespace stag
{

namespace
{
    constexpr float pi = juce::MathConstants<float>::pi;
    constexpr float haloRadius = 28.0f, ringReach = 64.0f, labelGap = 31.0f, labelHeight = 33.0f, labelPad = 7.5f;
    constexpr float apart = haloRadius + MicStage::radius + 2.5f;                  // two handles side by side
    const char* micTitle (int mic) { return mic == bodyMic ? "Body" : "Strings"; }
    juce::Font nameFont()  { return st::fonts::semibold (13.3f); }
    juce::Font placeFont() { return st::fonts::semibold (11.65f); }
    float wrap (float a) { while (a > pi) a -= 2.0f * pi; while (a < -pi) a += 2.0f * pi; return a; }
    float compass (juce::Point<float> v) { return std::atan2 (v.x, -v.y); }        // clockwise from the top
    juce::Point<float> along (float direction, float length) { return { std::sin (direction) * length, -std::cos (direction) * length }; }
    float shared (juce::Rectangle<float> a, juce::Rectangle<float> b) { const auto r = a.getIntersection (b); return r.getWidth() * r.getHeight(); }
    bool ease (float& v, float to, double dt, float speed) { if (std::abs (to - v) < 0.002f) { const bool last = ! juce::exactlyEqual (v, to); v = to; return last; } v += (to - v) * (1.0f - std::exp (-speed * (float) dt)); return true; }
    bool ease (juce::Point<float>& v, juce::Point<float> to, double dt, float speed) { const bool a = ease (v.x, to.x, dt, speed), b = ease (v.y, to.y, dt, speed); return a || b; }
}

MicStage::MicStage (StAgProcessor& p, ViewState& v) : proc (p), view (v)
{
    setOpaque (true);
    echo = style::liveColour();
}

MicStage::~MicStage() = default;

void MicStage::setObstacle (int index, juce::Rectangle<float> r)
{
    auto& o = obstacles[(size_t) juce::jlimit (0, (int) obstacles.size() - 1, index)];
    if (o == r) return;
    o = r;
    if (! fresh) arrange();
}

//==============================================================================
bool MicStage::readSettings()
{
    bool changed = false;
    auto take = [&changed] (auto& mine, auto now)
    {
        if constexpr (std::is_floating_point_v<decltype (now)>) { if (juce::exactlyEqual (mine, now)) return; }
        else if (mine == now) return;
        mine = now;
        changed = true;
    };
    const auto newShape = (GuitarShape) choice (proc, ids::shape);
    const auto newStrings = (GuitarStrings) choice (proc, ids::strings);
    if (newShape != shape || newStrings != strings)
    {
        shape = newShape;
        strings = newStrings;
        picture.setGuitar (shape, strings);
        changed = true;
        repaint();
        if (onGuitarChanged) onGuitarChanged();
    }
    take (chosen, view.mic());
    for (int m = 0; m < numMics; ++m)
    {
        auto& mic = mics[(size_t) m];
        take (mic.x, raw (proc, ids::mic (m, "x")));
        take (mic.y, raw (proc, ids::mic (m, "y")));
        take (mic.distance, raw (proc, ids::mic (m, "dist")));
        take (mic.angle, raw (proc, ids::mic (m, "angle")));
        take (mic.on, isOn (proc, ids::mic (m, "on")));
        take (mic.model, (MicModel) choice (proc, ids::mic (m, "model")));
    }
    return changed;
}

juce::String MicStage::placeText (int mic) const
{
    return guitar::placeName ((GuitarShape) choice (proc, ids::shape), raw (proc, ids::mic (mic, "x")), raw (proc, ids::mic (mic, "y"))) + ", " + param (mic, "dist").getCurrentValueAsText();
}

/** The part of the picture a handle can stand in: clear of the edges, the panel and the obstacles. */
juce::Point<float> MicStage::keepInside (juce::Point<float> p) const
{
    constexpr float edge = haloRadius + 2.0f;
    const float right = juce::jmin (freeWidth - edge, GuitarPicture::toView ({ limits::micXMax, 0.0f }).x), left = juce::jmax (edge, GuitarPicture::toView ({ limits::micXMin, 0.0f }).x);
    const float top = juce::jmax (edge, GuitarPicture::toView ({ 0.0f, limits::micYMin }).y), bottom = juce::jmin ((float) height - edge, GuitarPicture::toView ({ 0.0f, limits::micYMax }).y);
    auto inside = [=] (juce::Point<float> q) { return juce::Point<float> (juce::jlimit (left, right, q.x), juce::jlimit (top, bottom, q.y)); };
    p = inside (p);
    for (auto& o : obstacles)
    {
        if (o.isEmpty()) continue;
        const auto r = o.expanded (edge + 2.0f);
        if (! r.contains (p)) continue;
        // out by the shortest way that ends inside the picture
        juce::Point<float> best = p;
        float least = 1.0e9f;
        for (auto q : { juce::Point<float> (r.getRight(), p.y), juce::Point<float> (r.getX(), p.y), juce::Point<float> (p.x, r.getBottom()), juce::Point<float> (p.x, r.getY()) })
            if (const float d = q.getDistanceFrom (p); d < least && inside (q) == q) { least = d; best = q; }
        p = best;
    }
    return p;
}

void MicStage::arrange()
{
    for (int m = 0; m < numMics; ++m)
    {
        auto& mic = mics[(size_t) m];
        mic.place = keepInside (GuitarPicture::toView ({ mic.x, mic.y }));
        mic.where = placeText (m);
        mic.labelSize = { juce::jmax (st::fonts::stringWidth (placeFont(), mic.where), st::fonts::stringWidth (nameFont(), micTitle (m))) + 2.0f * labelPad, labelHeight };
    }
    // Two mics in one spot: the one that isn't chosen makes room (its words still tell the place it is really in).
    auto& front = mics[(size_t) juce::jlimit (0, numMics - 1, chosen)];
    auto& other = mics[(size_t) (1 - juce::jlimit (0, numMics - 1, chosen))];
    if (const auto d = other.place - front.place; d.getDistanceFromOrigin() < apart)
    {
        const float base = d.getDistanceFromOrigin() > 0.5f ? compass (d) : 0.5f * pi;
        for (int i = 0; i < 24; ++i)
        {
            const auto p = front.place + along (base + (i % 2 == 0 ? 1.0f : -1.0f) * (float) ((i + 1) / 2) * pi / 12.0f, apart);
            if (keepInside (p).getDistanceFrom (p) > 0.5f) continue;
            other.place = p;
            break;
        }
    }
    for (auto& mic : mics)
    {
        // The rings go to what the mic listens to: the strings in front of it, or the top behind the bridge; the angle turns
        // them towards the sound hole. Right above the strings the sound comes from below and the rings close.
        const juce::Point<float> to (juce::jmax (0.36f, mic.x) - mic.x, -mic.y), hole (guitar::holeX - mic.x, -mic.y);
        const float near = 1.0f - smoothstep ((to.getDistanceFromOrigin() - 0.02f) / 0.08f), base = compass (to);
        mic.direction = wrap (base + juce::jlimit (-1.0f, 1.0f, wrap (compass (hole) - base) / 0.3f) * juce::degreesToRadians (mic.angle) * 0.6f);
        mic.span = juce::jmap (near, 0.768f, pi);
    }
    placeLabels();
}

void MicStage::placeLabels()
{
    struct Option { juce::Point<float> offset; int side; float cost; };
    const juce::Rectangle<float> room (7.0f, 6.0f, freeWidth - 15.0f, (float) height - 12.0f);
    std::array<std::vector<Option>, numMics> options;
    for (size_t m = 0; m < numMics; ++m)
    {
        const auto& mic = mics[m];
        const auto& other = mics[1 - m];
        const auto v = along (mic.direction, 1.0f);
        const float open = 1.0f - smoothstep ((mic.span - 0.8f) / 1.2f);
        const float w = mic.labelSize.x * 0.5f, h = mic.labelSize.y * 0.5f;
        auto add = [&] (juce::Point<float> offset, int side, float cost)
        {
            const auto r = mic.labelAt (mic.place, offset);
            if (! room.contains (r)) cost += 60.0f + (r.getWidth() * r.getHeight() - shared (r, room)) * 0.05f;
            for (auto& o : obstacles) if (! o.isEmpty()) cost += shared (r, o.expanded (5.0f)) > 0.0f ? 60.0f : 0.0f;
            const auto handle = juce::Rectangle<float> (2.0f * haloRadius, 2.0f * haloRadius).withCentre (other.place).expanded (2.0f);
            if (const float a = shared (r, handle); a > 0.0f) cost += 60.0f + a * 0.05f;
            for (float reach : { 36.0f, 47.0f, 58.0f })
                for (float f : { -0.95f, -0.5f, 0.0f, 0.5f, 0.95f })
                    if (r.contains (mic.place + along (mic.direction + f * mic.span, reach))) cost += 0.5f * (0.4f + 0.6f * open);
            if (r.getBottom() > 165.0f && r.getY() < 219.0f) cost += 2.6f;                       // better not across the strings
            if (side == mic.side && ! fresh) cost -= 1.6f;                                       // and better where it is
            options[m].push_back ({ offset, side, cost });
        };
        for (int side = 0; side < 2; ++side)                                                     // right, left
        {
            const float sign = side == 0 ? 1.0f : -1.0f;
            const float rise = -v.y * (4.8f + 19.0f * juce::jmax (0.0f, sign * v.x)) * open;     // away from the rings
            for (float nudge : { 0.0f, -13.0f, 13.0f, -26.0f, 26.0f, -44.0f, 44.0f, -64.0f, 64.0f }) add ({ sign * (labelGap + w), rise + nudge }, side, 2.0f * (float) side + std::abs (nudge) * 0.06f);
        }
        for (int side = 2; side < 4; ++side)                                                     // below, above
            for (float more : { 0.0f, 22.0f, 44.0f })
                for (float slide : { 0.0f, 0.5f, -0.5f, 0.9f, -0.9f }) add ({ slide * w, (side == 2 ? 1.0f : -1.0f) * (haloRadius + 4.0f + h + more) }, side, 3.0f + std::abs (slide) + more * 0.08f);
    }
    float least = 1.0e9f;
    std::array<const Option*, numMics> best { &options[0].front(), &options[1].front() };
    for (auto& a : options[0])
    {
        const auto ra = mics[0].labelAt (mics[0].place, a.offset).expanded (4.0f);
        for (auto& b : options[1])
        {
            float cost = a.cost + b.cost;
            if (cost >= least) continue;
            if (const float s = shared (ra, mics[1].labelAt (mics[1].place, b.offset)); s > 0.0f) cost += 60.0f + s * 0.05f;
            if (cost < least) { least = cost; best = { &a, &b }; }
        }
    }
    for (size_t m = 0; m < numMics; ++m) { mics[m].label = best[m]->offset; mics[m].side = best[m]->side; }
}

//==============================================================================
juce::Rectangle<int> MicStage::Mic::bounds() const
{
    return juce::Rectangle<float> (2.0f * ringReach, 2.0f * ringReach).withCentre (at).getUnion (labelAt (at, labelNow).expanded (3.0f)).getSmallestIntegerContainer();
}

GuitarPicture::Light MicStage::lightOf (const Mic& mic) const
{
    // The light falls on the top where the mic looks: for a mic in front of the neck a little towards the body. The chosen one
    // is purple and strong, the other one warm and quiet.
    const auto g = GuitarPicture::toGuitar (mic.at);
    const float neck = smoothstep ((g.x - 0.5f) / 0.45f), beyond = smoothstep ((g.x - 0.85f) / 0.25f);
    const juce::Point<float> at (g.x - 0.085f * beyond, g.y * (1.0f - 0.7f * beyond));
    const float on = mic.chosen.current, wide = juce::jmap (neck, 0.446f, 0.342f), slim = juce::jmap (neck, 0.342f, 0.446f);
    const float reach = juce::jmax (juce::jmap (on, slim, wide), (g.x - 1.0f) + 0.28f);          // far up the neck it still reaches the body
    GuitarPicture::Light l;
    l.at = GuitarPicture::toView (at);
    l.radius = reach * GuitarPicture::unit;
    l.colour = style::controlColour().interpolatedWith (style::liveColour().interpolatedWith (juce::Colours::white, 0.1f), on);
    l.strength = juce::jmap (on, 0.64f, 0.95f) * juce::jmap (mic.lit.current, 0.35f, 1.0f);
    return l;
}

void MicStage::tick (double dt)
{
    const bool settingsChanged = readSettings();
    if (settingsChanged || fresh) arrange();

    for (int m = 0; m < numMics; ++m)
    {
        auto& mic = mics[(size_t) m];
        mic.chosen.setTarget (m == chosen ? 1.0f : 0.0f);
        mic.lit.setTarget (mic.on ? 1.0f : 0.0f);
        mic.hover.setTarget (m == over || m == held ? 1.0f : 0.0f);
        if (fresh)
        {
            mic.at = mic.place;
            mic.labelNow = mic.label;
            mic.directionNow = mic.direction;
            mic.spanNow = mic.span;
            for (auto* a : { &mic.chosen, &mic.lit, &mic.hover }) a->snap (a->target);
            mic.labelFade.snap (1.0f);
        }
        bool changed = settingsChanged;
        changed = mic.chosen.tick (dt, 12.0f) || changed;
        changed = mic.lit.tick (dt, 12.0f) || changed;
        changed = mic.hover.tick (dt, 16.0f) || changed;
        if (m == held && moving && ! heldDistance) { changed = changed || mic.at != mic.place; mic.at = mic.place; }
        else changed = ease (mic.at, mic.place, dt, 20.0f) || changed;
        // a label that changes sides fades out, moves and comes back; small moves glide
        const bool far = mic.labelNow.getDistanceFrom (mic.label) > 46.0f;
        mic.labelFade.setTarget (far ? 0.0f : 1.0f);
        if (mic.labelFade.tick (dt, 22.0f)) changed = true;
        if (far) { if (mic.labelFade.current < 0.06f) { mic.labelNow = mic.label; changed = true; } }
        else changed = ease (mic.labelNow, mic.label, dt, 16.0f) || changed;
        float turn = mic.directionNow + wrap (mic.direction - mic.directionNow);
        if (ease (mic.directionNow, turn, dt, 14.0f)) changed = true;
        mic.directionNow = wrap (mic.directionNow);
        if (ease (mic.spanNow, mic.span, dt, 14.0f)) changed = true;

        const float peak = proc.getEngine().mics.peaks[(size_t) m].read();
        mic.level.update (juce::Decibels::gainToDecibels (peak, -100.0f), dt, 36.0f);
        const float level = mic.on ? mic.level.norm (-46.0f, -8.0f) : 0.0f;
        if (std::abs (level - mic.ring) > 0.002f || level > 0.0f) { ease (mic.ring, level, dt, level > mic.ring ? 30.0f : 9.0f); changed = true; }
        else mic.ring = level;

        if (changed)
        {
            const auto now = mic.bounds();
            repaint (now.getUnion (mic.painted.isEmpty() ? now : mic.painted));
            mic.painted = now;
        }
    }

    const GuitarPicture::Lights wanted { lightOf (mics[0]), lightOf (mics[1]) };
    if (! (wanted == lights)) { lights = wanted; repaint (0, 0, (int) GuitarPicture::toView ({ 1.03f, 0.0f }).x, height); }
    const auto warm = style::controlColour(), purple = style::liveColour();
    const auto ink = warm.interpolatedWith (purple, mics[stringsMic].chosen.current);
    if (motion.tick (proc.preAnalyzer, dt) || ink != echo) { echo = ink; repaint (StringMotion::area); }
    fresh = false;
}

//==============================================================================
void MicStage::paint (juce::Graphics& g)
{
    picture.paint (g, lights);
    if (g.clipRegionIntersects (StringMotion::area)) motion.paint (g, echo);
    const int front = juce::jlimit (0, numMics - 1, chosen);
    for (int m : { 1 - front, front })
        if (g.clipRegionIntersects (mics[(size_t) m].bounds())) paintMicHandle (g, mics[(size_t) m], m);
}

void MicStage::paintRings (juce::Graphics& g, const Mic& mic, juce::Colour colour, float alpha) const
{
    const float strength = 0.5f + 0.58f * mic.ring;
    for (int i = 1; i <= 4; ++i)
    {
        const float r = 22.0f + 9.6f * (float) i * (0.94f + 0.1f * mic.ring);
        const float a = (juce::jmap (mic.chosen.current, 0.7f, 0.95f) - 0.15f * (float) i) * strength * alpha;
        if (a <= 0.01f) continue;
        juce::Path arc;
        arc.addCentredArc (mic.at.x, mic.at.y, r, r, 0.0f, mic.directionNow - mic.spanNow, mic.directionNow + mic.spanNow, true);
        // brightest in the middle, gone at the ends
        const float closed = smoothstep ((mic.spanNow - 0.8f) / 2.0f), end = 2.0f * r * std::sin (juce::jmin (mic.spanNow, pi) * 0.5f) * (1.08f + 2.2f * closed);
        const auto middle = mic.at + along (mic.directionNow, r);
        juce::ColourGradient fade (colour.withAlpha (juce::jmin (1.0f, a)), middle, colour.withAlpha (0.0f), middle.translated (end, 0.0f), true);
        fade.addColour (0.55, colour.withAlpha (juce::jmin (1.0f, a * 0.92f)));
        g.setGradientFill (fade);
        g.strokePath (arc, juce::PathStrokeType (1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

void MicStage::paintMicHandle (juce::Graphics& g, const Mic& mic, int index) const
{
    const float on = mic.chosen.current, alpha = juce::jmap (mic.lit.current, 0.42f, 1.0f), hover = mic.hover.current;
    const auto warm = style::controlColour(), purple = style::liveColour();
    const auto colour = warm.interpolatedWith (purple, on);
    auto disc = [&mic] (float r) { return juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (mic.at); };
    // a soft shadow below
    mic.shadow.paint (g, *this, juce::Rectangle<float> (66.0f, 66.0f).withCentre (mic.at.translated (0.0f, 4.0f)).getSmallestIntegerContainer(), { { mic.at.x, mic.at.y, alpha }, {} }, [&] (juce::Graphics& into)
    {
        const auto c = mic.at.translated (0.0f, 4.0f);
        juce::ColourGradient shadow (juce::Colours::black.withAlpha (0.6f * alpha), c, juce::Colours::transparentBlack, c.translated (32.0f, 0.0f), true);
        shadow.addColour (0.55, juce::Colours::black.withAlpha (0.55f * alpha));
        into.setGradientFill (shadow);
        into.fillEllipse (juce::Rectangle<float> (64.0f, 64.0f).withCentre (c));
    });
    paintRings (g, mic, colour, alpha);
    const auto plate = mic.labelAt (mic.at, mic.labelNow);
    const StillPicture::Key key { { mic.at.x, mic.at.y, alpha, on, hover, (float) mic.model, plate.getX(), plate.getY(), plate.getWidth(), mic.labelFade.current, entry.isOpen() && index == chosen ? 1.0f : 0.0f }, mic.where };
    mic.body.paint (g, *this, disc (haloRadius + 2.0f).getUnion (plate.expanded (3.0f)).getSmallestIntegerContainer(), key, [&] (juce::Graphics& into) { paintMicBody (into, mic, index); });
}

/** The handle itself with its label. */
void MicStage::paintMicBody (juce::Graphics& g, const Mic& mic, int index) const
{
    const auto& t = st::Theme::get();
    const auto white = juce::Colours::white;
    const float on = mic.chosen.current, alpha = juce::jmap (mic.lit.current, 0.42f, 1.0f), hover = mic.hover.current;
    const auto warm = style::controlColour(), purple = style::liveColour();
    const auto colour = warm.interpolatedWith (purple, on);
    auto disc = [&mic] (float r) { return juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (mic.at); };
    if (on > 0.01f)
    {
        const float a = (0.24f + 0.08f * hover) * on * alpha;
        juce::ColourGradient halo (purple.withAlpha (a), mic.at, purple.withAlpha (0.0f), mic.at.translated (haloRadius + 0.5f, 0.0f), true);
        halo.addColour (0.93, purple.withAlpha (a * 0.86f));
        g.setGradientFill (halo);
        g.fillEllipse (disc (haloRadius + 0.5f));
    }
    g.setColour (t.bg0);                                   // nothing shines through, also when it is dim
    g.fillEllipse (disc (radius));
    g.setColour (t.bg2.interpolatedWith (t.bg1, 0.3f).brighter (0.06f * hover));
    g.fillEllipse (disc (radius));
    g.setColour (colour.interpolatedWith (white, 0.1f * on + 0.15f * hover).withAlpha (juce::jmap (on, 0.75f + 0.2f * hover, 1.0f) * alpha));
    g.drawEllipse (disc (radius), juce::jmap (on, 1.05f, 1.6f));

    // the drawing moves in whole pixels with its circle
    paintMic (g, mic.model, juce::Rectangle<float> (40.0f, 29.2f).withCentre (mic.at), warm.interpolatedWith (t.silkMark, juce::jmax (on, 0.5f * hover)).withMultipliedAlpha (alpha));
    if (mic.labelFade.current > 0.01f) paintLabel (g, mic, index, alpha * mic.labelFade.current);
}

void MicStage::paintLabel (juce::Graphics& g, const Mic& mic, int index, float alpha) const
{
    const auto& t = st::Theme::get();
    const auto plate = mic.labelAt (mic.at, mic.labelNow);
    // a dark veil with a soft edge keeps the words clear of the rings behind them
    for (float grow : { 1.8f, 0.0f })
    {
        g.setColour (t.bg0.interpolatedWith (t.bg1, 0.4f).withAlpha (0.48f * alpha));
        g.fillRoundedRectangle (plate.expanded (grow), 9.0f + grow);
    }
    if (entry.isOpen() && index == chosen) alpha *= 1.0f;
    const auto text = plate.reduced (labelPad, 0.0f);
    g.setFont (nameFont());
    g.setColour (t.text.withMultipliedAlpha (alpha));
    g.drawText (micTitle (index), text.withHeight (17.0f).translated (0.0f, 0.6f).withWidth (text.getWidth() + 4.0f), juce::Justification::centredLeft, false);
    if (entry.isOpen() && index == chosen) return;
    g.setFont (placeFont());
    g.setColour (t.textDim.interpolatedWith (style::liveColour().interpolatedWith (juce::Colours::white, 0.3f), mic.chosen.current).withMultipliedAlpha (alpha));
    g.drawText (mic.where, text.withTop (plate.getY() + 15.9f).withHeight (15.0f).withWidth (text.getWidth() + 4.0f), juce::Justification::centredLeft, false);
}

//==============================================================================
int MicStage::micAt (juce::Point<float> p) const
{
    const int front = juce::jlimit (0, numMics - 1, chosen);
    for (int m : { front, 1 - front }) if (mics[(size_t) m].at.getDistanceFrom (p) <= radius + 3.0f) return m;
    for (int m : { front, 1 - front }) if (mics[(size_t) m].labelAt (mics[(size_t) m].at, mics[(size_t) m].labelNow).contains (p)) return m;
    return -1;
}

void MicStage::mouseMove (const juce::MouseEvent& e)
{
    const int now = micAt (e.position);
    if (now == over) return;
    over = now;
    setMouseCursor (over >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void MicStage::mouseExit (const juce::MouseEvent&) { over = -1; }

void MicStage::mouseDown (const juce::MouseEvent& e)
{
    const int m = micAt (e.position);
    if (m < 0) return;
    view.setMic (m);
    if (e.mods.isPopupMenu())
    {
        st::showMenu (menuFor (m), this, {}, true);
        return;
    }
    if (e.mods.isCommandDown()) { resetPlace (m); return; }
    held = m;
    heldDistance = e.mods.isAltDown();
    moving = false;
    start = last = e.position;
    target = mics[(size_t) m].place;
    targetDistance = param (m, "dist").getValue();
}

void MicStage::mouseDrag (const juce::MouseEvent& e)
{
    if (held < 0) return;
    if (! moving)
    {
        if (e.position.getDistanceFrom (start) < 1.5f) return;                     // a click is not a move
        moving = true;
        if (heldDistance) beginMove ({ "dist" }); else beginMove ({ "x", "y" });
    }
    const auto d = (e.position - last) * (e.mods.isShiftDown() ? 1.0f / 6.0f : 1.0f);
    last = e.position;
    if (heldDistance)
    {
        targetDistance = juce::jlimit (0.0f, 1.0f, targetDistance - d.y / 170.0f);
        param (held, "dist").setValueNotifyingHost (targetDistance);
        return;
    }
    target += d;
    const auto to = GuitarPicture::toGuitar (keepInside (target));
    auto set = [this] (const char* suffix, float v) { auto& p = param (held, suffix); p.setValueNotifyingHost (p.convertTo0to1 (v)); };
    set ("x", to.x);
    set ("y", to.y);
}

void MicStage::mouseUp (const juce::MouseEvent&)
{
    if (held < 0) return;
    const int m = held;
    held = -1;
    if (moving)
    {
        moving = false;
        endMove();
        nameStep (juce::String (micTitle (m)) + " Mic  " + placeText (m));
    }
    else if (heldDistance) resetPlace (m);                                          // Alt-click resets, like everywhere
}

void MicStage::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isAnyModifierKeyDown() || e.mods.isPopupMenu()) return;
    if (const int m = micAt (e.position); m >= 0) typeDistance (m);
}

void MicStage::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int m = micAt (e.position);
    if (m < 0 || held >= 0 || std::abs (w.deltaX) > std::abs (w.deltaY) || juce::exactlyEqual (w.deltaY, 0.0f)) { juce::Component::mouseWheelMove (e, w); return; }
    // one turn of the wheel is one step back
    const auto now = juce::Time::getMillisecondCounter();
    if (now - lastWheel > 500 || gesture.empty() || gesture.front() != &param (m, "dist")) proc.undoManager.beginNewTransaction();
    lastWheel = now;
    auto& p = param (m, "dist");
    gesture = { &p };
    p.beginChangeGesture();
    p.setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p.getValue() + w.deltaY * (e.mods.isShiftDown() ? 0.05f : 0.2f) * (w.isReversed ? -1.0f : 1.0f)));
    p.endChangeGesture();
    nameStep (juce::String (micTitle (m)) + " Mic  " + placeText (m));
}

void MicStage::beginMove (std::initializer_list<const char*> suffixes)
{
    proc.undoManager.beginNewTransaction();
    gesture.clear();
    for (auto* s : suffixes) gesture.push_back (&param (held, s));
    for (auto* p : gesture) p->beginChangeGesture();
}

void MicStage::endMove()
{
    for (auto* p : gesture) p->endChangeGesture();
    gesture.clear();
}

void MicStage::nameStep (const juce::String& name) { proc.undoManager.setCurrentTransactionName (name); }

juce::String MicStage::getTooltip()
{
    const int m = micAt (getMouseXYRelative().toFloat());
    if (m < 0 || held >= 0) return {};
    const auto cmd = juce::String (st::platform::kCmdKey), alt = juce::String (st::platform::kAltKey);
    return juce::String (m == bodyMic ? "The mic for the body of the sound." : "The mic for the strings.") + " Drag it to its place (Shift = fine), " + alt
        + "-drag or turn the wheel to move it closer or further away, double-click to type the distance, " + cmd + "-click to put it back.";
}

//==============================================================================
void MicStage::resetPlace (int mic)
{
    auto plain = [this, mic] (const char* s) { auto& p = param (mic, s); return p.convertFrom0to1 (p.getDefaultValue()); };
    setParams (proc, juce::String (micTitle (mic)) + " Mic  Reset place", { { ids::mic (mic, "x"), plain ("x") }, { ids::mic (mic, "y"), plain ("y") }, { ids::mic (mic, "dist"), plain ("dist") } });
}

void MicStage::swapModels()
{
    const float a = raw (proc, ids::mic (stringsMic, "model")), b = raw (proc, ids::mic (bodyMic, "model"));
    setParams (proc, "Swap the two microphones", { { ids::mic (stringsMic, "model"), b }, { ids::mic (bodyMic, "model"), a } });
}

void MicStage::chooseModel (int mic, MicModel model)
{
    if (choice (proc, ids::mic (mic, "model")) == (int) model) return;
    setParams (proc, juce::String (micTitle (mic)) + " Mic  " + micName (model), { { ids::mic (mic, "model"), (float) model } });
}

void MicStage::typeDistance (int mic)
{
    view.setMic (mic);
    chosen = mic;
    auto& p = param (mic, "dist");
    const auto line = labelOf (mic).removeFromBottom (19.0f).reduced (2.0f, 0.0f);
    entry.open (*this, line.withWidth (juce::jmax (64.0f, line.getWidth())).getSmallestIntegerContainer(), p.getCurrentValueAsText(), [this, mic, &p] (const juce::String& text)
    {
        if (text.containsAnyOf ("0123456789")) setParams (proc, juce::String (micTitle (mic)) + " Mic  " + text, { { ids::mic (mic, "dist"), p.convertFrom0to1 (p.getValueForText (text)) } });
    });
    repaint (mics[(size_t) mic].bounds());
}

juce::PopupMenu MicStage::menuFor (int mic)
{
    const juce::Component::SafePointer<MicStage> safe (this);
    juce::PopupMenu menu, models;
    menu.addSectionHeader (juce::String (micTitle (mic)) + " mic");
    const auto onId = ids::mic (mic, "on");
    const bool on = isOn (proc, onId);
    menu.addItem ("On", true, on, [safe, mic, onId, on] { if (safe != nullptr) setParams (safe->proc, juce::String (micTitle (mic)) + (on ? " Mic  Off" : " Mic  On"), { { onId, on ? 0.0f : 1.0f } }); });
    for (int i = 0; i < (int) MicModel::count; ++i)
        models.addItem (juce::String (micName ((MicModel) i)) + ", " + juce::String (micCharacter ((MicModel) i)).toLowerCase(), true, i == choice (proc, ids::mic (mic, "model")),
                        [safe, mic, i] { if (safe != nullptr) safe->chooseModel (mic, (MicModel) i); });
    menu.addSubMenu ("Microphone", models);
    menu.addSeparator();
    menu.addItem ("Type the distance", [safe, mic] { if (safe != nullptr) safe->typeDistance (mic); });
    menu.addItem ("Reset place", [safe, mic] { if (safe != nullptr) safe->resetPlace (mic); });
    menu.addItem ("Swap the two microphones", [safe] { if (safe != nullptr) safe->swapModels(); });
    return menu;
}

} // namespace stag
