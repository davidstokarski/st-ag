#include "Profile.h"

namespace stag
{

void Profile::prepare (double sampleRate) { fs = sampleRate; }
void Profile::reset() noexcept {}
void Profile::process (float* const*, int, const ProfileParams&) noexcept {}
ProfileCurve Profile::listening() const noexcept { return measured(); }
void Profile::setMeasured (const ProfileCurve& c) noexcept { for (size_t i = 0; i < c.size(); ++i) curve[i].store (c[i]); known.store (true); }
void Profile::clearMeasured() noexcept { known.store (false); }
ProfileCurve Profile::measured() const noexcept { ProfileCurve c; for (size_t i = 0; i < c.size(); ++i) c[i] = curve[i].load(); return c; }
float Profile::targetDb (int, float) noexcept { return 0.0f; }
float Profile::rawDb (const ProfileCurve&, int, float) noexcept { return 0.0f; }
float Profile::appliedDb (const ProfileCurve&, bool, const ProfileParams&, float) noexcept { return 0.0f; }

} // namespace stag
