/*
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * HyOS990 implementation of the Xiaomi vibrator extension vendor.hardware.vibratorfeature.IVibratorExt
 * (aidl/), attached to the IVibrator binder (AIBinder_setExtension) so that HyperOS's
 * VibratorManagerServiceImpl finds it through getExtension():
 *   play(data, loop, interval, amplitude)  a dynamic effect (HePattern.h) played on the CS40L25:
 *                                          transient events as wavetable clicks picked by sharpness,
 *                                          continuous events as continuous vibration whose intensity
 *                                          follows the curves every 25 ms; frequency is not
 *                                          controllable on this chip. loop plays, interval ms apart.
 *   pause, stop, seekTo                    playback control (seekTo restarts a playing effect there)
 *   setAmplitudeExt(amplitude, reason)     a scale for every vibration until cleared with -1
 *                                          (HyperOS: reason 4 while recording, 3 at critical battery)
 *   configStrengthForEffect(effect, s)     a scale for one effect id until cleared with -1
 *                                          (HyperOS: effect 7, the WeType keyboard typing strength)
 *   setUsageExt(usage)                     the usage of the next vibration (logged only)
 */
#pragma once

#include <aidl/vendor/hardware/vibratorfeature/BnVibratorExt.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "HePattern.h"
#include "Vibrator.h"

namespace aidl {
namespace vendor {
namespace hardware {
namespace vibratorfeature {

class VibratorExt : public BnVibratorExt {
  public:
    explicit VibratorExt(std::shared_ptr<::aidl::android::hardware::vibrator::Vibrator> vibrator);
    ~VibratorExt() override;

    ndk::ScopedAStatus play(const std::vector<int32_t>& data, int32_t loop, int64_t interval,
                            int32_t amplitude) override;
    ndk::ScopedAStatus pause() override;
    ndk::ScopedAStatus stop() override;
    ndk::ScopedAStatus seekTo(int64_t positionMs) override;
    ndk::ScopedAStatus setAmplitudeExt(float amplitude, int32_t reason) override;
    ndk::ScopedAStatus configStrengthForEffect(int32_t effect, float strength) override;
    ndk::ScopedAStatus setUsageExt(int32_t usage) override;

    // Stops a dynamic effect: before a framework vibration, and from stop/pause.
    void stopPlayback();

  private:
    void start(int startMs);  // caller holds mLock and has stopped the previous playback
    void run(uint64_t generation, int startMs);
    bool sleepUntil(uint64_t generation, std::chrono::steady_clock::time_point when);

    std::shared_ptr<::aidl::android::hardware::vibrator::Vibrator> mVibrator;
    std::mutex mLock;
    std::condition_variable mWake;
    std::thread mThread;
    uint64_t mGeneration{0};
    bool mPlaying{false};
    hyos::haptics::HeEffect mEffect;
    int mLoops{1};
    int mIntervalMs{0};
    int mScalePercent{100};
    int mOriginMs{0};  // effect time at mStarted (after a seek)
    std::chrono::steady_clock::time_point mStarted;
};

}  // namespace vibratorfeature
}  // namespace hardware
}  // namespace vendor
}  // namespace aidl
