#include "Details.h"
#include "EqTile.h"

namespace stag
{

//==============================================================================
ToggleField::ToggleField (StAgProcessor& p, const juce::String& id, const juce::String& name, const juce::String& off, const juce::String& on, const juce::String& tooltip)
    : ParameterControl (p.param (id), &p.undoManager), label (name), words { off, on }
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip (tooltip);
}

void ToggleField::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    auto r = getLocalBounds().toFloat();
    const bool on = normValue >= 0.5f, over = isMouseOver();
    style::paintLabel (g, label, r.withHeight ((float) FillSlider::labelHeight - 2.0f).withTrimmedLeft (1.0f), juce::Justification::centredLeft, over);
    auto bar = r.removeFromBottom ((float) FillSlider::barHeight);
    TogglePill::paintPill (g, bar.removeFromLeft ((float) TogglePill::pillWidth).withSizeKeepingCentre ((float) TogglePill::pillWidth, (float) TogglePill::pillHeight), on, over, colour);
    g.setFont (st::fonts::semibold (12.0f));
    g.setColour (on || over ? t.text : t.textFaint);
    g.drawFittedText (words[on ? 1 : 0], bar.withTrimmedLeft (6.5f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
}

void ToggleField::mouseUp (const juce::MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getPosition())) return;
    if (e.mods.isPopupMenu()) { showContextMenu ({}); return; }
    setNormalisedAsGesture (normValue < 0.5f ? 1.0f : 0.0f);
}

//==============================================================================
const char* amountLabel (ModuleId m)
{
    static const char* const all[] = { "Amount", "Amount", "Amount", "Scale", "Amount", "Drive", "Width", "Mix", "Mix", "Mix" };
    return m < ModuleId::count ? all[(size_t) m] : "";
}

const char* amountTooltip (ModuleId m)
{
    static const char* const all[] = {
        "De-Noise: how much of the hiss and hum behind the guitar goes",
        "Squeak: how far finger noise on the strings is turned down",
        "Body: brings back the resonance of the guitar's body that a pickup leaves out",
        "Scale: turns every gain of the manual EQ up or down together",
        "Compress: evens out loud and quiet. The level is made up as you turn it up.",
        "Drive: from a little warmth to audible saturation, at the same loudness",
        "Width: spreads the guitar between the speakers",
        "Mix: how much of the second, drifting guitar is blended in",
        "Mix: level of the echoes",
        "Mix: level of the room around the guitar" };
    return m < ModuleId::count ? all[(size_t) m] : "";
}

//==============================================================================
namespace
{
    constexpr int kPad = 10, kGap = 8, kPictureTop = 38, kPictureHeight = 103, kPicture = 116, kBlock = kPad + kPicture + 12;
    constexpr int kRows[] = { 48, 100, 152 };           // of the slider fields, names included
    constexpr int kFieldHeight = 42;                    // as on the closed cards: the main control stays where it was
    constexpr int kSmallPicture = 108, kSmallBlock = kPad + kSmallPicture + 12;        // in the two fullest cards

    /** A field in a row that is cut into equal parts. */
    juce::Rectangle<int> cell (int row, int x, int width, int index, int parts)
    {
        const float w = (float) (width - kGap * (parts - 1)) / (float) parts;
        const int x0 = x + juce::roundToInt ((w + (float) kGap) * (float) index), x1 = x + juce::roundToInt ((w + (float) kGap) * (float) index + w);
        return { x0, kRows[row], x1 - x0, kFieldHeight };
    }
}

int EffectDetail::widthOf (ModuleId m)
{
    static constexpr int block[] = { 112, 164, 112, 0, 164, 112, 0, 164, 231, 231 };
    if (m == ModuleId::eq) return EqTile::width;
    if (m == ModuleId::widen) return 2 * kPad + 3 * 86 + 2 * kGap;
    return (m == ModuleId::delay || m == ModuleId::reverb ? kSmallBlock : kBlock) + block[(size_t) m] + kPad;
}

template <typename T> T& EffectDetail::keep (std::unique_ptr<T> c, juce::Rectangle<int> r)
{
    auto& ref = *c;
    ref.setBounds (r);
    addAndMakeVisible (ref);
    controls.push_back (std::move (c));
    return ref;
}

void EffectDetail::slider (const juce::String& id, const char* label, const char* tooltip, juce::Rectangle<int> r)
{
    keep (std::make_unique<FillSlider> (proc, id, label, tooltip), r);
}

void EffectDetail::toggle (const juce::String& id, const char* label, const char* off, const char* on, const char* tooltip, bool live, juce::Rectangle<int> r)
{
    auto& t = keep (std::make_unique<ToggleField> (proc, id, label, off, on, tooltip), r);
    if (live) t.setColour (style::liveColour());
    t.setBufferedToImage (true);
}

void EffectDetail::types (const juce::String& id, juce::StringArray names, const char* tooltip, int x, int cellWidth)
{
    const int n = names.size();
    auto& row = keep (std::make_unique<ChoiceRow> (proc, id, juce::String(), std::move (names), tooltip), { x, 7, cellWidth * n, 22 });
    row.setColour (style::liveColour());
    row.setBufferedToImage (true);
}

EffectDetail::EffectDetail (StAgProcessor& p, const CardFeed& feed, ModuleId m) : proc (p), picture (p, feed, m)
{
    setInterceptsMouseClicks (true, true);
    setSize (widthOf (m), height);
    const bool full = m == ModuleId::delay || m == ModuleId::reverb;
    const int x = full ? kSmallBlock : kBlock, w = getWidth() - kPad - x;
    auto main = juce::Rectangle<int> (kPad, kRows[2], full ? kSmallPicture : kPicture, kFieldHeight);
    picture.setBounds (main.withY (kPictureTop).withHeight (kPictureHeight));
    picture.setBufferedToImage (true);
    addAndMakeVisible (picture);
    if (m == ModuleId::widen)
    {
        // the room between the speakers is wide: the picture gets the whole card, the three values stand below it
        picture.setBounds (kPad, kPictureTop, getWidth() - 2 * kPad, kPictureHeight);
        main = cell (2, kPad, getWidth() - 2 * kPad, 0, 3);
    }
    slider (moduleAmount (m), amountLabel (m), amountTooltip (m), main);
    switch (m)
    {
        case ModuleId::deNoise:
            slider (ids::noiseThreshold, "Threshold", "Threshold: what stays below this level counts as noise. It is the dashed line in the picture.", cell (0, x, w, 0, 1));
            slider (ids::noiseRelease, "Release", "Release: how slowly the noise is turned down after a note. Longer keeps the end of notes natural.", cell (1, x, w, 0, 1));
            toggle (ids::noiseListen, "Listen", "Off", "The noise", "Listen: plays only what is taken away", true, cell (2, x, w, 0, 1));
            break;
        case ModuleId::squeak:
            slider (ids::squeakSense, "Sensitivity", "Sensitivity: how easily a sound counts as a squeak", cell (0, x, w, 0, 1));
            slider (ids::squeakLow, "From", "From: squeaks are looked for above this frequency", cell (1, x, w, 0, 2));
            slider (ids::squeakHigh, "To", "To: squeaks are looked for below this frequency", cell (1, x, w, 1, 2));
            toggle (ids::squeakListen, "Listen", "Off", "The squeaks", "Listen: plays only what is taken away", true, cell (2, x, w, 0, 1));
            break;
        case ModuleId::body:
            slider (ids::bodySize, "Size", "Size: a smaller or larger body than the guitar chosen at the top. 50 % is that guitar.", cell (0, x, w, 0, 1));
            slider (ids::bodyWarmth, "Warmth", "Warmth: leans the body towards its deep or its bright resonances", cell (1, x, w, 0, 1));
            slider (ids::bodyBoom, "Tame boom", "Tame boom: holds back single notes that make the body boom", cell (2, x, w, 0, 1));
            break;
        case ModuleId::compress:
            types (ids::compType, { "Smooth", "Punch", "Multi" }, "Type: Smooth is slow and gentle, Punch is fast and firm, Multi works on lows, mids and highs on their own", 84, 56);
            slider (ids::compAttack, "Attack", "Attack: slower lets more of the pick through", cell (0, x, w, 0, 2));
            slider (ids::compRelease, "Release", "Release: how soon the level comes back after a loud note", cell (0, x, w, 1, 2));
            slider (ids::compLowCut, "Ignore below", "Ignore below: deep notes under this frequency don't set off the compressor", cell (1, x, w, 0, 1));
            slider (ids::compMix, "Mix", "Mix: blends the untouched guitar back in", cell (2, x, w, 0, 2));
            slider (ids::compOutput, "Output", "Output: level after the compressor", cell (2, x, w, 1, 2));
            break;
        case ModuleId::saturate:
            types (ids::satType, { "Tape", "Tube", "Edge" }, "Type: Tape is round and soft, Tube is warm, Edge is bright and firm", 80, 43);
            slider (ids::satLowCut, "Low cut", "Low cut: everything below stays clean", cell (0, x, w, 0, 1));
            slider (ids::satMix, "Mix", "Mix: blends the untouched guitar back in", cell (1, x, w, 0, 1));
            slider (ids::satOutput, "Output", "Output: level after the saturation", cell (2, x, w, 0, 1));
            break;
        case ModuleId::widen:
            types (ids::widenType, { "Natural", "Doubled" }, "Type: Natural spreads the guitar and leaves the sum of both sides as it was, Doubled adds a second take", 64, 66);
            slider (ids::widenTime, "Time", "Time: how far the two sides are apart", cell (2, kPad, getWidth() - 2 * kPad, 1, 3));
            slider (ids::widenLow, "Mono below", "Mono below: deep notes under this frequency stay in the middle", cell (2, kPad, getWidth() - 2 * kPad, 2, 3));
            break;
        case ModuleId::chorus:
            slider (ids::chorusRate, "Rate", "Rate: how fast the second guitar drifts", cell (0, x, w, 0, 1));
            slider (ids::chorusDepth, "Depth", "Depth: how far it drifts", cell (1, x, w, 0, 2));
            slider (ids::chorusWidth, "Width", "Width: how far left and right drift apart", cell (1, x, w, 1, 2));
            slider (ids::chorusLowCut, "Low cut", "Low cut: keeps deep notes out of the chorus", cell (2, x, w, 0, 2));
            slider (ids::chorusHighCut, "High cut", "High cut: makes the chorus darker", cell (2, x, w, 1, 2));
            break;
        case ModuleId::delay:
            types (ids::delayType, { "Clean", "Analog", "Tape" }, "Type: Clean repeats the note as it is, Analog gets darker with every echo, Tape drifts and saturates", 62, 52);
            slider (ids::delayTime, "Time", "Time between two echoes", cell (0, x, w, 0, 3));
            time = controls.back().get();
            keep (std::make_unique<ChoiceBox> (proc, ids::delayNote, "Note", "Note: time between two echoes, in the tempo of the song"), cell (0, x, w, 0, 3));
            note = controls.back().get();
            toggle (ids::delaySync, "Sync", "Off", "Tempo", "Sync: follows the tempo of the song", false, cell (0, x, w, 1, 3));
            toggle (ids::delayPingPong, "Ping-Pong", "Off", "On", "Ping-Pong: the echoes jump from side to side", false, cell (0, x, w, 2, 3));
            slider (ids::delayFeedback, "Feedback", "Feedback: how many echoes follow", cell (1, x, w, 0, 3));
            slider (ids::delayWidth, "Width", "Width: how far the echoes go to the sides", cell (1, x, w, 1, 3));
            slider (ids::delayMod, "Modulation", "Modulation: the echoes drift a little in pitch", cell (1, x, w, 2, 3));
            slider (ids::delayDuck, "Duck", "Duck: turns the echoes down while you play", cell (2, x, w, 0, 3));
            slider (ids::delayLowCut, "Low cut", "Low cut: keeps deep notes out of the echoes", cell (2, x, w, 1, 3));
            slider (ids::delayHighCut, "High cut", "High cut: makes the echoes darker", cell (2, x, w, 2, 3));
            break;
        case ModuleId::reverb:
            types (ids::reverbType, { "Room", "Plate", "Hall" }, "Type: Room is small and close, Plate is dense and bright, Hall is large and slow", 70, 50);
            slider (ids::reverbDecay, "Decay", "Decay: how long the room rings", cell (0, x, w, 0, 2));
            slider (ids::reverbPreDelay, "Pre-delay", "Pre-delay: the time before the room answers", cell (0, x, w, 1, 2));
            slider (ids::reverbSize, "Size", "Size: how large the room is", cell (1, x, w, 0, 3));
            slider (ids::reverbWidth, "Width", "Width: how far the room reaches to the sides", cell (1, x, w, 1, 3));
            slider (ids::reverbDuck, "Duck", "Duck: turns the room down while you play", cell (1, x, w, 2, 3));
            slider (ids::reverbLowCut, "Low cut", "Low cut: keeps deep notes out of the room", cell (2, x, w, 0, 2));
            slider (ids::reverbHighCut, "High cut", "High cut: makes the room darker", cell (2, x, w, 1, 2));
            break;
        case ModuleId::eq:                  // has a tile of its own
        case ModuleId::count:
        default: break;
    }
    tick (1.0, true);
}

void EffectDetail::tick (double dt, bool isLit)
{
    if (time != nullptr)
        if (const bool synced = isOn (proc, ids::delaySync); note->isVisible() != synced || time->isVisible() == synced)
        {
            note->setVisible (synced);
            time->setVisible (! synced);
        }
    if (isLit != lit)
    {
        // the types stay clear: they say what the effect is, not what it does
        lit = isLit;
        for (auto& c : controls) if (dynamic_cast<ChoiceRow*> (c.get()) == nullptr) c->setAlpha (lit ? 1.0f : 0.5f);
    }
    picture.tick (dt, lit);
}

} // namespace stag
