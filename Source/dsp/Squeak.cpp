#include "Squeak.h"

namespace stag
{

void Squeak::prepare (double sampleRate) { fs = sampleRate; }
void Squeak::reset() noexcept {}
void Squeak::process (float* const*, int, const SqueakParams&) noexcept {}
float Squeak::responseDb (float) const noexcept { return 0.0f; }

} // namespace stag
