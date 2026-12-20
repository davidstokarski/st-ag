#include "Color.h"

namespace stag
{

void Saturate::prepare (double sampleRate) { fs = sampleRate; }
void Saturate::reset() noexcept {}
void Saturate::process (float* const*, int, const SaturateParams&) noexcept {}
float Saturate::shape (SatType, float, float x) noexcept { return x; }

void Widen::prepare (double sampleRate) { fs = sampleRate; }
void Widen::reset() noexcept {}
void Widen::process (float* const*, int, const WidenParams&) noexcept {}

} // namespace stag
