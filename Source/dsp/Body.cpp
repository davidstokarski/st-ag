#include "Body.h"

namespace stag
{

void Body::prepare (double sampleRate) { fs = sampleRate; }
void Body::reset() noexcept {}
void Body::process (float* const*, int, const BodyParams&) noexcept {}
float Body::responseDb (const BodyParams&, double, float) noexcept { return 0.0f; }

} // namespace stag
