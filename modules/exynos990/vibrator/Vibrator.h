/*
 * Copyright (C) 2021-2026 The LineageOS Project
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * HyOS990 vibrator HAL for the Cirrus CS40L25 behind the Samsung cs40l2x timed_output driver
 * (Galaxy S20 family). Structure and the timed_output nodes come from the LineageOS Samsung
 * vibrator HAL (hardware/samsung aidl/vibrator); HyOS990 adds the whole wavetable: every AOSP
 * effect, the HyperOS effect ids, composition through the driver playback queue, and an effect
 * table read from /vendor/etc/hyos_haptics.conf.
 */
#pragma once

#include <aidl/android/hardware/vibrator/BnVibrator.h>

#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace aidl {
namespace android {
namespace hardware {
namespace vibrator {

struct Wave {
    int index{0};   // cs40l2x wavetable index (cp_trigger_index)
    int scale{100}; // percent, 1..100
    int ms{0};      // waveform duration from cp_trigger_duration
};

class Vibrator : public BnVibrator {
  public:
    explicit Vibrator(const std::string& config = "/vendor/etc/hyos_haptics.conf");
    ndk::ScopedAStatus getCapabilities(int32_t* _aidl_return) override;
    ndk::ScopedAStatus off() override;
    ndk::ScopedAStatus on(int32_t timeoutMs,
                          const std::shared_ptr<IVibratorCallback>& callback) override;
    ndk::ScopedAStatus perform(Effect effect, EffectStrength strength,
                               const std::shared_ptr<IVibratorCallback>& callback,
                               int32_t* _aidl_return) override;
    ndk::ScopedAStatus getSupportedEffects(std::vector<Effect>* _aidl_return) override;
    ndk::ScopedAStatus setAmplitude(float amplitude) override;
    ndk::ScopedAStatus setExternalControl(bool enabled) override;
    ndk::ScopedAStatus getCompositionDelayMax(int32_t* _aidl_return) override;
    ndk::ScopedAStatus getCompositionSizeMax(int32_t* _aidl_return) override;
    ndk::ScopedAStatus getSupportedPrimitives(
            std::vector<CompositePrimitive>* _aidl_return) override;
    ndk::ScopedAStatus getPrimitiveDuration(CompositePrimitive primitive,
                                            int32_t* _aidl_return) override;
    ndk::ScopedAStatus compose(const std::vector<CompositeEffect>& composite,
                               const std::shared_ptr<IVibratorCallback>& callback) override;
    ndk::ScopedAStatus getSupportedAlwaysOnEffects(std::vector<Effect>* _aidl_return) override;
    ndk::ScopedAStatus alwaysOnEnable(int32_t id, Effect effect, EffectStrength strength) override;
    ndk::ScopedAStatus alwaysOnDisable(int32_t id) override;
    ndk::ScopedAStatus getResonantFrequency(float* _aidl_return) override;
    ndk::ScopedAStatus getQFactor(float* _aidl_return) override;
    ndk::ScopedAStatus getFrequencyResolution(float* _aidl_return) override;
    ndk::ScopedAStatus getFrequencyMinimum(float* _aidl_return) override;
    ndk::ScopedAStatus getBandwidthAmplitudeMap(std::vector<float>* _aidl_return) override;
    ndk::ScopedAStatus getPwlePrimitiveDurationMax(int32_t* _aidl_return) override;
    ndk::ScopedAStatus getPwleCompositionSizeMax(int32_t* _aidl_return) override;
    ndk::ScopedAStatus getSupportedBraking(std::vector<Braking>* _aidl_return) override;
    ndk::ScopedAStatus composePwle(const std::vector<PrimitivePwle>& composite,
                                   const std::shared_ptr<IVibratorCallback>& callback) override;

    // HyOS990 IVibratorExt (VibratorExt.h). setExtStop: how to stop a dynamic effect before a
    // framework vibration. The hints scale every vibration until cleared with a negative value.
    void setExtStop(std::function<void()> stop);
    void setAmplitudeHint(int reason, float amplitude);
    void setEffectStrength(int effect, float strength);
    // Dynamic effect playback, intensities in percent: a click picked by sharpness (returns its
    // duration, 0 when none was played), continuous vibration, its intensity, off.
    int extTap(int sharpness, int intensityPercent);
    bool extContinuous(int ms, int intensityPercent);
    bool extIntensity(int intensityPercent);
    void extOff();

  private:
    void loadConfig(const std::string& path);
    int waveDurationMs(int index);
    bool resolve(Wave* wave);
    ndk::ScopedAStatus play(int index, int intensity, int ms);
    static void notifyLater(const std::shared_ptr<IVibratorCallback>& callback, int ms);
    void stopExt();     // not with mMutex held: it waits for the dynamic effect thread
    float hintScale();  // caller holds mMutex

    std::function<void()> mExtStop;
    std::map<int, float> mAmplitudeHints;  // IVibratorExt reason -> scale
    std::map<int, float> mEffectScale;     // effect id -> scale (configStrengthForEffect)
    std::mutex mMutex;
    int mNumWaves{0};
    float mAmplitude{1.0f};
    bool mExternalControl{false};
    std::map<int, Wave> mEffects;                    // AOSP/HyperOS effect id -> wave
    std::map<CompositePrimitive, Wave> mPrimitives;  // AOSP primitive -> wave
    std::map<EffectStrength, int> mStrength{        // percent of the full intensity
            {EffectStrength::LIGHT, 55}, {EffectStrength::MEDIUM, 80}, {EffectStrength::STRONG, 100}};
};

}  // namespace vibrator
}  // namespace hardware
}  // namespace android
}  // namespace aidl
