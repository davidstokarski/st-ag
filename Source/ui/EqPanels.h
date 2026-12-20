#pragma once
#include "EqControls.h"

namespace stag
{

/** The Manual tab: everything about the selected band, laid out as in docs/design/1A. */
class EqManualPanel : public juce::Component
{
public:
    EqManualPanel (StAgProcessor&, ViewState&);
    ~EqManualPanel() override;
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void resized() override;

    /** The controls of the selected band, null without one. They are made anew for every band. */
    struct Band
    {
        Band (StAgProcessor&, int band);
        int index;
        EqNumber frequency, q;
        EqScale scale;
        EqGainDial gain;
        EqSlopeDial slope;
        EqThreshold threshold;
        EqAuto automatic;
        EqDial attack, release, density, depth;
        EqButton dynamics, spectral, tilt, trigger, clear;
        EqChoice shape, placement;
        EqButton on, solo, split, remove;
    };
    Band* getBand() noexcept { return band.get(); }
    EqStepper& getStepper() noexcept { return stepper; }

private:
    StAgProcessor& proc;
    ViewState& view;
    EqStepper stepper;
    EqAmount amount;
    std::unique_ptr<Band> band;
    st::Animated gains, moving, dense;                  // 1: the shape has a gain, its dynamics do something, they are spectral
    bool soloLatched = false;

    void rebuild (int newBand);
    void update (double dt);
    void setSolo (bool);
};

/** The Profile tab: the analysis (docs/design/1B and 1C) and its result (1D). */
class EqProfilePanel : public juce::Component
{
public:
    EqProfilePanel (StAgProcessor&, ViewState&);
    ~EqProfilePanel() override;
    void tick (double dt);

    enum class Stage { before, listening, result };
    Stage getStage() const noexcept { return stage; }
    /** The text on the right of the progress bar: what to do while it listens. */
    juce::String getAdvice() const;

private:
    struct Start;
    struct Listen;
    struct Result;
    StAgProcessor& proc;
    Stage stage;
    std::unique_ptr<Start> start;
    std::unique_ptr<Listen> listen;
    std::unique_ptr<Result> result;
    std::array<st::Animated, 3> shown;
    Stage now() const;
    juce::Component& part (int) const;
};

} // namespace stag
