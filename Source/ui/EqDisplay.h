#pragma once
#include "EqActions.h"
#include "ColumnRaster.h"

namespace stag
{

/** The EQ over the whole width of the window: spectrum before and after, the profile as a purple layer, and the manual bands on
    top of it. The warm white line is the sum of both, what is heard. See docs/design/1A to 1D.

    While another card is open the same display carries that effect's own picture: the EQ steps back.

    Bands placed on one side (left / right, mid / side) make two lines out of the sum, one per side; the line of the selected
    band is the bright one. */
class EqDisplay : public juce::Component, public juce::TooltipClient
{
public:
    EqDisplay (StAgProcessor&, ViewState&);
    ~EqDisplay() override;
    /** Covered by the cards at the bottom: the part of the display that stays free for bands and curves. */
    void setFreeHeight (int h) { freeHeight = h; resized(); }
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void resized() override;
    bool hitTest (int, int y) override { return y < freeHeight; }
    juce::String getTooltip() override;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    // For the tests and snapshots
    float xForHz (float hz) const noexcept;
    float hzForX (float x) const noexcept;
    float yForDb (float db) const noexcept;
    float dbForY (float y) const noexcept;
    /** The bright line at a frequency (dB), and the profile's share of it. */
    float heardDb (float hz) const noexcept;
    float profileDb (float hz) const noexcept;
    juce::Point<float> handle (int band) const noexcept;
    int bandAt (juce::Point<float>) const;
    /** The marker of the selected band's dynamic range; outside of the display when there is none. */
    juce::Point<float> rangeMarker() const noexcept;
    juce::String getHint() const { return hintText; }
    ModuleId shownEffect() const noexcept { return effect; }
    void typeValue (int band, int field = 0);
    juce::TextEditor* getEntry() const noexcept { return entry.get(); }
    /** All that is kept from one frame to the next is made anew. */
    void forgetPictures();

private:
    using Columns = ColumnRaster::Columns;
    using Samples = std::vector<float>;                  // dB every `sampleStep` px across the display

    StAgProcessor& proc;
    ViewState& view;
    int freeHeight = 327;
    ColumnRaster raster;
    st::SpectrumAnalyzer before, after;

    // What the curves are made of. Everything is worked out only when what it depends on has changed.
    static constexpr float sampleStep = 3.0f;
    struct Band
    {
        BandParams params;
        bool known = false;
        float dynamics = 0.0f;                           // dB it adds right now
        st::Animated presence;                           // 0..1: switched on and off softly
        Samples still, live, far, spectral;              // without dynamics, right now, at the end of the range
    };
    std::array<Band, limits::numBands> bands;
    EngineSettings settings;
    float bandScale = -1.0f;
    double sampleRate = 0.0;
    Samples hz;                                          // the frequencies of the samples
    Samples applied, appliedTarget, match, heard, main, still, far, flat;
    std::array<Samples, 5> sums;                         // one per placement
    std::array<bool, 5> sumShown {};
    int mainSum = 0;
    ProfileParams profile;
    ProfileCurve measured {};
    bool measuredKnown = false, profileKnown = false, curvesChanged = true;
    int selected = -1;

    // What is shown, eased
    st::Animated front, profileTab, profileIn, matchIn, listenIn, eqOn, areaIn, effectIn, effectOn, hintIn;
    ModuleId effect = ModuleId::eq;                      // whose picture is there besides the EQ (eq = none)
    Samples effectDb, scratchDb;
    std::array<float, 4> effectMarks {};                  // its borders (Hz), and what stands at its mark
    float noiseFloor = -120.0f;                           // learned by De-Noise, eased
    float listenOffset = 0.0f;
    bool listenPlaced = false;

    // Compress: its level over time
    st::HistoryReader history;
    st::SmoothScroll scroll;
    st::LevelHistory::Frame lastLevel { -60.0f, -60.0f, 0.0f };    // the newest level that can be told from the one before, and since when
    int64_t levelSince = 0;
    bool levelsStill = false;
    static constexpr double levelSeconds = 6.0;           // how far back it looks
    struct Moment { float in = 0.0f, out = 0.0f, gain = 0.0f; };
    std::vector<Moment> moments, slopes;
    Columns levelIn, levelOut, levelGain, levelAcross, gainAcross;

    Columns a, b, c, across, everywhere, bottomLine;     // scratch

    // The curves column by column: worked out when they have changed, not for every frame
    std::array<Columns, 5> sumY;
    Columns afterY, beforeY, matchY, profileY, stillY, farY, rangeTop, rangeLow, rangePart, rangeDots, effectY;
    bool curvesMoved = true, layerMoved = true, effectMoved = true, rangePlaced = false;
    float curvesCount = 0.0f;                            // another number whenever one of them was placed again
    std::array<float, 3> placedFor {};                   // the columns they were worked out for
    std::vector<float> frontKey (bool sumOnly) const;
    void placeCurves();
    struct ProfileLight { float tab = 0.0f, there = 0.0f, raw = 0.0f; };       // on its own tab, the curve, what it was made from
    ProfileLight profileLight() const;
    float highestPoint (float levels, bool withHistory) const;

    int numSamples() const noexcept { return (int) hz.size(); }
    float sampleAt (const Samples&, float x) const noexcept;
    bool updateCurves (double dt);
    void catchUp();
    /** all: something changed that may lie anywhere. moves: only what lies in the moving part of the picture. */
    struct Changes { bool all = false, moves = false; };
    Changes updateEffect (double dt);
    bool levelsRest (int fresh);
    void addUp();
    void toColumns (const Samples& db, Columns& y) const;
    void toColumns (const Samples& db, Columns& y, float lowest, float highest) const;
    float lineBottom() const noexcept { return (float) freeHeight - 3.0f; }
    /** The open card begins a little above the end of the free height. */
    float handleBottom() const noexcept { return (float) freeHeight - 35.0f; }
    float tall() const noexcept { return (float) freeHeight + 6.0f; }

    // the picture
    void render();
    void renderGrid (float levels);
    void readSpectrum (const st::SpectrumAnalyzer&, Columns& y) const;
    void renderSpectrum (float strength, float beforeStrength);
    void renderProfile();
    void renderListening();
    void renderSum();
    void renderEffect();
    void renderGain (float strength);
    void renderEdge (float lowHz, float highHz, float strength);
    void renderLevels (float strength, bool withHistory);
    bool sampleHistory();
    float levelY (float db) const noexcept { return juce::jmap (juce::jlimit (-60.0f, 0.0f, db), -60.0f, 0.0f, (float) freeHeight - 14.0f, 34.0f); }
    /** Where the learned noise lies: on the scale of the spectrum, above the floor. */
    float noiseY() const noexcept { return juce::jlimit (60.0f, (float) freeHeight - 12.0f, juce::jmap (noiseFloor, -84.0f, -14.0f, (float) freeHeight + 1.0f, 44.0f)); }
    void refresh();
    void repaintMoving (bool handlesToo);
    int unseen = 0;                                      // pictures in a row that nobody has drawn

    // on top of it
    StillPicture frequencies, gains;
    std::array<StillPicture, 2> edgeNames;
    std::array<StillPicture, limits::numBands> handlePictures;
    juce::Rectangle<int> handlesAt;                      // as they were drawn last
    juce::Rectangle<int> handleArea() const;
    void paintScales (juce::Graphics&);
    void paintHandles (juce::Graphics&);
    void paintRange (juce::Graphics&);
    void paintEffectMarks (juce::Graphics&);
    void paintReadout (juce::Graphics&);
    void paintHint (juce::Graphics&);

    // the mouse
    enum class Drag { none, fresh, band, range };
    Drag drag = Drag::none;
    int hover = -1, dragged = -1, pendingToggle = -1;
    bool hoverRange = false, axisFree = true, axisX = true, axisY = true, dragSplitsStep = true;
    juce::Point<float> pressed;
    st::PointerTrail trail;
    BandParams start;
    juce::RangedAudioParameter* held[3] {};
    void hold (int band, std::initializer_list<const char*> suffixes);
    void letGo();
    void setHeld (int band, const char* suffix, float plain);
    void beginBandDrag (int band, bool newStep);
    void dragBand (const juce::MouseEvent&, juce::Point<float> way);
    float scaleOfGains() const noexcept { return juce::jmax (0.1f, settings.eq.scale); }
    void say (const juce::String&, juce::Point<float>);

    st::WheelTurn wheelTurn;
    int wheelBand = -1;                                  // what the wheel turns, also when its handle moves away: for a moment its
    double wheelLeft = 0.0;                              // values are told

    juce::String hintText;
    juce::Point<float> hintAt;
    double hintLeft = 0.0;

    std::unique_ptr<juce::TextEditor> entry, retired;
    int entryBand = -1, entryField = 0;
    juce::String entryShown;                   // the text it began with: left as it is, it changes nothing
    void commitEntry (bool apply, bool next);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EqDisplay)
};

} // namespace stag
