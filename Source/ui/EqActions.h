#pragma once
#include "Controls.h"
#include "ViewState.h"

namespace stag
{

/** One undo step with a name. Whatever was still waiting to be written into the undo history goes into the step before it,
    whatever happens while this exists goes into its own. */
struct EqStep
{
    EqStep (StAgProcessor&, const juce::String& name);
    ~EqStep();
    StAgProcessor& proc;
    JUCE_DECLARE_NON_COPYABLE (EqStep)
};

/** The wheel stays with what it turns until the pointer is this far (px) from where the turn began: a hand on a wheel is never quite still. */
constexpr float wheelStays = 4.0f;

/** What can be done with the bands of the manual EQ, for the display, the tile and their menus alike. Every action is one undo step. */
namespace eqbands
{
    /** The range (dB) a band begins with when it becomes dynamic: small, to be pulled further. */
    constexpr float newRangeDb = -1.0f;

    struct New { Shape shape = Shape::bell; float hz = 1000.0f, gain = 0.0f, q = 1.0f; int slope = 1; };

    int count (const StAgProcessor&);
    /** The next free slot, or -1 when all eight are in use. */
    int nextFree (const StAgProcessor&);
    /** The used bands from low to high. */
    juce::Array<int> inOrder (const StAgProcessor&);

    inline bool isCut (Shape s) noexcept { return s == Shape::lowCut || s == Shape::highCut; }
    /** The band a place in the display asks for: a low cut at the far left, shelves near the ends, a bell elsewhere. */
    New forPlace (float hz, float gainDb);

    /** Sets a value of a band without a gesture of its own (inside an EqStep). */
    void set (StAgProcessor&, int band, const juce::String& suffix, float plain);
    /** Adds and selects a band, and shows it: the EQ card with its Manual tab. Returns its slot, or -1 when none is free. */
    int add (StAgProcessor&, ViewState&, const New&);
    void remove (StAgProcessor&, int band);
    /** Two bands out of one, for left and right or mid and side. False when none is free or the band isn't stereo. */
    bool split (StAgProcessor&, ViewState&, int band, bool midSide);
    bool canSplit (const StAgProcessor&, int band);
    void toggle (StAgProcessor&, int band);
    /** Turns a boost into the same cut and back. Nothing for shapes without a gain. */
    void invertGain (StAgProcessor&, int band);
    /** Selects a band and shows it. */
    void show (ViewState&, int band);

    /** The height of a cut's handle (dB at its corner, which is its resonance), and back. */
    float cutDb (float q, int slope) noexcept;
    float qForCutDb (float db) noexcept;

    juce::Path shapeGlyph (Shape, juce::Rectangle<float>);
    /** Two rings for stereo, a letter in a ring for the others. */
    void paintPlacement (juce::Graphics&, Placement, juce::Point<float> centre, juce::Colour);

    juce::PopupMenu shapeMenu (StAgProcessor&, int band, bool withSlope);
    juce::PopupMenu slopeMenu (StAgProcessor&, int band);
    juce::PopupMenu placementMenu (StAgProcessor&, int band);
    juce::PopupMenu splitMenu (StAgProcessor&, ViewState&, int band);
    /** Everything about a band: shape, slope, placement, dynamics, split, delete. `type` opens the field for a value. */
    juce::PopupMenu bandMenu (StAgProcessor&, ViewState&, int band, std::function<void()> type);
}

} // namespace stag
