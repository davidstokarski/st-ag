// The live pictures: what is left out or kept from one frame to the next must not show.
//   pictures: raster    those of the display against the plain way to write them (PlainRaster.h), on many random inputs
//   pictures: window    what is kept on the screen against all of it drawn anew, in every view; nothing is drawn in silence
//   --picture-cost      what the parts of a picture cost, now and the plain way, and what the small ones on the cards cost
#include "Harness.h"
#include "PlainRaster.h"
#include <st_shell/testing/st_gestures.h>
#include <st_shell/testing/st_pictures.h>
#if JUCE_MAC
 #include <libproc.h>
 #include <unistd.h>
#endif

using namespace stag;

namespace
{
using Columns = std::vector<float>;

/** A component somewhere in a window, at a size of the window that puts it between two device pixels. */
struct Place
{
    juce::Component window, owner;
    float scale;
    Place (juce::Rectangle<int> bounds, float zoom, float screen) : scale (zoom * screen)
    {
        window.setBounds (0, 0, 1000, 700);
        window.addAndMakeVisible (owner);
        owner.setBounds (bounds);
        owner.setTransform (juce::AffineTransform::scale (zoom));
    }
};

struct Scene
{
    struct Item { enum { body, line, glow, upright } kind; Columns y, z, across; float thickness = 1.0f, blur = 1.0f, alpha = 1.0f, alpha2 = 1.0f, from = 0.0f, to = 1.0f; juce::Colour colour; juce::Rectangle<float> box; };
    std::vector<Item> items;
    juce::Range<float> used;
};

/** One curve per column: smooth, steep, jumping, level or beyond the edges. */
Columns randomCurve (juce::Random& r, int n, float tall)
{
    Columns y ((size_t) n);
    const int kind = r.nextInt (5);
    const float middle = tall * (0.15f + 0.7f * r.nextFloat()), depth = tall * (kind == 1 ? 0.9f : 0.3f) * r.nextFloat(), rate = (kind == 1 ? 0.3f : 0.03f) * r.nextFloat() + 0.002f;
    float at = middle;
    for (int i = 0; i < n; ++i)
    {
        if (kind == 2 && r.nextInt (60) == 0) at = tall * (1.2f * r.nextFloat() - 0.1f);
        y[(size_t) i] = kind == 3 ? middle : kind == 4 ? middle + r.nextFloat() * 4.0f : at + depth * std::sin (rate * (float) i + (kind == 1 ? 3.0f * std::sin (0.011f * (float) i) : 0.0f));
    }
    return y;
}

/** How strongly each column shows: everywhere, fading at the ends, in pieces, dotted or nowhere. */
Columns randomAcross (juce::Random& r, int n)
{
    Columns a ((size_t) n, 1.0f);
    const int kind = r.nextInt (6);
    bool there = r.nextBool();
    for (int i = 0; i < n; ++i)
    {
        const float x = (float) i / (float) n;
        if (kind == 1) a[(size_t) i] = juce::jlimit (0.0f, 1.0f, 6.0f * juce::jmin (x, 1.0f - x));
        if (kind == 2) { if (r.nextInt (50) == 0) there = ! there; a[(size_t) i] = there ? 1.0f : 0.0f; }
        if (kind == 3) a[(size_t) i] = juce::jlimit (0.0f, 1.0f, 1.6f - std::abs (std::fmod ((float) i, 9.0f) - 4.5f));
        if (kind == 4) a[(size_t) i] = x < 0.3f || x > 0.7f ? 0.0f : 0.5f + 0.5f * std::sin (20.0f * x);
        if (kind == 5) a[(size_t) i] = 0.4f * r.nextFloat();
    }
    return a;
}

Scene randomScene (juce::Random& r, int n, float wide, float tall)
{
    Scene s;
    const juce::Colour colours[] = { juce::Colour (0xffe9e2d6), juce::Colour (0xff9d7bff), juce::Colour (0xff8d8b96) };
    for (int k = 2 + r.nextInt (5); --k >= 0;)
    {
        Scene::Item i;
        const int kind = r.nextInt (9);
        i.kind = kind < 3 ? Scene::Item::body : kind < 7 ? Scene::Item::line : kind == 7 ? Scene::Item::glow : Scene::Item::upright;
        i.y = randomCurve (r, n, tall);
        i.z = randomCurve (r, n, tall);
        if (r.nextBool()) std::fill (i.z.begin(), i.z.end(), tall + 6.0f);
        i.across = randomAcross (r, n);
        i.thickness = i.kind == Scene::Item::glow ? 2.0f + 4.0f * r.nextFloat() : 0.5f + 1.6f * r.nextFloat();
        i.blur = 2.0f + 3.0f * r.nextFloat();
        i.alpha = r.nextFloat();
        i.alpha2 = r.nextFloat() * 0.3f;
        i.from = tall * 0.2f * r.nextFloat();
        i.to = tall * (0.4f + 0.7f * r.nextFloat());
        i.colour = colours[r.nextInt (3)];
        i.box = { wide * r.nextFloat(), tall * r.nextFloat(), 4.0f + 90.0f * r.nextFloat(), 3.0f + 30.0f * r.nextFloat() };
        switch (i.kind)
        {
            case Scene::Item::body:    ColumnRaster::include (s.used, i.y, i.across, 2.0f); ColumnRaster::include (s.used, i.z, i.across, 2.0f); break;
            case Scene::Item::line:    ColumnRaster::include (s.used, i.y, i.across, 2.0f + i.thickness); break;
            case Scene::Item::glow:    ColumnRaster::include (s.used, i.y, i.across, ColumnRaster::glowRoom (i.thickness, i.blur)); break;
            case Scene::Item::upright: s.used = s.used.isEmpty() ? juce::Range<float> (i.from, i.to) : s.used.getUnionWith ({ i.from, i.to }); break;
        }
        s.items.push_back (std::move (i));
    }
    return s;
}

template <typename Raster>
void write (Raster& raster, const Scene::Item& i)
{
    switch (i.kind)
    {
        case Scene::Item::body:    raster.body (i.y, i.z, i.colour, i.alpha2, i.from, i.alpha2 * 0.2f, i.to, i.across); break;
        case Scene::Item::line:    raster.line (i.y, i.thickness, i.colour, i.alpha, i.across); break;
        case Scene::Item::glow:    raster.glow (i.y, i.thickness, i.blur, i.colour, i.alpha * 0.4f, i.across); break;
        case Scene::Item::upright: raster.upright (i.box.getX(), i.from, i.to, i.alpha2); break;
    }
}

juce::Image canvas (const Place& p)
{
    const auto size = (p.owner.getLocalBounds().toFloat() * p.scale).getSmallestIntegerContainer();
    return { juce::Image::ARGB, size.getWidth() + 2, size.getHeight() + 2, true };
}

template <typename Draw>
void onto (juce::Image& image, const Place& p, Draw&& draw)
{
    juce::Graphics g (image);
    const auto corner = p.window.getLocalPoint (&p.owner, juce::Point<float>()) * (p.scale / p.owner.getTransform().getScaleFactor());
    g.addTransform (juce::AffineTransform::scale (p.scale).translated (corner.x - std::floor (corner.x), corner.y - std::floor (corner.y)));
    draw (g);
}

/** The largest difference of a colour, and how many pixels differ by more than 2. */
std::pair<int, int> difference (const juce::Image& a, const juce::Image& b)
{
    const juce::Image::BitmapData x (a, juce::Image::BitmapData::readOnly), y (b, juce::Image::BitmapData::readOnly);
    int most = 0, count = 0;
    for (int row = 0; row < juce::jmin (x.height, y.height); ++row)
        for (int i = 0; i < juce::jmin (x.width, y.width); ++i)
        {
            const auto *p = x.getPixelPointer (i, row), *q = y.getPixelPointer (i, row);
            int here = 0;
            for (int c = 0; c < x.pixelStride; ++c) here = juce::jmax (here, std::abs ((int) p[c] - (int) q[c]));
            most = juce::jmax (most, here);
            count += here > 2 ? 1 : 0;
        }
    return { most, count };
}
}

using test::check;

static void testRaster()
{
    juce::Random r (7);
    int most = 0, frames = 0;
    for (const auto& [zoom, screen] : { std::pair (1.0f, 2.0f), std::pair (0.75f, 2.0f), std::pair (1.0f, 1.0f), std::pair (0.9f, 1.0f), std::pair (1.25f, 1.6f), std::pair (1.4f, 2.0f), std::pair (0.75f, 1.0f) })
        for (int round = 0; round < 24; ++round)
        {
            Place place ({ r.nextInt (30), r.nextInt (30), 180 + r.nextInt (420), 60 + r.nextInt (240) }, zoom, screen);
            const float wide = (float) place.owner.getWidth(), tall = (float) place.owner.getHeight() - (float) r.nextInt (3) * 7.0f;     // (it may end before the component does)
            ColumnRaster now;
            plain::ColumnRaster before;
            float grid = 40.0f;
            Scene scene, still;
            float shape = 0.0f;                                  // of what stands still in front of the rest
            // in every other round all rows are said to move: the image then stays where it is, and what is the same again is left in it
            const bool allRows = round % 2 == 1;
            // a few frames in a row: the ground gets its own picture in the second, and changes now and then. What stands still in
            // front is remembered from the second frame on that has the same ground, and changes while it is remembered (frame 11).
            for (int frame = 0; frame < 14; ++frame, ++frames)
            {
                if (frame == 5) grid = 55.0f;
                now.invalidate();
                before.invalidate();
                now.wholePicture = frame == 7;
                auto a = canvas (place), b = canvas (place);
                onto (a, place, [&] (juce::Graphics& g) { before.begin (g, place.owner, tall); });
                onto (b, place, [&] (juce::Graphics& g) { now.begin (g, place.owner, tall); });
                const auto level = Columns ((size_t) now.size(), grid), all = Columns ((size_t) now.size(), 1.0f);
                auto ground = [&] (auto& raster) { raster.backdrop(); raster.line (level, 0.7f, juce::Colours::white, 0.1f, all); };
                if (frame != 4) scene = randomScene (r, now.size(), wide, tall);
                if (frame == 0 || frame == 11) { still = randomScene (r, now.size(), wide, tall); shape += 1.0f; }
                ground (before);
                if (now.ground ({ grid })) ground (now);
                now.moving (allRows ? juce::Range<float> (0.0f, tall) : scene.used.getUnionWith (still.used));
                for (const auto& i : scene.items) { write (before, i); write (now, i); }
                for (const auto& i : still.items) write (before, i);
                now.inFront ({ shape }, [&] { for (const auto& i : still.items) write (now, i); });
                now.end();
                onto (a, place, [&] (juce::Graphics& g) { before.draw (g); });
                onto (b, place, [&] (juce::Graphics& g) { now.draw (g); });
                const auto [worst, count] = difference (a, b);
                most = juce::jmax (most, worst);
                if (worst > 1)              // (the last bit may be rounded the other way)
                {
                    juce::String kinds;
                    for (const auto& i : scene.items) kinds << (int) i.kind << " ";
                    check (false, "raster at " + juce::String (place.scale) + ", round " + juce::String (round) + ", frame " + juce::String (frame) + ": off by " + juce::String (worst) + " in " + juce::String (count) + " pixels (" + kinds + ")");
                }
            }
        }
    check (most <= 1, "the raster draws what the plain one draws");
    std::cout << "  " << frames << " pictures, largest difference " << most << " of 255\n";
}

//==============================================================================
namespace
{
/** What is on the screen: the parts of the window that asked for it are drawn again, the others stay as they were. */
class Screen : public juce::CachedComponentImage
{
public:
    Screen (juce::Component& c, float s) : owner (c), scale (s), image (juce::Image::ARGB, juce::roundToInt ((float) c.getWidth() * s), juce::roundToInt ((float) c.getHeight() * s), true) { invalidateAll(); }

    bool invalidateAll() override { return invalidate (owner.getLocalBounds()); }
    bool invalidate (const juce::Rectangle<int>& area) override { old.add ((area.toFloat() * scale).getSmallestIntegerContainer()); return true; }
    void releaseResources() override {}
    void paint (juce::Graphics& g) override { owner.paintEntireComponent (g, false); }

    /** Draws what asked for it. Returns false if nothing did. */
    bool update()
    {
        old.clipTo (image.getBounds());
        if (old.isEmpty()) return false;
        juce::Graphics g (image);
        g.reduceClipRegion (old);
        old.clear();
        g.addTransform (juce::AffineTransform::scale (scale));
        owner.paintEntireComponent (g, true);
        return true;
    }

    juce::Component& owner;
    const float scale;
    juce::Image image;
    juce::RectangleList<int> old;
};

template <typename Type>
void every (juce::Component& root, const std::function<void (Type&)>& fn)
{
    if (auto* t = dynamic_cast<Type*> (&root)) fn (*t);
    for (auto* c : juce::Array<juce::Component*> (root.getChildren())) every<Type> (*c, fn);
}

juce::MouseEvent dragEvent (juce::Component& c, juce::Point<float> at, juce::Point<float> down)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, down, now, 1, at != down };
}

struct TestWindow
{
    StAgProcessor& p;
    std::unique_ptr<juce::AudioProcessorEditor> owned;
    StAgEditor* e = nullptr;
    Screen* screen = nullptr;                   // the editor owns it

    explicit TestWindow (StAgProcessor& processor) : p (processor) {}

    void open (float size, float pixels)
    {
        owned.reset (p.createEditor());
        e = dynamic_cast<StAgEditor*> (owned.get());
        e->driveFramesManually();
        resize (size, pixels);
        e->setVisible (true);
    }

    void resize (float size, float pixels)
    {
        auto even = [size] (int v) { return 2 * juce::roundToInt ((float) v * size * 0.5f); };          // a window ends on a whole pixel
        e->setSize (even (StAgEditor::designWidth), even (StAgEditor::designHeight));
        screen = new Screen (*e, pixels);
        e->setCachedComponentImage (screen);
    }

    /** What moves or goes away asks for its place to be drawn again only in a window on the screen: after such a change all of it is
        drawn. What is kept inside stays. */
    void show() { e->repaint(); play (1); }

    /** Some frames with the guitar or silence. Returns how many of them had anything to draw. */
    int play (int frames, bool sounds = true)
    {
        int drawn = 0;
        juce::AudioBuffer<float> silence (2, 400);
        juce::MidiBuffer midi;
        for (int f = 0; f < frames; ++f)
        {
            if (sounds) test::runGuitar (p, 2, 400);
            else for (int k = 0; k < 2; ++k) { silence.clear(); p.processBlock (silence, midi); }
            e->stepFrame (800.0 / 48000.0);
            drawn += screen->update() ? 1 : 0;
        }
        return drawn;
    }

    /** What is on the screen against the same drawn anew without anything that is kept: the largest difference, and the number of
        pixels that are off by more than `fine`. */
    std::pair<int, int> compare (int fine)
    {
        // the small pictures are drawn anew only when what they show has changed by a step that can be seen
        every<Miniature> (*e, [] (Miniature& m) { StillImage::repaintLive (m); });
        screen->update();
        const auto kept = screen->image.createCopy();
        every<EqDisplay> (*e, [] (EqDisplay& d) { d.forgetPictures(); });
        paintWithoutPictures = true;
        juce::Image anew (juce::Image::ARGB, kept.getWidth(), kept.getHeight(), true);
        {
            juce::Graphics g (anew);
            g.addTransform (juce::AffineTransform::scale (screen->scale));
            e->paintEntireComponent (g, true);
        }
        paintWithoutPictures = false;
        const juce::Image::BitmapData x (kept, juce::Image::BitmapData::readOnly), y (anew, juce::Image::BitmapData::readOnly);
        int most = 0, count = 0;
        where = {};
        for (int row = 0; row < juce::jmin (x.height, y.height); ++row)
            for (int i = 0; i < juce::jmin (x.width, y.width); ++i)
            {
                const auto a = x.getPixelColour (i, row), b = y.getPixelColour (i, row);
                const int here = juce::jmax (std::abs (a.getRed() - b.getRed()), std::abs (a.getGreen() - b.getGreen()), std::abs (a.getBlue() - b.getBlue()));
                most = juce::jmax (most, here);
                if (here <= fine) continue;
                ++count;
                where = where.isEmpty() ? juce::Rectangle<int> (i, row, 1, 1) : where.getUnion ({ i, row, 1, 1 });
            }
        if (count > 0) st::testing::saveDifference (kept, anew, where.getCentre(), "window");
        rounding = st::testing::onlyRounding (count, kept, anew);
        return { most, count };
    }
    juce::Rectangle<int> where;                 // of the last difference
    bool rounding = true;                       // the last difference was no more than that
};
}

static void testWindow()
{
    const juce::ScopedValueSetter<int> soon (paintsBeforePicture, 1);
    auto p = std::make_unique<StAgProcessor>();
    p->setPlayConfigDetails (2, 2, 48000.0, 400);
    p->prepareToPlay (48000.0, 400);
    auto open = [&] (int view, ModuleId card, int eqTab)
    {
        test::designState (*p);
        for (const auto& id : { ids::chorusOn, ids::widenOn, ids::squeakOn, ids::noiseOn }) test::set (*p, id, 1.0f);
        p->uiState.setProperty ("view", view, nullptr);
        p->uiState.setProperty ("card", (int) card, nullptr);
        p->uiState.setProperty ("eqTab", eqTab, nullptr);
        p->applyPendingChanges();
    };

    // `all`: every kind of change, and more than one size. The other pages share their code with these.
    struct Page { const char* name; int view; ModuleId card; int eqTab; juce::String param; float value; bool all = false; };
    const Page pages[] = { { "eq", 0, ModuleId::eq, 1, ids::band (1, "gain"), -4.0f, true }, { "eq profile", 0, ModuleId::eq, 0, ids::profileBlend, 40.0f },
                           { "de-noise", 0, ModuleId::deNoise, 1, ids::noiseAmount, 90.0f }, { "squeak", 0, ModuleId::squeak, 1, ids::squeakAmount, 80.0f }, { "body", 0, ModuleId::body, 1, ids::bodyAmount, 90.0f },
                           { "compressor", 0, ModuleId::compress, 1, ids::compAmount, 75.0f, true }, { "delay", 0, ModuleId::delay, 1, ids::delayLowCut, 400.0f },
                           { "reverb", 0, ModuleId::reverb, 1, ids::reverbHighCut, 5000.0f, true }, { "mics", 1, ModuleId::eq, 1, ids::micsBlend, 30.0f, true } };
    // At whole sizes hardly a pixel may differ. In between, components end within a pixel, and there the system itself draws a part of the
    // window a little fainter than all of it; and it rounds a letter's place to a part of a pixel, now and then the other way.
    struct Size { float window, pixels; bool whole; };
    for (const auto size : { Size { 1.0f, 2.0f, true }, Size { 0.75f, 2.0f, false }, Size { 0.87f, 1.5f, false } })
        for (const auto& page : pages)
        {
            // the sizes in between take turns
            if (! size.whole && (! page.all || (size.pixels > 1.9f) != (page.view != 0 || page.card == ModuleId::eq))) continue;
            open (page.view, page.card, page.eqTab);
            const auto name = juce::String (page.name) + " at " + juce::String (juce::roundToInt (size.window * 100.0f)) + " % x " + juce::String (size.pixels, 1);
            TestWindow w (*p);
            w.open (size.window, size.pixels);
            int worst = 0, states = 0;
            bool whole = size.whole;
            auto same = [&] (const juce::String& what)
            {
                const auto [most, count] = w.compare (whole ? 3 : 8);
                worst = juce::jmax (worst, most);
                ++states;
                check (w.rounding || (! whole && count <= 300 && most <= 32), name + ", " + what + ": " + juce::String (count) + " pixels differ by up to " + juce::String (most) + " in " + w.where.toString());
                w.play (4);                                 // what was let go of is kept again
            };
            // some frames for what glides, and the messages of the controls
            auto settle = [&] (int frames = 9) { w.play (3); st::pumpMessages (0.01); w.play (frames); };
            w.play (90);
            same ("playing");
            w.play (37);
            same ("a little later");
            const int drawn = w.play (30);
            check (drawn == 30, name + ": only " + juce::String (drawn) + " of 30 frames drawn while it plays");

            test::set (*p, page.param, page.value);
            settle();
            same ("another value");
            if (page.all && size.whole)
            {
                // the pointer and a click, a band without its line, another card and back, presets, bypass, another size and back, another preset
                using st::testing::mouseEvent;
                auto& display = w.e->getDisplay();
                if (page.view == 0)
                {
                    auto pointer = [&] (juce::Point<float> at, const juce::String& what)
                    {
                        display.mouseMove (mouseEvent (display, at));
                        settle();
                        same ("the pointer on " + what);
                        st::testing::click (display, at);
                        settle();
                        w.show();
                        same ("a click on " + what);
                    };
                    pointer (display.handle (1), "a handle");       // (it opens the card of the EQ)
                    w.e->getView().setOpenCard (page.card);
                    settle (45);
                    w.show();
                    pointer ({ 700.0f, 260.0f }, "the display");
                    display.mouseExit (mouseEvent (display, {}));
                    settle();
                    same ("the pointer away");
                    test::setBand (*p, 2, "on", 0.0f);
                    test::setBand (*p, 4, "place", 1.0f);
                    settle (30);
                    same ("a band off, one on a side");
                    auto& card = w.e->getCards().getCard (page.card == ModuleId::widen ? ModuleId::chorus : ModuleId::widen);
                    card.mouseEnter (mouseEvent (card, { 30.0f, 60.0f }));
                    settle();
                    same ("the pointer on a card");
                    card.mouseExit (mouseEvent (card, {}));
                    w.e->getView().setOpenCard (card.getModule());
                    settle (5);
                    w.show();
                    same ("another card on its way");
                    settle (45);
                    w.show();
                    same ("another card open");
                    w.e->getView().setOpenCard (page.card);
                    settle (45);
                    w.show();
                    same ("the card open again");

                    // a card in the hand is painted over the others, and a card that is off is half transparent
                    auto& held = w.e->getCards().getCard (page.card == ModuleId::squeak ? ModuleId::body : ModuleId::squeak);
                    const auto grip = held.getGlass().toFloat().getTopLeft().translated (30.0f, 8.0f);
                    held.mouseDown (dragEvent (held, grip, grip));
                    for (int i = 1; i <= 6; ++i) { held.mouseDrag (dragEvent (held, grip.translated (6.0f, 1.0f), grip)); w.play (1); }
                    w.show();
                    same ("a card in the hand");
                    held.mouseUp (dragEvent (held, grip, grip));
                    settle (45);
                    w.show();
                    same ("the card let go of");
                    test::set (*p, ids::squeakOn, 0.0f);
                    test::set (*p, ids::delayOn, 0.0f);
                    settle (3);
                    same ("two modules going off");
                    settle (45);
                    same ("two modules off");
                }
                else
                {
                    auto& stage = w.e->getMics().getStage();
                    const auto at = stage.handleOf (1);
                    stage.mouseMove (mouseEvent (stage, at));
                    settle (30);
                    same ("the pointer on a mic");
                    stage.mouseDown (dragEvent (stage, at, at));
                    for (int i = 1; i <= 8; ++i) { stage.mouseDrag (dragEvent (stage, at.translated ((float) i * 9.0f, (float) i * -5.0f), at)); w.play (1); }
                    same ("a mic in the hand");
                    stage.mouseUp (dragEvent (stage, at.translated (72.0f, -40.0f), at));
                    stage.mouseExit (mouseEvent (stage, {}));
                    settle (45);
                    same ("the mic let go of");
                    test::set (*p, ids::mic (1, "on"), 0.0f);
                    settle (45);
                    same ("a mic off");
                    test::set (*p, ids::micsOn, 0.0f);
                    settle (4);
                    same ("the mics going off");
                    settle (45);
                    same ("the mics off");
                    test::set (*p, ids::micsOn, 1.0f);
                    settle (45);
                }
                w.e->getView().showEffects (page.view != 0);
                settle (4);
                same ("the other view on its way");
                settle (40);
                same ("the other view");
                w.e->getView().showEffects (page.view == 0);
                settle (40);
                same ("back again");
                w.e->openPresets();
                settle (30);
                same ("the presets open");
                w.e->mouseDown (mouseEvent (display, { 500.0f, 200.0f }));
                settle (30);
                w.show();
                same ("the presets closed");
                test::set (*p, ids::bypass, 1.0f);
                settle (40);
                same ("bypassed");
                test::set (*p, ids::bypass, 0.0f);
                settle (40);
                w.resize (0.8f, 2.0f);
                whole = false;
                settle();
                same ("a smaller window");
                whole = true;
                w.resize (1.0f, 2.0f);
                settle();
                same ("the old size");
                p->presets.loadPreset (4 + (int) (&page - pages));
                settle (40);
                same ("another preset");
                open (page.view, page.card, page.eqTab);
                settle (45);
            }
            // the longest tails: the effects, the meters, the levels running out of the picture (echoes are seen for up to 14 s, then 6 s more)
            for (int i = 0; i < 40 && w.play (60, false) > 0; ++i) {}
            const int resting = w.play (120, false);
            check (resting <= 2, name + ": " + juce::String (resting) + " of 120 frames drawn in silence");
            same ("in silence");
            w.play (20, false);
            const int awake = w.play (30);
            check (awake >= 28, name + ": only " + juce::String (awake) + " of 30 frames drawn when the guitar is back");
            same ("playing again");
            std::cout << "  " << name.paddedRight (' ', 26) << juce::String (states).paddedLeft (' ', 3) << " states, largest difference " << worst << " of 255, " << resting << " frames in 2 s of silence\n";
        }
}

static test::Suite rasterSuite ("pictures: raster", testRaster);
static test::Suite windowSuite ("pictures: window", testWindow);

/** What the process has done so far: thousands of instructions where the system counts them, else microseconds. */
static double work()
{
   #if JUCE_MAC
    rusage_info_v4 used {};
    if (proc_pid_rusage (getpid(), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*> (&used)) == 0) return (double) used.ri_instructions * 1.0e-3;
   #endif
    return 1000.0 * juce::Time::getMillisecondCounterHiRes();
}

void printPictureCost()
{
    Place place ({ 0, 0, 1100, 333 }, 1.0f, 2.0f);
    juce::Random r (3);
    ColumnRaster now;
    plain::ColumnRaster before;
    juce::Image small (juce::Image::ARGB, 8, 8, true);
    onto (small, place, [&] (juce::Graphics& g) { now.begin (g, place.owner, 333.0f); before.begin (g, place.owner, 333.0f); });
    const auto n = (size_t) now.size();
    Columns wave (n), floor (n, 340.0f), whole (n, 1.0f), uneven (n), hanging (n), faded (n);
    for (size_t i = 0; i < n; ++i)
    {
        const float x = (float) i;
        wave[i] = 150.0f + 80.0f * std::sin (0.02f * x) * std::sin (0.0031f * x) + 25.0f * std::sin (0.11f * x);
        uneven[i] = 0.5f + 0.5f * std::sin (0.01f * x);
        hanging[i] = 30.0f + 25.0f * std::sin (0.03f * x);
        faded[i] = juce::jlimit (0.0f, 1.0f, juce::jmin (x / 240.0f, ((float) n - x) / 160.0f));
    }
    auto ground = [&] (auto& raster) { raster.backdrop(); raster.line (Columns (n, 100.0f), 0.7f, juce::Colours::white, 0.1f, whole); };
    for (int k = 0; k < 2; ++k) { if (now.ground ({ 1.0f })) ground (now); now.moving (0.0f, 333.0f); now.end(); }
    struct Part { const char* name; std::function<void (ColumnRaster&)> a; std::function<void (plain::ColumnRaster&)> b; };
    auto both = [] (const char* name, auto f) { return Part { name, [f] (ColumnRaster& x) { f (x); }, [f] (plain::ColumnRaster& x) { f (x); } }; };
    const juce::Colour ink (0xffe9e2d6);
    const std::vector<Part> parts {
        { "nothing", [] (ColumnRaster&) {}, [] (plain::ColumnRaster&) {} },
        both ("body, even", [&] (auto& x) { x.body (wave, floor, ink, 0.17f, 30.0f, 0.035f, 323.0f, whole); }),
        both ("body, fading ends", [&] (auto& x) { x.body (wave, floor, ink, 0.17f, 30.0f, 0.035f, 323.0f, faded); }),
        both ("body, uneven", [&] (auto& x) { x.body (wave, floor, ink, 0.17f, 30.0f, 0.035f, 323.0f, uneven); }),
        both ("line, thin", [&] (auto& x) { x.line (wave, 0.7f, ink, 0.2f, whole); }),
        both ("line, clear", [&] (auto& x) { x.line (wave, 1.5f, ink, 1.0f, whole); }),
        both ("line, level", [&] (auto& x) { x.line (hanging, 0.7f, ink, 0.2f, whole); }),
        both ("glow", [&] (auto& x) { x.glow (hanging, 4.0f, 4.0f, ink, 0.28f, whole); }) };
    constexpr int rounds = 200;
    auto time = [] (auto&& f) { const auto t = work(); for (int i = 0; i < rounds; ++i) f(); return (work() - t) / rounds; };
    double emptyNow = 0.0, emptyBefore = 0.0;
    for (const auto& p : parts)
    {
        double a = time ([&] { now.ground ({ 1.0f }); now.moving (0.0f, 333.0f); p.a (now); now.end(); });
        double b = time ([&] { ground (before); p.b (before); });
        if (&p == &parts.front()) { emptyNow = a; emptyBefore = b; } else { a -= emptyNow; b -= emptyBefore; }
        std::cout << "  " << juce::String (p.name).paddedRight (' ', 20) << juce::String (b, 0).paddedLeft (' ', 6) << " plain   " << juce::String (a, 0).paddedLeft (' ', 6) << " now\n";
    }

    // the small pictures on the cards
    StAgProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    test::designState (p);
    p.applyPendingChanges();
    CardFeed feed (p);
    for (int i = 0; i < 60; ++i) { test::runGuitar (p, 2); feed.tick (1024.0 / 48000.0); }
    for (int m = 0; m < kNumModules; ++m)
    {
        Miniature mini (p, feed, (ModuleId) m);
        mini.setSize (62, 75);
        for (int i = 0; i < 4; ++i) mini.tick (0.03, true);
        juce::Image image (juce::Image::ARGB, 124, 150, true);
        auto paint = [&] { juce::Graphics g (image); g.addTransform (juce::AffineTransform::scale (2.0f)); mini.paint (g); };
        paint();
        paint();
        std::cout << "  " << juce::String (moduleName ((ModuleId) m)).paddedRight (' ', 20) << juce::String (time (paint), 0).paddedLeft (' ', 6) << "\n";
    }
}
