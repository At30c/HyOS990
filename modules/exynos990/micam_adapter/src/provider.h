// HyOS990: MIVI provider of the Exynos adapter: the Samsung camera HAL3 module seen as
// micam::IMicamProvider/IMicamDevice (plan step 3: camera list, characteristics, vendor tags,
// torch and status callbacks; the sessions are in session.cpp). By At30c, GPL-3.0-or-later.
#pragma once

#include <memory>

#include "micam_adapter/abi.h"

namespace hyos::micam {

// Loads the configuration and the Samsung module; with no usable module the provider lists no
// camera (the null adapter of step 2).
std::shared_ptr<::micam::IMicamProvider> createProvider();

}  // namespace hyos::micam
