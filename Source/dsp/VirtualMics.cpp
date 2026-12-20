#include "VirtualMics.h"

namespace stag
{

struct VirtualMics::Impl {};
VirtualMics::VirtualMics() : impl (std::make_unique<Impl>()) {}
VirtualMics::~VirtualMics() = default;
void VirtualMics::prepare (double, const MicsParams&) {}
void VirtualMics::reset() noexcept {}
void VirtualMics::setOffline (bool) noexcept {}
void VirtualMics::process (float* const*, int, const MicsParams&) noexcept {}
float VirtualMics::modelDb (MicModel, float) noexcept { return 0.0f; }
float VirtualMics::placedDb (const MicParams&, float) noexcept { return 0.0f; }
float VirtualMics::offsetMs (const MicsParams&) noexcept { return 0.0f; }

} // namespace stag
