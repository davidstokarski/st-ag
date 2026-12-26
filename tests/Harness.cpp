#include "Harness.h"
#include <st_shell/testing/st_load.h>
#include "Guitar.h"
#if JUCE_MAC
 #include <filesystem>
 #include <unistd.h>
#endif
#if ! JUCE_WINDOWS
 #include <time.h>
#endif

void printPictureCost();                 // DisplayTests.cpp

namespace test
{
namespace
{
    struct S { juce::String name; std::function<void()> run; };
    struct J { juce::String name; std::function<void (StAgProcessor&)> setup; std::function<void (StAgEditor&)> afterOpen; float scale; int ticks; MakeView make; };
    std::vector<S>& suites() { static std::vector<S> v; return v; }
    std::vector<J>& shots()  { static std::vector<J> v; return v; }
    int passed = 0, failed = 0, skips = 0;
    juce::File shotDir;
    juce::String shotFilter;
}

void check (bool ok, const juce::String& what)
{
    if (ok) { ++passed; return; }
    ++failed;
    std::cout << "  FAILED: " << what << std::endl;
}

bool homeIsScratch()
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFileName().startsWith ("st-ag-tests-");
   #else
    return juce::SystemStats::getEnvironmentVariable ("CI", {}).isNotEmpty();   // a throw-away machine
   #endif
}

Suite::Suite (const char* name, std::function<void()> run) { suites().push_back ({ name, std::move (run) }); }
Shot::Shot (const char* name, std::function<void (StAgProcessor&)> setup, std::function<void (StAgEditor&)> afterOpen, float scale, int ticks)
{
    shots().push_back ({ name, std::move (setup), std::move (afterOpen), scale, ticks, {} });
}
ViewShot::ViewShot (const char* name, std::function<void (StAgProcessor&)> setup, MakeView make, int ticks)
{
    shots().push_back ({ name, std::move (setup), {}, 1.0f, ticks, std::move (make) });
}

void set (StAgProcessor& p, const juce::String& id, float v) { auto& prm = p.param (id); prm.setValueNotifyingHost (prm.convertTo0to1 (v)); }
void setBand (StAgProcessor& p, int b, const juce::String& suffix, float v) { set (p, stag::ids::band (b, "used"), 1.0f); set (p, stag::ids::band (b, suffix), v); }

void designState (StAgProcessor& p)
{
    using namespace stag;
    const std::pair<juce::String, float> values[] = {
        { ids::micsOn, 1 }, { ids::micsBlend, 68 }, { ids::noiseAmount, 60 }, { ids::squeakAmount, 45 }, { ids::bodyAmount, 55 }, { ids::profileTarget, 3 },
        { ids::compAmount, 40 }, { ids::satDrive, 18 }, { ids::widenWidth, 35 }, { ids::chorusMix, 20 }, { ids::delayOn, 1 }, { ids::delayMix, 12 },
        { ids::reverbOn, 1 }, { ids::reverbMix, 28 }, { ids::limiter, -0.5f } };
    for (auto& [id, v] : values) set (p, id, v);
    struct B { int shape; float hz, gain, q; };
    const B bands[] = { { 2, 72, 0, 0.8f }, { 0, 128, 2.2f, 1.4f }, { 0, 430, -2.4f, 1.2f }, { 0, 2700, 3.4f, 1.1f }, { 3, 11000, 1.6f, 0.7f } };
    for (int i = 0; i < 5; ++i)
    {
        setBand (p, i, "shape", (float) bands[i].shape);  setBand (p, i, "freq", bands[i].hz);
        setBand (p, i, "gain", bands[i].gain);            setBand (p, i, "q", bands[i].q);
    }
    setBand (p, 3, "dyn_range", -5.0f);  setBand (p, 3, "depth", 35.0f);
    p.uiState.setProperty ("card", (int) ModuleId::eq, nullptr);
    p.uiState.setProperty ("eqTab", 1, nullptr);
    p.uiState.setProperty ("eqBand", 3, nullptr);
    ProfileCurve heard;                                  // a pickup: thick low mids, little air
    for (int b = 0; b < profilebands::count; ++b)
    {
        const double o = std::log2 (profilebands::freq (b) / 1000.0);
        heard[(size_t) b] = (float) (-30.0 - 3.2 * o + 6.0 * std::exp (-std::pow ((o + 2.4) / 0.8, 2.0)) - (o > 1.5 ? 2.5 * (o - 1.5) : 0.0));
    }
    juce::StringArray text;
    for (auto v : heard) text.add (juce::String (v, 2));
    p.uiState.setProperty ("eqAnalysis", text.joinIntoString (" "), nullptr);
    p.getEngine().eq.profile.setMeasured (heard);
}

void runGuitar (StAgProcessor& p, int blocks, int blockSize)
{
    static TestGuitar guitar;
    juce::AudioBuffer<float> b (juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), blockSize);
    juce::MidiBuffer midi;
    for (int k = 0; k < blocks; ++k)
    {
        guitar.render (b, p.getSampleRateOrDefault());
        p.processBlock (b, midi);
    }
}

//==============================================================================
namespace
{
    struct Snapshots : juce::Timer
    {
        std::unique_ptr<StAgProcessor> p;
        std::unique_ptr<juce::Component> ed;
        size_t index = 0;
        int ticks = 0;
        bool opened = false;

        void timerCallback() override
        {
            auto& jobs = shots();
            while (ed == nullptr && index < jobs.size() && shotFilter.isNotEmpty() && ! jobs[index].name.contains (shotFilter)) ++index;
            if (index >= jobs.size()) { stopTimer(); juce::JUCEApplicationBase::quit(); return; }
            auto& j = jobs[index];
            if (ed == nullptr)
            {
                p = std::make_unique<StAgProcessor>();
                p->setPlayConfigDetails (2, 2, 48000.0, 512);
                p->prepareToPlay (48000.0, 512);
                if (j.setup) j.setup (*p);
                p->applyPendingChanges();
                runGuitar (*p, 200);
                if (j.make) ed = j.make (*p);
                else
                {
                    ed.reset (p->createEditor());
                    ed->setSize (juce::roundToInt ((float) StAgEditor::designWidth * j.scale), juce::roundToInt ((float) StAgEditor::designHeight * j.scale));
                    dynamic_cast<StAgEditor&> (*ed).driveFramesManually();       // the same picture in every run
                }
                ticks = 0;
                opened = false;
            }
            runGuitar (*p, 2);
            if (auto* e = dynamic_cast<StAgEditor*> (ed.get())) e->stepFrame (1024.0 / 48000.0);
            if (! opened && ticks > 6) { if (j.afterOpen) j.afterOpen (dynamic_cast<StAgEditor&> (*ed)); opened = true; }
            // drawn a few times over: what is kept from one frame to the next is in the picture as well
            if (++ticks > j.ticks - 5 && ticks <= j.ticks) ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
            if (ticks > j.ticks)
            {
                auto file = shotDir.getChildFile (j.name + ".png");
                file.deleteFile();
                juce::FileOutputStream out (file);
                juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), out);
                std::cout << "wrote " << file.getFullPathName() << std::endl;
                ed.reset();
                p.reset();
                ++index;
            }
        }
    };

    struct SnapshotApp : juce::JUCEApplicationBase
    {
        std::unique_ptr<Snapshots> s;
        const juce::String getApplicationName() override { return "StAgSnapshots"; }
        const juce::String getApplicationVersion() override { return "1"; }
        bool moreThanOneInstanceAllowed() override { return true; }
        void initialise (const juce::String&) override { shotDir.createDirectory(); s = std::make_unique<Snapshots>(); s->startTimer (4); }
        void shutdown() override { s.reset(); }
        void anotherInstanceStarted (const juce::String&) override {}
        void systemRequestedQuit() override { quit(); }
        void suspended() override {}
        void resumed() override {}
        void unhandledException (const std::exception*, const juce::String&, int) override {}
    };
    juce::JUCEApplicationBase* createApp() { return new SnapshotApp(); }

    Shot design ("01_design", designState);
    Shot empty  ("02_empty", {});
    Shot presets ("03_presets", designState, [] (StAgEditor& e) { e.openPresets(); });
    // the window made smaller and larger
    void openCard (StAgProcessor& p, stag::ModuleId m) { designState (p); p.uiState.setProperty ("card", (int) m, nullptr); }
    Shot small75       ("size_75_eq", designState, {}, 0.75f);
    Shot small75comp   ("size_75_compress", [] (StAgProcessor& p) { openCard (p, stag::ModuleId::compress); }, {}, 0.75f, 240);
    Shot small75reverb ("size_75_reverb", [] (StAgProcessor& p) { openCard (p, stag::ModuleId::reverb); }, {}, 0.75f);
    Shot small75mics   ("size_75_mics", [] (StAgProcessor& p) { designState (p); p.uiState.setProperty ("view", 1, nullptr); }, {}, 0.75f);
    Shot size87        ("size_87_eq", designState, {}, 0.87f);
    Shot size120       ("size_120_body", [] (StAgProcessor& p) { openCard (p, stag::ModuleId::body); }, {}, 1.2f);
}

static int run (int argc, char** argv)
{
    const juce::StringArray args (argv + 1, argc - 1);
    auto value = [&args] (const char* key) { const int i = args.indexOf (key); return i >= 0 && i + 1 < args.size() ? args[i + 1] : juce::String(); };

    if (args.contains ("--list")) { for (auto& s : suites()) std::cout << s.name << "\n"; return 0; }
    if (args.contains ("--snapshot"))
    {
        shotDir = juce::File::getCurrentWorkingDirectory().getChildFile (value ("--snapshot"));
        shotFilter = value ("--shot");
        juce::JUCEApplicationBase::createInstance = &createApp;
        return st::runTestApp (argc, argv);
    }

    juce::ScopedJuceInitialiser_GUI gui;
    if (args.contains ("--picture-cost")) { printPictureCost(); return 0; }
    if (args.contains ("--load"))       // processor time while it plays, as a DAW's meter shows it (options: st_load.h)
    {
        StAgProcessor p;
        // every view somebody leaves open; `--page <name>` measures one of them silent as well
        std::vector<std::pair<juce::String, std::function<void()>>> pages;
        auto page = [&] (const char* name, int view, int card, int eqTab)
        {
            pages.push_back ({ name, [&p, view, card, eqTab] { p.uiState.setProperty ("view", view, nullptr); p.uiState.setProperty ("card", card, nullptr); p.uiState.setProperty ("eqTab", eqTab, nullptr); } });
        };
        page ("eq", 0, (int) stag::ModuleId::eq, 1);
        page ("eq profile", 0, (int) stag::ModuleId::eq, 0);
        page ("compressor", 0, (int) stag::ModuleId::compress, 1);
        page ("reverb", 0, (int) stag::ModuleId::reverb, 1);
        page ("mics", 1, (int) stag::ModuleId::eq, 1);
        const auto wanted = value ("--page");
        for (auto& [name, open] : pages) if (name == wanted) open();
        if (args.contains ("--presets-open"))
        {
            p.setPlayConfigDetails (2, 2, 48000.0, 512);
            p.prepareToPlay (48000.0, 512);
            st::LoadTest load (p);
            load.prepareEditor = [] (juce::AudioProcessorEditor& e) { if (auto* editor = dynamic_cast<StAgEditor*> (&e)) editor->openPresets(); };
            load.run ("presets open, playing", true, true);
            load.run ("presets open, silent", true, false);
            load.close();
            return 0;
        }
        return st::runLoadTool (p, args, wanted.isEmpty() ? pages : decltype (pages)());
    }
    const auto only = juce::StringArray::fromTokens (value ("--only"), ",", "");
    int ran = 0;
    for (auto& s : suites())
    {
        bool wanted = only.isEmpty();
        for (auto& o : only) wanted = wanted || s.name.containsIgnoreCase (o);
        if (! wanted) continue;
        ++ran;
        const int f0 = failed, p0 = passed;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        std::cout << s.name << std::endl;
        s.run();
        std::cout << "  " << (failed == f0 ? "ok" : "FAILED") << " (" << (passed - p0) << " passed, " << (failed - f0) << " failed, "
                  << juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, 2) << " s)" << std::endl;
    }
    std::cout << (failed == 0 && ran > 0 ? "ALL PASSED" : "FAILED") << " (" << ran << " suites, " << passed << " checks, " << failed << " failures"
              << (skips > 0 ? ", " + juce::String (skips) + " SKIPPED" : juce::String()) << ")" << std::endl;
    return failed == 0 && ran > 0 ? 0 : 1;
}

double threadMs()
{
   #if JUCE_WINDOWS
    return juce::Time::getMillisecondCounterHiRes();
   #else
    timespec t {};
    clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);
    return 1000.0 * (double) t.tv_sec + 1.0e-6 * (double) t.tv_nsec;
   #endif
}
}

int main (int argc, char** argv)
{
   #if JUCE_MAC
    // Presets and shared settings live in the home folder, and the system does not go by HOME: without this the tests would
    // read (and write) the user's own. Must come before anything asks for the folder.
    const auto home = std::filesystem::temp_directory_path() / ("st-ag-tests-" + std::to_string (getpid()));
    std::filesystem::create_directories (home / "Library");
    setenv ("CFFIXED_USER_HOME", home.c_str(), 1);
    const int result = test::run (argc, argv);
    std::error_code ignored;
    std::filesystem::remove_all (home, ignored);
    return result;
   #else
    return test::run (argc, argv);
   #endif

}
