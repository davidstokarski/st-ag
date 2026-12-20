#include "VirtualMics.h"
#include "GuitarSound.h"

namespace stag
{

struct VirtualMics::Impl {};
VirtualMics::VirtualMics() : impl (std::make_unique<Impl>()) {}
VirtualMics::~VirtualMics() = default;
void VirtualMics::prepare (double, const MicsParams&) {}
void VirtualMics::reset() noexcept {}
void VirtualMics::setOffline (bool) noexcept {}
void VirtualMics::process (float* const*, int, const MicsParams&) noexcept {}

float VirtualMics::modelDb (MicModel model, float hz) noexcept { return sound::micDb (model, hz); }
float VirtualMics::placedDb (const MicParams& p, float hz) noexcept { return sound::PlacedTone (p).db (hz); }
float VirtualMics::offsetMs (const MicsParams& p) noexcept
{
    // between the mics; with only one of them on, between that mic and the pickup
    const float a = p.mics[0].on ? sound::pathCm (p.mics[0]) : 0.0f, b = p.mics[1].on ? sound::pathCm (p.mics[1]) : 0.0f;
    return std::abs (a - b) / sound::cmPerMs;
}

} // namespace stag
