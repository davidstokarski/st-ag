#include "Eq.h"

namespace stag
{

struct Eq::Impl {};
Eq::Eq() : impl (std::make_unique<Impl>()) {}
Eq::~Eq() = default;
void Eq::prepare (double sampleRate, bool spectral) { fs = sampleRate; spectralOn = spectral; profile.prepare (fs); }
int Eq::latencySamples() const noexcept { return 0; }
void Eq::reset() noexcept { profile.reset(); }
void Eq::process (float* const* x, int n, const EqParams& p) noexcept { auto layer = p.profile; layer.on = layer.on && p.on; profile.process (x, n, layer); }
float Eq::bandDb (const BandParams&, float, float, double, float) noexcept { return 0.0f; }
float Eq::dynamicDb (int) const noexcept { return 0.0f; }
float Eq::spectralDb (int, float) const noexcept { return 0.0f; }
float Eq::detectorDb (int) const noexcept { return -100.0f; }
float Eq::thresholdDb (int) const noexcept { return -30.0f; }

} // namespace stag
