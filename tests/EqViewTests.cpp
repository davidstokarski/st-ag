#include "Harness.h"
#include <ui/EqTile.h>

using namespace stag;

namespace
{
StAgProcessor& procOf (StAgEditor& e) { return dynamic_cast<StAgProcessor&> (*e.getAudioProcessor()); }

/** The design without its analysis. */
void notAnalyzed (StAgProcessor& p)
{
    test::designState (p);
    p.clearAnalysis();
    p.uiState.setProperty ("eqTab", 0, nullptr);
}

void otherCard (StAgProcessor& p, ModuleId m)
{
    test::designState (p);
    p.uiState.setProperty ("card", (int) m, nullptr);
}

void eightBands (StAgProcessor& p)
{
    test::designState (p);
    struct B { Shape shape; float hz, gain, q; Placement place; };
    const B more[] = { { Shape::notch, 620.0f, 0.0f, 4.0f, Placement::stereo }, { Shape::bell, 5400.0f, -4.5f, 2.5f, Placement::side }, { Shape::highCut, 15000.0f, 0.0f, 0.71f, Placement::stereo } };
    for (int i = 0; i < 3; ++i)
    {
        test::setBand (p, 5 + i, "shape", (float) more[i].shape);  test::setBand (p, 5 + i, "freq", more[i].hz);
        test::setBand (p, 5 + i, "gain", more[i].gain);            test::setBand (p, 5 + i, "q", more[i].q);
        test::setBand (p, 5 + i, "place", (float) more[i].place);
    }
    p.uiState.setProperty ("eqBand", 6, nullptr);
}

//==============================================================================
test::Shot manual    ("eq_1A_manual", [] (StAgProcessor& p) { test::designState (p); test::setBand (p, 3, "dyn_spectral", 1.0f); });
test::Shot before    ("eq_1B_analyze", notAnalyzed);
test::Shot listening ("eq_1C_listening", notAnalyzed, [] (StAgEditor& e) { procOf (e).startAnalysis(); test::runGuitar (procOf (e), 480); }, 1.0f, 110);
test::Shot profile   ("eq_1D_profile", [] (StAgProcessor& p) { test::designState (p); p.uiState.setProperty ("eqTab", 0, nullptr); });
test::Shot noBand    ("eq_2A_no_band", [] (StAgProcessor& p) { test::designState (p); p.uiState.setProperty ("eqBand", -1, nullptr); });
test::Shot cut       ("eq_2B_cut", [] (StAgProcessor& p) { test::designState (p); p.uiState.setProperty ("eqBand", 0, nullptr); });
test::Shot eight     ("eq_2C_eight", eightBands);
test::Shot layersOff ("eq_2D_profile_off", [] (StAgProcessor& p) { test::designState (p); test::set (p, ids::profileOn, 0.0f); test::setBand (p, 4, "on", 0.0f); });
test::Shot silence   ("eq_2E_first_open", [] (StAgProcessor& p) { p.uiState.setProperty ("card", (int) ModuleId::eq, nullptr); });
test::Shot cardNoise    ("eq_3A_denoise",  [] (StAgProcessor& p) { otherCard (p, ModuleId::deNoise); });
test::Shot cardSqueak   ("eq_3B_squeak",   [] (StAgProcessor& p) { otherCard (p, ModuleId::squeak); });
test::Shot cardBody     ("eq_3C_body",     [] (StAgProcessor& p) { otherCard (p, ModuleId::body); });
test::Shot cardCompress ("eq_3D_compress", [] (StAgProcessor& p) { otherCard (p, ModuleId::compress); }, {}, 1.0f, 240);
test::Shot cardSaturate ("eq_3E_saturate", [] (StAgProcessor& p) { otherCard (p, ModuleId::saturate); });
test::Shot cardWiden    ("eq_3F_widen",    [] (StAgProcessor& p) { otherCard (p, ModuleId::widen); });
test::Shot cardChorus   ("eq_3G_chorus",   [] (StAgProcessor& p) { otherCard (p, ModuleId::chorus); test::set (p, ids::chorusOn, 1.0f); });
test::Shot cardDelay    ("eq_3H_delay",    [] (StAgProcessor& p) { otherCard (p, ModuleId::delay); });
test::Shot cardReverb   ("eq_3I_reverb",   [] (StAgProcessor& p) { otherCard (p, ModuleId::reverb); });
}
