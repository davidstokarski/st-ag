#pragma once
#include "Controls.h"
#include "ViewState.h"

namespace stag
{

/** The strip under the header: input meter and gain | source toggle and the Virtual Mics card | guitar | tuner | limiter |
    output. See docs/design/1A and 1E. */
class TopStrip : public juce::Component
{
public:
    static constexpr int height = 94;
    TopStrip (StAgProcessor&, ViewState&);
    void tick (double dt);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    StAgProcessor& proc;
    ViewState& view;
};

/** Slim tray at the bottom: Bypass, latency, tempo. */
class Footer : public juce::Component, private juce::Timer
{
public:
    static constexpr int height = 32;
    explicit Footer (StAgProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    StAgProcessor& proc;
    void timerCallback() override {}
};

} // namespace stag
