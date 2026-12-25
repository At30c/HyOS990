/*
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * hyos_vibrator_ext_probe: device test of the HyOS990 IVibratorExt, reached as HyperOS reaches it,
 * through the extension of the IVibrator binder. Run as root on the phone:
 *   hyos_vibrator_ext_probe taps|ramp|mixed|loop|hint|stop
 *   hyos_vibrator_ext_probe raw LOOP INTERVAL VALUE...   (VALUE... without the length field)
 * Samples: taps (crisp, middle and soft clicks), ramp (one second of continuous vibration rising
 * from 10 % to 100 %), mixed (continuous vibration with two clicks over it), loop (the taps three
 * times, 300 ms apart), hint (a strong CLICK at full scale, then with setAmplitudeExt 0.3).
 */
#include <aidl/android/hardware/vibrator/IVibrator.h>
#include <aidl/vendor/hardware/vibratorfeature/IVibratorExt.h>
#include <android/binder_manager.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

using ::aidl::android::hardware::vibrator::Effect;
using ::aidl::android::hardware::vibrator::EffectStrength;
using ::aidl::android::hardware::vibrator::IVibrator;
using ::aidl::vendor::hardware::vibratorfeature::IVibratorExt;

namespace {

std::vector<int32_t> withLength(std::vector<int32_t> body) {
    body.insert(body.begin(), static_cast<int32_t>(body.size() + 1));
    return body;
}

// Primitives layout: three clicks of falling sharpness.
std::vector<int32_t> taps() {
    return withLength({0, 100, 0, 0, 3,
                       0, 0, 100, 90, 0, 0,
                       0, 350, 100, 50, 0, 0,
                       0, 700, 100, 10, 0, 0});
}

// HE patterns layout: one continuous event, intensity curve 10 % to 100 % over 1000 ms.
std::vector<int32_t> ramp() {
    return withLength({1, 100, 50, 2, 0, 0, 1,
                       0, 0, 1,
                       0x1000, 12, 1, 0, 100, 50, 1000, 2, 0, 10, 50, 1000, 100, 50});
}

std::vector<int32_t> mixed() {
    return withLength({0, 100, 0, 0, 3,
                       1, 0, 60, 30, 800, 0,
                       0, 200, 100, 90, 0, 0,
                       0, 500, 100, 90, 0, 0});
}

bool play(const std::shared_ptr<IVibratorExt>& ext, const std::vector<int32_t>& data, int loop, int interval,
          int waitMs) {
    auto status = ext->play(data, loop, interval, -1);
    if (!status.isOk()) {
        std::fprintf(stderr, "play: %s\n", status.getDescription().c_str());
        return false;
    }
    usleep(static_cast<useconds_t>(waitMs) * 1000);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s taps|ramp|mixed|loop|hint|stop | raw LOOP INTERVAL VALUE...\n", argv[0]);
        return 2;
    }
    ndk::SpAIBinder binder(AServiceManager_checkService("android.hardware.vibrator.IVibrator/default"));
    if (binder.get() == nullptr) {
        std::fprintf(stderr, "IVibrator/default not found\n");
        return 1;
    }
    AIBinder* extBinder = nullptr;
    if (AIBinder_getExtension(binder.get(), &extBinder) != STATUS_OK || extBinder == nullptr) {
        std::fprintf(stderr, "the vibrator HAL has no extension\n");
        return 1;
    }
    std::shared_ptr<IVibratorExt> ext = IVibratorExt::fromBinder(ndk::SpAIBinder(extBinder));
    std::shared_ptr<IVibrator> vibrator = IVibrator::fromBinder(binder);
    int32_t version = 0;
    ext->getInterfaceVersion(&version);
    std::printf("IVibratorExt version %d\n", version);

    std::string what = argv[1];
    bool ok = true;
    if (what == "taps") {
        ok = play(ext, taps(), 1, 0, 1000);
    } else if (what == "ramp") {
        ok = play(ext, ramp(), 1, 0, 1300);
    } else if (what == "mixed") {
        ok = play(ext, mixed(), 1, 0, 1100);
    } else if (what == "loop") {
        ok = play(ext, taps(), 3, 300, 3500);
    } else if (what == "hint") {
        int32_t ms = 0;
        vibrator->perform(Effect::CLICK, EffectStrength::STRONG, nullptr, &ms);
        usleep(600 * 1000);
        ext->setAmplitudeExt(0.3f, 4);
        vibrator->perform(Effect::CLICK, EffectStrength::STRONG, nullptr, &ms);
        usleep(600 * 1000);
        ext->setAmplitudeExt(-1.0f, 4);
    } else if (what == "stop") {
        ext->stop();
    } else if (what == "raw" && argc >= 5) {
        std::vector<int32_t> body;
        for (int i = 4; i < argc; ++i) body.push_back(static_cast<int32_t>(strtol(argv[i], nullptr, 0)));
        ok = play(ext, withLength(body), atoi(argv[2]), atoi(argv[3]), 3000);
    } else {
        std::fprintf(stderr, "unknown sample %s\n", what.c_str());
        return 2;
    }
    std::printf("%s: %s\n", what.c_str(), ok ? "done" : "failed");
    return ok ? 0 : 1;
}
