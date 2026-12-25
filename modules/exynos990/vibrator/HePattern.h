/*
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * HyperOS dynamic effects (android.os.DynamicEffect of miui-framework.jar) as IVibratorExt.play()
 * receives them: the int[] of DynamicEffect.encapsulate(), read from that code. Both layouts start
 * with the array length and the effect's version, global intensity and global sharpness:
 *
 *   HE patterns (sys.haptic.dynamiceffect.richtap.version 2.0, effects made from HE JSON):
 *     [len, 1, gI, gS, 2, a, b, patternCount, pattern...]
 *     pattern:    [index, startMs, eventCount, event...]
 *     transient:  [0x1001, 5, vibId, startMs, intensity, frequency, durationMs]
 *     continuous: [0x1000, 6 + 3n, vibId, startMs, intensity, frequency, durationMs, n, (ms, intensity, frequency) * n]
 *     (an event starts at its pattern start plus its own start; curve times are from the event start)
 *
 *   Primitives (version 1.0, the default and the one nezha uses; effects built with addPrimitive):
 *     [len, version, gI, gS, curveCount, curve..., effectCount, effect...]
 *     curve:  [type (0 intensity, 1 sharpness), startMs, n, (ms, value) * n]
 *     effect: [type (0 transient, 1 continuous), startMs, intensity, sharpness, durationMs, curveCount, curve...]
 *
 * Intensities, sharpness, frequencies and curve values are 0..100; curve values scale the intensity.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hyos {
namespace haptics {

struct CurvePoint {
    int ms{0};       // from the start of what the curve belongs to
    int value{100};  // percent
};

struct HeEvent {
    bool continuous{false};
    int startMs{0};    // from the start of the effect
    int durationMs{0};
    int intensity{0};  // 0..100
    int sharpness{0};  // 0..100 (HE frequency or primitive sharpness)
    std::vector<CurvePoint> intensityCurve;  // times from the event start
};

struct HeEffect {
    int globalIntensity{100};
    std::vector<CurvePoint> globalIntensityCurve;  // times from the effect start
    std::vector<HeEvent> events;                   // sorted by start
    int durationMs() const;
    // Intensity of event e at time ms of the effect, 0..100, with the global intensity and curve.
    int intensityAt(const HeEvent& e, int ms) const;
};

// Reads the encapsulated array; false (and the reason) when it is neither layout.
bool parseDynamicEffect(const std::vector<int32_t>& data, HeEffect* out, std::string* why);

}  // namespace haptics
}  // namespace hyos
