/*
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host test of HePattern.cpp (tests/test_vibrator_he.sh): arrays laid out as
 * android.os.DynamicEffect.encapsulate() builds them, in both layouts, and broken ones.
 */
#include "../HePattern.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

using hyos::haptics::HeEffect;
using hyos::haptics::parseDynamicEffect;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

std::vector<int32_t> withLength(std::vector<int32_t> body) {
    body.insert(body.begin(), static_cast<int32_t>(body.size() + 1));
    return body;
}

}  // namespace

int main() {
    // HE patterns: version 1, global 80/50, two patterns; a transient and a continuous with a curve.
    std::vector<int32_t> he = withLength({
            1, 80, 50,
            2, 0, 0, 2,
            0, 0, 1,
            0x1001, 5, 1, 0, 100, 90, 20,
            1, 500, 1,
            0x1000, 12, 2, 100, 60, 10, 400, 2, 0, 50, 10, 400, 100, 10,
    });
    HeEffect effect;
    std::string why;
    check(parseDynamicEffect(he, &effect, &why), "HE patterns parse");
    check(effect.events.size() == 2, "HE: two events");
    if (effect.events.size() == 2) {
        check(!effect.events[0].continuous && effect.events[0].startMs == 0 && effect.events[0].sharpness == 90,
              "HE: transient at 0, sharpness 90");
        check(effect.events[1].continuous && effect.events[1].startMs == 600 && effect.events[1].durationMs == 400,
              "HE: continuous at 500 + 100 for 400 ms");
        check(effect.intensityAt(effect.events[0], 0) == 80, "HE: transient intensity 100 x global 80");
        // Curve 50 % at 0 and 100 % at 400 ms: halfway gives 75 %, times 60, times global 80.
        check(effect.intensityAt(effect.events[1], 800) == 60 * 75 / 100 * 80 / 100, "HE: curve interpolation");
        check(effect.durationMs() == 1000, "HE: duration");
    }

    // Primitives: global intensity 0 (unset), a global intensity curve, a transient and a continuous.
    std::vector<int32_t> prim = withLength({
            0, 0, 0,
            1, 0, 0, 2, 0, 100, 1000, 50,
            2,
            0, 0, 70, 80, 0, 0,
            1, 200, 100, 20, 300, 1, 1, 0, 1, 0, 30,
    });
    effect = HeEffect();
    why.clear();
    check(parseDynamicEffect(prim, &effect, &why), "primitives parse");
    check(effect.events.size() == 2 && effect.globalIntensity == 100, "primitives: two events, global unset");
    if (effect.events.size() == 2) {
        check(!effect.events[0].continuous && effect.events[0].intensity == 70, "primitives: transient 70");
        check(effect.events[1].continuous && effect.events[1].durationMs == 300 &&
                      effect.events[1].intensityCurve.empty(),
              "primitives: continuous 300 ms, sharpness curve ignored");
        check(effect.intensityAt(effect.events[1], 500) == 100 * 75 / 100, "primitives: global curve at 500 ms");
    }

    // Broken arrays are refused.
    std::vector<int32_t> badLength = he;
    badLength[0] += 1;
    check(!parseDynamicEffect(badLength, &effect, &why), "wrong length refused");
    std::vector<int32_t> badType = he;
    badType[11] = 0x1234;
    check(!parseDynamicEffect(badType, &effect, &why), "unknown event type refused");
    check(!parseDynamicEffect(std::vector<int32_t>{3, 1, 2}, &effect, &why), "too short refused");
    std::vector<int32_t> truncated(he.begin(), he.end() - 3);
    truncated[0] = static_cast<int32_t>(truncated.size());
    check(!parseDynamicEffect(truncated, &effect, &why), "truncated curve refused");

    if (failures) return EXIT_FAILURE;
    std::printf("OK: dynamic effect layouts (HE patterns, primitives) parsed, broken arrays refused\n");
    return EXIT_SUCCESS;
}
