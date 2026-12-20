#include "Harness.h"
#include "Guitar.h"

using namespace stag;

namespace
{
/** STAG_MIC_DUMP=<folder>: the suite "mics: dump" writes curves (csv) and renders (wav) there to look at. */
juce::File dumpFolder()
{
    const auto path = juce::SystemStats::getEnvironmentVariable ("STAG_MIC_DUMP", {});
    return path.isEmpty() ? juce::File() : juce::File (path);
}
}

static test::Suite dump ("mics: dump", []
{
    const auto dir = dumpFolder();
    if (dir == juce::File()) return;
    dir.createDirectory();
    juce::String csv ("hz");
    for (int m = 0; m < (int) MicModel::count; ++m) csv << "," << micName ((MicModel) m);
    struct P { const char* name; float x, y, d, a; MicModel m; };
    const P places[] = { { "12th 24", 1.1f, -0.129f, 24, 15, MicModel::small84 }, { "body 40", 0.17f, 0.19f, 40, -10, MicModel::ribbon121 }, { "12th", 1.1f, 0, 24, 0, MicModel::small81 },
                         { "hole", 0.665f, 0, 24, 0, MicModel::small81 }, { "bridge", 0.256f, 0, 24, 0, MicModel::small81 }, { "lower bout", 0.17f, 0.22f, 24, 0, MicModel::small81 },
                         { "upper bout", 0.82f, 0.25f, 24, 0, MicModel::small81 }, { "neck", 1.6f, 0, 24, 0, MicModel::small81 }, { "behind", -0.14f, 0, 24, 0, MicModel::small81 },
                         { "12th 5", 1.1f, 0, 5, 0, MicModel::small81 }, { "12th 100", 1.1f, 0, 100, 0, MicModel::small81 }, { "12th 90deg", 1.1f, 0, 24, 90, MicModel::large87 }, { "hole 8", 0.665f, 0, 8, 0, MicModel::small81 } };
    for (auto& p : places) csv << "," << p.name;
    BodyParams b; b.amount = 1.0f;
    csv << ",body,body warm,body cold\n";
    for (int i = 0; i <= 200; ++i)
    {
        const float hz = 20.0f * std::pow (1000.0f, (float) i / 200.0f);
        csv << hz;
        for (int m = 0; m < (int) MicModel::count; ++m) csv << "," << VirtualMics::modelDb ((MicModel) m, hz);
        for (auto& p : places) { MicParams q; q.model = p.m; q.x = p.x; q.y = p.y; q.distanceCm = p.d; q.angle = p.a; csv << "," << VirtualMics::placedDb (q, hz); }
        for (float w : { 0.0f, 1.0f, -1.0f }) { b.warmth = w; csv << "," << Body::responseDb (b, 48000.0, hz); }
        csv << "\n";
    }
    dir.getChildFile ("curves.csv").replaceWithText (csv);
    std::cout << "  offset at the factory places: " << VirtualMics::offsetMs ([] { MicsParams p; p.mics[1].x = 0.17f; p.mics[1].y = 0.19f; p.mics[1].distanceCm = 40; return p; }()) << " ms" << std::endl;
});
