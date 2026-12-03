/*
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * HyOS990: the properties of the LineageOS fingerprint.sysprop (same names and types), read with
 * __system_property_get. The sysprop_library of the LineageOS HAL needs Soong; this NDK build has
 * no sysprop generator.
 */
#pragma once

#include <sys/system_properties.h>

#include <cstdlib>
#include <optional>
#include <string>

namespace android {
namespace fingerprint {
namespace samsung {
namespace FingerprintHalProperties {

inline std::optional<std::string> get(const char* name) {
    char value[PROP_VALUE_MAX] = {};
    if (__system_property_get(name, value) <= 0) return std::nullopt;
    return std::string(value);
}

inline std::optional<bool> getBool(const char* name) {
    auto value = get(name);
    if (!value) return std::nullopt;
    if (*value == "1" || *value == "true" || *value == "y" || *value == "yes" || *value == "on")
        return true;
    if (*value == "0" || *value == "false" || *value == "n" || *value == "no" || *value == "off")
        return false;
    return std::nullopt;
}

inline std::optional<int> getInt(const char* name) {
    auto value = get(name);
    if (!value || value->empty()) return std::nullopt;
    char* end = nullptr;
    long parsed = strtol(value->c_str(), &end, 10);
    if (!end || *end != '\0') return std::nullopt;
    return static_cast<int>(parsed);
}

inline std::optional<std::string> type() { return get("ro.vendor.fingerprint.type"); }
inline std::optional<int> max_enrollments_per_user() { return getInt("ro.vendor.fingerprint.max_enrollments"); }
inline std::optional<bool> supports_gestures() { return getBool("ro.vendor.fingerprint.supports_gestures"); }
inline std::optional<std::string> sensor_location() { return get("ro.vendor.fingerprint.sensor_location"); }
inline std::optional<bool> force_calibrate() { return getBool("ro.vendor.fingerprint.force_calibrate"); }
inline std::optional<bool> request_touch_event() { return getBool("ro.vendor.fingerprint.request_touch_event"); }
inline std::optional<bool> uses_percentage_samples() { return getBool("ro.vendor.fingerprint.uses_percentage_samples"); }
inline std::optional<bool> cancel_on_enroll_completion() { return getBool("ro.vendor.fingerprint.cancel_on_enroll_completion"); }
inline std::optional<int> screen_off_press_delay() { return getInt("ro.vendor.fingerprint.screen_off_press_delay"); }
inline std::optional<std::string> mask_brightness_path() { return get("ro.vendor.fingerprint.mask_brightness_path"); }
// HyOS990: forward the Samsung finger down/leave events as the Xiaomi vendor acquired codes
// (default on).
inline std::optional<bool> xiaomi_finger_events() { return getBool("ro.vendor.fingerprint.xiaomi_finger_events"); }
// HyOS990: sec_ts reader rectangle "left,top,right,bottom" (native pixels); unset: no TSP commands.
inline std::optional<std::string> tsp_fod_rect() { return get("ro.vendor.fingerprint.tsp_fod_rect"); }

}  // namespace FingerprintHalProperties
}  // namespace samsung
}  // namespace fingerprint
}  // namespace android
