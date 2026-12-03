/*
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * HyOS990: vendor.xiaomi.hardware.fingerprintextension.IXiaomiFingerprint/default, the extension
 * HyperOS talks to next to IFingerprint (the nezha mfp-daemon serves both). The Samsung library
 * has no equivalent of the Xiaomi commands, so they are accepted and logged.
 */
#pragma once

#include <aidl/vendor/xiaomi/hardware/fingerprintextension/BnXiaomiFingerprint.h>

namespace aidl {
namespace vendor {
namespace xiaomi {
namespace hardware {
namespace fingerprintextension {

class XiaomiFingerprint : public BnXiaomiFingerprint {
  public:
    ndk::ScopedAStatus extCmd(int32_t cmd, int32_t param, int32_t* _aidl_return) override;
};

}  // namespace fingerprintextension
}  // namespace hardware
}  // namespace xiaomi
}  // namespace vendor
}  // namespace aidl
