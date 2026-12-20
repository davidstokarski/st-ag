#pragma once
#include "Common.h"

namespace stag
{

/** What the window shows, shared by its parts: the open card, the EQ's tab and band, the mic in hand. Kept in uiState, so it
    comes back with the session; never part of a preset. Message thread only. Listeners are told after a change. */
class ViewState : public juce::ChangeBroadcaster
{
public:
    explicit ViewState (StAgProcessor& p) : proc (p) {}

    ModuleId openCard() const           { return (ModuleId) get ("card", (int) ModuleId::eq, kNumModules - 1); }
    void setOpenCard (ModuleId m)       { set ("card", (int) m); }
    /** true: the effects; false: the virtual mics. Mic'd up there are no virtual mics, so the effects are shown. */
    bool showsEffects() const           { return ! proc.isPluggedIn() || get ("view", 0, 1) == 0; }
    void showEffects (bool b)           { set ("view", b ? 0 : 1); }
    int mic() const                     { return get ("mic", 0, numMics - 1); }
    void setMic (int m)                 { set ("mic", m); }

    /** The EQ tile: Profile or Manual. It only chooses what is shown; both EQs apply. */
    bool profileTab() const             { return get ("eqTab", 1, 1) == 0; }
    void setProfileTab (bool b)         { set ("eqTab", b ? 0 : 1); }
    /** The selected band, or -1 (also when its slot isn't used any more). */
    int band() const
    {
        const int b = (int) proc.uiState.getProperty ("eqBand", -1);
        return juce::isPositiveAndBelow (b, limits::numBands) && isOn (proc, ids::band (b, "used")) ? b : -1;
    }
    void setBand (int b)                { set ("eqBand", b); }

private:
    StAgProcessor& proc;
    int get (const char* key, int fallback, int most) const { return juce::jlimit (0, most, (int) proc.uiState.getProperty (key, fallback)); }
    void set (const char* key, int v)
    {
        if (proc.uiState.hasProperty (key) && (int) proc.uiState.getProperty (key) == v) return;
        proc.uiState.setProperty (key, v, nullptr);
        sendChangeMessage();
    }
};

} // namespace stag
