#include "Space.h"

namespace stag
{

void Chorus::prepare (double sampleRate) { fs = sampleRate; }
void Chorus::reset() noexcept {}
void Chorus::process (float* const*, int, const ChorusParams&) noexcept {}

void Delay::prepare (double sampleRate) { fs = sampleRate; }
void Delay::reset() noexcept {}
void Delay::process (float* const*, int, const DelayParams&) noexcept {}

void Reverb::prepare (double sampleRate) { fs = sampleRate; }
void Reverb::reset() noexcept {}
void Reverb::process (float* const*, int, const ReverbParams&) noexcept {}

} // namespace stag
