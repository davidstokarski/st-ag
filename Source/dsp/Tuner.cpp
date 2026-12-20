#include "Tuner.h"

namespace stag
{

void Tuner::prepare (double sampleRate) { fs = sampleRate; }
void Tuner::reset() noexcept { note.store (-1); }
void Tuner::process (const float* const*, int, float) noexcept {}

} // namespace stag
