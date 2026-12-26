#pragma once
#include <PluginProcessor.h>
#include <PluginEditor.h>
#include <st_shell/testing/st_test_app.h>
#include <iostream>

// Suites and snapshot jobs register themselves from any tests/*.cpp:
//   static test::Suite s ("engine flat", [] { test::check (ok, "what"); });
//   static test::Shot  t ("01_design", [] (StAgProcessor& p) { test::designState (p); });
// StAgPluginTests                       runs every suite
//   --list                              prints suite names
//   --only <text>[,<text>...]           suites whose name contains a text
//   --snapshot <dir> [--shot <text>]    renders the editor states to PNG (2x)
//   --picture-cost                      what the parts of the moving pictures cost
namespace test
{
void check (bool ok, const juce::String& what);       // prints failures, counts both
/** True when presets and settings written by the tests cannot end up among the user's own (always on macOS). */
bool homeIsScratch();
struct Suite { Suite (const char* name, std::function<void()> run); };
struct Shot
{
    /** setup: before the window opens. afterOpen: a moment later, with the window. scale: of the window. */
    Shot (const char* name, std::function<void (StAgProcessor&)> setup, std::function<void (StAgEditor&)> afterOpen = {}, float scale = 1.0f, int ticks = 60);
};
/** A picture of something else than the window (already sized by `make`), over the same running music. */
using MakeView = std::function<std::unique_ptr<juce::Component> (StAgProcessor&)>;
struct ViewShot { ViewShot (const char* name, std::function<void (StAgProcessor&)> setup, MakeView make, int ticks = 60); };

void set (StAgProcessor&, const juce::String& id, float plainValue);
/** A band of the manual EQ, in use. */
void setBand (StAgProcessor&, int band, const juce::String& suffix, float plainValue);
/** The sound and the view of the approved design (docs/design/1A). */
void designState (StAgProcessor&);
/** Plays `blocks` blocks of the test guitar (tests/Guitar.h) through the plug-in (continues between calls). */
void runGuitar (StAgProcessor&, int blocks, int blockSize = 512);
/** Milliseconds of work of this thread, for timing drawing: what other programs on the machine do doesn't count (clock time on Windows). */
double threadMs();
}
