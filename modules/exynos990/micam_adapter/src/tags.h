// HyOS990: camera metadata tag names <-> ids for the MIVI adapter (AOSP tags from
// libcamera_metadata, vendor tags from the sections the core hands to
// IMicamProvider::overrideVendorTagSection). By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>
#include <vector>

#include "micam_adapter/abi.h"

namespace hyos::micam {

// Full name ("android.control.aeMode", "com.xiaomi.ext.capabilities.watermark.version") to tag.
bool tagFromName(const char* name, uint32_t* tag);

// Replaces the vendor tag table and installs it as the libcamera_metadata vendor ops of the
// process (the MTK adapter does the same in overrideVendorTagSection).
void setVendorSections(const std::vector<::micam::VendorTagSection>& sections);

}  // namespace hyos::micam
