/*
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * See VibratorExt.h.
 */
#include "VibratorExt.h"

#include <android-base/logging.h>

#include <algorithm>

namespace aidl {
namespace vendor {
namespace hardware {
namespace vibratorfeature {

using ::aidl::android::hardware::vibrator::Vibrator;
using hyos::haptics::HeEffect;
using hyos::haptics::HeEvent;
using Clock = std::chrono::steady_clock;

namespace {

constexpr int kCurveStepMs = 25;     // intensity updates of a continuous event
constexpr int kMinContinuousMs = 20; // shorter remainders are not resumed after a click
constexpr int kMaxLoops = 100;
constexpr int kMaxIntervalMs = 10000;

struct Action {
    enum Kind { kTap, kBegin, kLevel } kind;
    int ms;         // effect time
    int event;      // index in HeEffect::events
    int value;      // intensity percent (kTap, kBegin, kLevel)
};

std::vector<Action> timeline(const HeEffect& effect) {
    std::vector<Action> actions;
    for (size_t i = 0; i < effect.events.size(); ++i) {
        const HeEvent& e = effect.events[i];
        int index = static_cast<int>(i);
        if (!e.continuous) {
            actions.push_back({Action::kTap, e.startMs, index, effect.intensityAt(e, e.startMs)});
            continue;
        }
        if (e.durationMs <= 0) continue;
        actions.push_back({Action::kBegin, e.startMs, index, effect.intensityAt(e, e.startMs)});
        bool curved = !e.intensityCurve.empty() || !effect.globalIntensityCurve.empty();
        for (int t = e.startMs + kCurveStepMs; curved && t < e.startMs + e.durationMs; t += kCurveStepMs)
            actions.push_back({Action::kLevel, t, index, effect.intensityAt(e, t)});
    }
    std::stable_sort(actions.begin(), actions.end(),
                     [](const Action& a, const Action& b) { return a.ms < b.ms; });
    return actions;
}

}  // namespace

VibratorExt::VibratorExt(std::shared_ptr<Vibrator> vibrator) : mVibrator(std::move(vibrator)) {}

VibratorExt::~VibratorExt() {
    stopPlayback();
}

void VibratorExt::stopPlayback() {
    std::thread old;
    bool wasPlaying;
    {
        std::lock_guard<std::mutex> lock(mLock);
        ++mGeneration;
        wasPlaying = mPlaying;
        mPlaying = false;
        old = std::move(mThread);
    }
    mWake.notify_all();
    if (old.joinable()) {
        if (old.get_id() == std::this_thread::get_id())
            old.detach();
        else
            old.join();
    }
    if (wasPlaying) mVibrator->extOff();
}

bool VibratorExt::sleepUntil(uint64_t generation, Clock::time_point when) {
    std::unique_lock<std::mutex> lock(mLock);
    mWake.wait_until(lock, when, [&] { return mGeneration != generation; });
    return mGeneration == generation;
}

// Caller holds mLock; the previous thread has been stopped.
void VibratorExt::start(int startMs) {
    mPlaying = true;
    mOriginMs = startMs;
    mStarted = Clock::now();
    uint64_t generation = mGeneration;
    mThread = std::thread([this, generation, startMs] { run(generation, startMs); });
}

void VibratorExt::run(uint64_t generation, int startMs) {
    HeEffect effect;
    int loops, intervalMs, scale;
    {
        std::lock_guard<std::mutex> lock(mLock);
        effect = mEffect;
        loops = mLoops;
        intervalMs = mIntervalMs;
        scale = mScalePercent;
    }
    const std::vector<Action> actions = timeline(effect);
    const int length = effect.durationMs();
    Clock::time_point base = Clock::now() - std::chrono::milliseconds(startMs);
    auto scaled = [scale](int percent) { return percent * scale / 100; };

    for (int loop = 0; loop < loops; ++loop) {
        int activeEvent = -1, activeEnd = 0, activeLevel = 0;
        int from = loop == 0 ? startMs : 0;
        for (const Action& a : actions) {
            const HeEvent& e = effect.events[a.event];
            int at = a.ms;
            if (at < from) {
                // A seek into a continuous event starts it where the seek lands.
                if (a.kind != Action::kBegin || e.startMs + e.durationMs <= from) continue;
                at = from;
            }
            if (!sleepUntil(generation, base + std::chrono::milliseconds(at))) return;
            switch (a.kind) {
                case Action::kTap: {
                    int level = scaled(a.value);
                    if (level <= 0) break;
                    int tapMs = mVibrator->extTap(e.sharpness, level);
                    // A click cuts a continuous event: the rest of it is played after the click.
                    if (activeEvent >= 0 && activeEnd - (at + tapMs) >= kMinContinuousMs) {
                        if (!sleepUntil(generation, base + std::chrono::milliseconds(at + tapMs))) return;
                        mVibrator->extContinuous(activeEnd - (at + tapMs), activeLevel);
                    }
                    break;
                }
                case Action::kBegin: {
                    int end = e.startMs + e.durationMs;
                    activeEvent = a.event;
                    activeEnd = end;
                    activeLevel = std::max(scaled(effect.intensityAt(e, at)), 1);
                    mVibrator->extContinuous(end - at, activeLevel);
                    break;
                }
                case Action::kLevel:
                    if (a.event != activeEvent || at >= activeEnd) break;
                    activeLevel = std::max(scaled(a.value), 1);
                    mVibrator->extIntensity(activeLevel);
                    break;
            }
        }
        if (!sleepUntil(generation, base + std::chrono::milliseconds(length))) return;
        if (loop + 1 < loops) {
            base += std::chrono::milliseconds(length + intervalMs);
            if (!sleepUntil(generation, base)) return;
        }
    }
    std::lock_guard<std::mutex> lock(mLock);
    if (mGeneration == generation) mPlaying = false;
}

ndk::ScopedAStatus VibratorExt::play(const std::vector<int32_t>& data, int32_t loop, int64_t interval,
                                     int32_t amplitude) {
    HeEffect effect;
    std::string why;
    if (!hyos::haptics::parseDynamicEffect(data, &effect, &why)) {
        LOG(WARNING) << "dynamic effect of " << data.size() << " values not understood: " << why;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    stopPlayback();
    std::lock_guard<std::mutex> lock(mLock);
    mEffect = std::move(effect);
    mLoops = std::clamp(loop, 1, kMaxLoops);
    mIntervalMs = static_cast<int>(std::clamp<int64_t>(interval, 0, kMaxIntervalMs));
    // amplitude: -1 for the effect's own levels, else 1..255.
    mScalePercent = (amplitude > 0 && amplitude <= 255) ? std::max(amplitude * 100 / 255, 1) : 100;
    LOG(INFO) << "dynamic effect: " << mEffect.events.size() << " events, " << mEffect.durationMs()
              << " ms, x" << mLoops << " every " << mIntervalMs << " ms, scale " << mScalePercent << "%";
    start(0);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus VibratorExt::pause() {
    stopPlayback();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus VibratorExt::stop() {
    stopPlayback();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus VibratorExt::seekTo(int64_t positionMs) {
    bool playing;
    {
        std::lock_guard<std::mutex> lock(mLock);
        playing = mPlaying;
    }
    if (!playing) return ndk::ScopedAStatus::ok();
    stopPlayback();
    std::lock_guard<std::mutex> lock(mLock);
    int position = static_cast<int>(std::clamp<int64_t>(positionMs, 0, mEffect.durationMs()));
    start(position);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus VibratorExt::setAmplitudeExt(float amplitude, int32_t reason) {
    mVibrator->setAmplitudeHint(reason, amplitude);
    LOG(INFO) << "amplitude hint " << reason << ": " << amplitude;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus VibratorExt::configStrengthForEffect(int32_t effect, float strength) {
    mVibrator->setEffectStrength(effect, strength);
    LOG(INFO) << "effect " << effect << " strength: " << strength;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus VibratorExt::setUsageExt(int32_t usage) {
    LOG(VERBOSE) << "usage " << usage;
    return ndk::ScopedAStatus::ok();
}

}  // namespace vibratorfeature
}  // namespace hardware
}  // namespace vendor
}  // namespace aidl
