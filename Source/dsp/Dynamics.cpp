#include "Dynamics.h"

namespace stag
{

void Compress::prepare (double sampleRate) { fs = sampleRate; }
void Compress::reset() noexcept {}
void Compress::process (float* const*, int, const CompressParams&) noexcept {}
float Compress::thresholdDb (const CompressParams&) noexcept { return 0.0f; }
float Compress::staticGainDb (const CompressParams&, float) noexcept { return 0.0f; }
float Compress::makeUpDb (const CompressParams&) noexcept { return 0.0f; }
float Compress::attackMs (const CompressParams&) noexcept { return 10.0f; }
float Compress::releaseMs (const CompressParams&) noexcept { return 150.0f; }
float Compress::bandGainDb (int) const noexcept { return 0.0f; }

void Limiter::prepare (double sampleRate) { fs = sampleRate; }
void Limiter::reset() noexcept {}
void Limiter::process (float* const*, int, bool, float) noexcept {}

} // namespace stag
