/*
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "XiaomiFingerprint.h"

#include <android-base/logging.h>

namespace aidl {
namespace vendor {
namespace xiaomi {
namespace hardware {
namespace fingerprintextension {

// Known from HyperOS: cmd 20 carries the network type (FingerprintNetworkTypeListener).
ndk::ScopedAStatus XiaomiFingerprint::extCmd(int32_t cmd, int32_t param, int32_t* _aidl_return) {
    LOG(INFO) << "IXiaomiFingerprint.extCmd(" << cmd << ", " << param << ")";
    *_aidl_return = 0;
    return ndk::ScopedAStatus::ok();
}

}  // namespace fingerprintextension
}  // namespace hardware
}  // namespace xiaomi
}  // namespace vendor
}  // namespace aidl
